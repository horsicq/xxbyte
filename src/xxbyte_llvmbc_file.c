/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * LLVM bitstream walker (block stack, abbreviations, BLOCKINFO) and the
 * bitcode file listing. BLOCKINFO semantics as LLVM's reader applies them
 * (confirmed with llvm-bcanalyzer-21 on crafted streams): a block's
 * abbreviations are the BLOCKINFO ones for its id at the time it is
 * entered, then its own; inside a BLOCKINFO block DEFINE_ABBREV goes to the
 * block named by the last SETBID, and BLOCKNAME / SETRECORDNAME name blocks
 * and records (the first name given for a record wins). Each BLOCKINFO
 * block builds a new set that replaces the previous one when the block
 * ends (llvm-cat -b output has one per module; llvm-bcanalyzer-21 forgets
 * the first block's abbreviations and names): blocks entered before keep
 * the abbreviations they inherited.
 */

#include "xxbyte_llvmbc_internal.h"

#if XXBYTE_USE_LLVMBC

#include "xxbyte/xxbyte_xxfc.h"

#include <xxfclib/memory/xx_memory.h>

#include <stdio.h>
#include <string.h>

/* Every open block holds its own copy of the abbreviations it inherits from
 * BLOCKINFO, so nesting multiplies them: a cap on the pointers all open
 * blocks hold keeps a small hostile stream (many BLOCKINFO abbreviations,
 * many nested blocks) from needing gigabytes. */
#define LLVMBC_HELD_ABBREV_LIMIT (UINT64_C(1) << 22)

typedef struct llvmbc_owned_abbrev {
    xxbyte_llvmbc_abbrev abbrev;
    xxbyte_llvmbc_abbrev_op ops[1];
} llvmbc_owned_abbrev;

typedef struct llvmbc_record_name {
    uint64_t code;
    char *name;
} llvmbc_record_name;

typedef struct llvmbc_info {
    uint32_t block_id;
    char *name; /* NULL when unnamed */
    xxbyte_llvmbc_abbrev **abbrevs;
    uint32_t abbrev_count, abbrev_capacity;
    llvmbc_record_name *records;
    uint32_t record_count, record_capacity;
} llvmbc_info;

typedef struct llvmbc_frame {
    uint32_t width;
    uint32_t block_id;
    const xxbyte_llvmbc_abbrev **abbrevs;
    uint32_t abbrev_count, abbrev_capacity;
    uint32_t inherited; /* abbrevs[0..inherited) belong to BLOCKINFO */
    int64_t target;     /* BLOCKINFO: the SETBID block, -1 for none */
} llvmbc_frame;

struct xxbyte_llvmbc_walker {
    uint32_t mode;
    const uint8_t *data;
    size_t size;
    uint64_t bit;
    xxbyte_status error;
    llvmbc_frame *frames; /* frames[0] is the top level */
    uint32_t depth, frame_capacity;
    llvmbc_info *infos; /* the BLOCKINFO set in effect */
    uint32_t info_count, info_capacity;
    llvmbc_info *next_infos; /* the set the open BLOCKINFO block builds */
    uint32_t next_count, next_capacity;
    int building;
    struct llvmbc_retired {
        llvmbc_info *infos;
        uint32_t count;
    } *retired; /* replaced sets: open blocks may still use their abbreviations */
    uint32_t retired_count, retired_capacity;
    uint64_t held; /* abbreviation pointers of all open frames */
    xxbyte_llvmbc_state state;
};

static int grow(void **items, uint32_t *capacity, uint32_t count, size_t item)
{
    void *p;
    uint32_t cap;
    if (count < *capacity) {
        return 1;
    }
    cap = *capacity ? *capacity * 2u : 8u;
    if (cap <= *capacity) {
        return 0;
    }
    p = xx_mem_realloc(*items, (size_t)cap * item);
    if (p == NULL) {
        return 0;
    }
    *items = p;
    *capacity = cap;
    return 1;
}

static llvmbc_info *find_info(const xxbyte_llvmbc_walker *w, uint32_t block_id)
{
    uint32_t i;
    for (i = 0; i < w->info_count; ++i) {
        if (w->infos[i].block_id == block_id) {
            return &w->infos[i];
        }
    }
    return NULL;
}

/* The entry for block_id in the set the open BLOCKINFO block builds. */
static llvmbc_info *get_info(xxbyte_llvmbc_walker *w, uint32_t block_id)
{
    llvmbc_info *info;
    uint32_t i;
    for (i = 0; i < w->next_count; ++i) {
        if (w->next_infos[i].block_id == block_id) {
            return &w->next_infos[i];
        }
    }
    if (!grow((void **)&w->next_infos, &w->next_capacity, w->next_count, sizeof(llvmbc_info))) {
        return NULL;
    }
    info = &w->next_infos[w->next_count++];
    memset(info, 0, sizeof(*info));
    info->block_id = block_id;
    return info;
}

static void free_infos(llvmbc_info *infos, uint32_t count)
{
    uint32_t i, j;
    for (i = 0; i < count; ++i) {
        llvmbc_info *info = &infos[i];
        for (j = 0; j < info->abbrev_count; ++j) {
            xx_mem_free(info->abbrevs[j]);
        }
        for (j = 0; j < info->record_count; ++j) {
            xx_mem_free(info->records[j].name);
        }
        xx_mem_free(info->abbrevs);
        xx_mem_free(info->records);
        xx_mem_free(info->name);
    }
    xx_mem_free(infos);
}

static void sync_state(xxbyte_llvmbc_walker *w)
{
    llvmbc_frame *f = &w->frames[w->depth];
    w->state.abbrev_width = f->width;
    w->state.block_id = f->block_id;
    w->state.abbrev_count = f->abbrev_count;
    w->state.abbrevs = (const xxbyte_llvmbc_abbrev *const *)f->abbrevs;
}

static void free_frame(llvmbc_frame *f)
{
    uint32_t i;
    for (i = f->inherited; i < f->abbrev_count; ++i) {
        xx_mem_free((void *)f->abbrevs[i]);
    }
    xx_mem_free((void *)f->abbrevs);
    f->abbrevs = NULL;
    f->abbrev_count = f->abbrev_capacity = 0;
}

xxbyte_status xxbyte_llvmbc_walker_create(uint32_t mode, const uint8_t *stream, size_t size, xxbyte_llvmbc_walker **walker)
{
    xxbyte_llvmbc_walker *w;
    if (walker == NULL) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    *walker = NULL;
    if ((stream == NULL && size != 0) || (mode != XXBYTE_LLVMBC_MODE_IR && mode != XXBYTE_LLVMBC_MODE_GENERIC)) {
        return stream == NULL && size != 0 ? XXBYTE_STATUS_INVALID_ARGUMENT : XXBYTE_STATUS_UNSUPPORTED_MODE;
    }
    if (size > (SIZE_MAX >> 4)) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    w = (xxbyte_llvmbc_walker *)xx_mem_alloc(sizeof(*w));
    if (w == NULL) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    memset(w, 0, sizeof(*w));
    w->mode = mode;
    w->data = stream;
    w->size = size;
    w->bit = 32;
    w->frame_capacity = 16;
    w->frames = (llvmbc_frame *)xx_mem_alloc(sizeof(llvmbc_frame) * w->frame_capacity);
    if (w->frames == NULL) {
        xx_mem_free(w);
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    memset(&w->frames[0], 0, sizeof(llvmbc_frame));
    w->frames[0].width = 2;
    w->frames[0].block_id = XXBYTE_LLVMBC_NO_BLOCK;
    w->frames[0].target = -1;
    if (size < 4) {
        w->bit = (uint64_t)size * 8u;
        w->error = XXBYTE_STATUS_TRUNCATED;
    }
    sync_state(w);
    *walker = w;
    return XXBYTE_STATUS_OK;
}

void xxbyte_llvmbc_walker_free(xxbyte_llvmbc_walker *w)
{
    uint32_t i, j;
    if (w == NULL) {
        return;
    }
    for (i = 0; i <= w->depth && w->frames != NULL; ++i) {
        free_frame(&w->frames[i]);
    }
    xx_mem_free(w->frames);
    free_infos(w->infos, w->info_count);
    free_infos(w->next_infos, w->next_count);
    for (j = 0; j < w->retired_count; ++j) {
        free_infos(w->retired[j].infos, w->retired[j].count);
    }
    xx_mem_free(w->retired);
    xx_mem_free(w);
}

uint64_t xxbyte_llvmbc_walker_bit(const xxbyte_llvmbc_walker *w)
{
    return w != NULL ? w->bit : 0;
}

uint32_t xxbyte_llvmbc_walker_depth(const xxbyte_llvmbc_walker *w)
{
    return w != NULL ? w->depth : 0;
}

const xxbyte_llvmbc_state *xxbyte_llvmbc_walker_state(const xxbyte_llvmbc_walker *w)
{
    return w != NULL ? &w->state : NULL;
}

/* Collects the VALUE fields (and DEFINE_ABBREV operands) of an entry. */
typedef struct collect {
    uint64_t *values;
    uint32_t count, capacity;
    xxbyte_llvmbc_abbrev_op *ops;
    uint32_t op_count, op_capacity;
    int oom;
} collect;

static int collect_field(void *user, const xxbyte_llvmbc_field *f)
{
    collect *c = (collect *)user;
    if (f->role == XXBYTE_LLVMBC_FIELD_VALUE) {
        if (!grow((void **)&c->values, &c->capacity, c->count, sizeof(uint64_t))) {
            c->oom = 1;
            return 0;
        }
        c->values[c->count++] = f->value;
    } else if (f->role == XXBYTE_LLVMBC_FIELD_ABBREV_OP) {
        xxbyte_llvmbc_abbrev_op *op;
        if (!grow((void **)&c->ops, &c->op_capacity, c->op_count, sizeof(*op))) {
            c->oom = 1;
            return 0;
        }
        op = &c->ops[c->op_count++];
        memset(op, 0, sizeof(*op));
        op->kind = (uint8_t)f->op;
        op->value = f->value;
        op->chunks = f->chunks;
        op->lossy = (f->flags & XXBYTE_LLVMBC_FIELD_FLAG_LOSSY) != 0;
    }
    return 1;
}

static xxbyte_status fail(xxbyte_llvmbc_walker *w, xxbyte_status s)
{
    w->error = s;
    return s;
}

static int add_abbrev_ptr(const xxbyte_llvmbc_abbrev ***list, uint32_t *count, uint32_t *capacity, const xxbyte_llvmbc_abbrev *a)
{
    if (!grow((void **)list, capacity, *count, sizeof(**list))) {
        return 0;
    }
    (*list)[(*count)++] = a;
    return 1;
}

static char *values_text(const collect *c, uint32_t first)
{
    uint32_t i, n = c->count > first ? c->count - first : 0;
    char *s = (char *)xx_mem_alloc((size_t)n + 1u);
    if (s == NULL) {
        return NULL;
    }
    for (i = 0; i < n; ++i) {
        s[i] = (char)(unsigned char)c->values[first + i];
    }
    s[n] = 0;
    return s;
}

static xxbyte_status apply(xxbyte_llvmbc_walker *w, const xxbyte_instruction *insn)
{
    llvmbc_frame *f = &w->frames[w->depth];
    collect c;
    xxbyte_status s = XXBYTE_STATUS_OK;

    if (insn->id == XXBYTE_LLVMBC_ID_ENTER_SUBBLOCK) {
        uint32_t id = (uint32_t)insn->operands[1].value;
        llvmbc_info *info = find_info(w, id);
        llvmbc_frame *nf;
        uint32_t i;
        if (w->depth + 1u >= w->frame_capacity) {
            uint32_t cap = w->frame_capacity;
            if (!grow((void **)&w->frames, &cap, w->depth + 1u, sizeof(llvmbc_frame))) {
                return fail(w, XXBYTE_STATUS_OUT_OF_MEMORY);
            }
            w->frame_capacity = cap;
        }
        if (info != NULL && w->held + info->abbrev_count > LLVMBC_HELD_ABBREV_LIMIT) {
            return fail(w, XXBYTE_STATUS_LIMIT_REACHED);
        }
        nf = &w->frames[w->depth + 1u];
        memset(nf, 0, sizeof(*nf));
        nf->width = (uint32_t)insn->operands[2].value;
        nf->block_id = id;
        nf->target = -1;
        if (info != NULL) {
            for (i = 0; i < info->abbrev_count; ++i) {
                if (!add_abbrev_ptr(&nf->abbrevs, &nf->abbrev_count, &nf->abbrev_capacity, info->abbrevs[i])) {
                    free_frame(nf);
                    return fail(w, XXBYTE_STATUS_OUT_OF_MEMORY);
                }
            }
        }
        nf->inherited = nf->abbrev_count;
        w->held += nf->abbrev_count;
        ++w->depth;
        if (id == 0) {
            /* a BLOCKINFO block starts a new set */
            free_infos(w->next_infos, w->next_count);
            w->next_infos = NULL;
            w->next_count = w->next_capacity = 0;
            w->building = 1;
        }
        return XXBYTE_STATUS_OK;
    }
    if (insn->id == XXBYTE_LLVMBC_ID_END_BLOCK) {
        if (f->block_id == 0 && w->building) {
            /* the new set replaces the old one, which open blocks may use */
            if (!grow((void **)&w->retired, &w->retired_capacity, w->retired_count, sizeof(*w->retired))) {
                return fail(w, XXBYTE_STATUS_OUT_OF_MEMORY);
            }
            w->retired[w->retired_count].infos = w->infos;
            w->retired[w->retired_count].count = w->info_count;
            ++w->retired_count;
            w->infos = w->next_infos;
            w->info_count = w->next_count;
            w->info_capacity = w->next_capacity;
            w->next_infos = NULL;
            w->next_count = w->next_capacity = 0;
            w->building = 0;
        }
        w->held -= f->abbrev_count;
        free_frame(f);
        --w->depth;
        return XXBYTE_STATUS_OK;
    }
    memset(&c, 0, sizeof(c));
    s = xxbyte_llvmbc_walk_fields(insn, collect_field, &c);
    if (c.oom) {
        s = XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    if (s != XXBYTE_STATUS_OK) {
        goto done;
    }
    if (insn->id == XXBYTE_LLVMBC_ID_DEFINE_ABBREV) {
        llvmbc_owned_abbrev *a = (llvmbc_owned_abbrev *)xx_mem_alloc(sizeof(llvmbc_owned_abbrev) + sizeof(xxbyte_llvmbc_abbrev_op) * (c.op_count ? c.op_count - 1u : 0u));
        if (a == NULL) {
            s = XXBYTE_STATUS_OUT_OF_MEMORY;
            goto done;
        }
        memcpy(a->ops, c.ops, sizeof(xxbyte_llvmbc_abbrev_op) * c.op_count);
        a->abbrev.op_count = c.op_count;
        a->abbrev.ops = a->ops;
        if (f->block_id == 0) {
            llvmbc_info *info;
            if (f->target < 0) {
                xx_mem_free(a);
                s = XXBYTE_STATUS_INVALID_INSTRUCTION; /* "Malformed BlockInfoBlock" */
                goto done;
            }
            info = get_info(w, (uint32_t)f->target);
            if (info == NULL || !grow((void **)&info->abbrevs, &info->abbrev_capacity, info->abbrev_count, sizeof(*info->abbrevs))) {
                xx_mem_free(a);
                s = XXBYTE_STATUS_OUT_OF_MEMORY;
                goto done;
            }
            info->abbrevs[info->abbrev_count++] = &a->abbrev;
        } else if (w->held >= LLVMBC_HELD_ABBREV_LIMIT) {
            xx_mem_free(a);
            s = XXBYTE_STATUS_LIMIT_REACHED;
        } else if (!add_abbrev_ptr(&f->abbrevs, &f->abbrev_count, &f->abbrev_capacity, &a->abbrev)) {
            xx_mem_free(a);
            s = XXBYTE_STATUS_OUT_OF_MEMORY;
        } else {
            ++w->held;
        }
        goto done;
    }
    if (f->block_id == 0) {
        uint64_t code = (uint64_t)insn->operands[1].value;
        if (code == 1) { /* SETBID */
            if (c.count < 1) {
                s = XXBYTE_STATUS_INVALID_INSTRUCTION;
                goto done;
            }
            f->target = (int64_t)(uint32_t)c.values[0];
        } else if (code == 2 || code == 3) { /* BLOCKNAME, SETRECORDNAME */
            llvmbc_info *info;
            if (f->target < 0 || (code == 3 && c.count < 1)) {
                s = XXBYTE_STATUS_INVALID_INSTRUCTION;
                goto done;
            }
            info = get_info(w, (uint32_t)f->target);
            if (info == NULL) {
                s = XXBYTE_STATUS_OUT_OF_MEMORY;
                goto done;
            }
            if (code == 2) {
                char *name = values_text(&c, 0);
                if (name == NULL) {
                    s = XXBYTE_STATUS_OUT_OF_MEMORY;
                    goto done;
                }
                xx_mem_free(info->name);
                info->name = name;
            } else {
                char *name;
                if (!grow((void **)&info->records, &info->record_capacity, info->record_count, sizeof(*info->records)) || (name = values_text(&c, 1)) == NULL) {
                    s = XXBYTE_STATUS_OUT_OF_MEMORY;
                    goto done;
                }
                info->records[info->record_count].code = (uint32_t)c.values[0];
                info->records[info->record_count].name = name;
                ++info->record_count;
            }
        }
    }
done:
    xx_mem_free(c.values);
    xx_mem_free(c.ops);
    return s == XXBYTE_STATUS_OK ? XXBYTE_STATUS_OK : fail(w, s);
}

xxbyte_status xxbyte_llvmbc_walker_next(xxbyte_llvmbc_walker *w, xxbyte_instruction *insn)
{
    xxbyte_status s;
    uint64_t total;
    size_t byte;

    if (w == NULL || insn == NULL) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    memset(insn, 0, sizeof(*insn));
    insn->family = XXBYTE_FAMILY_LLVMBC;
    insn->mode = w->mode;
    insn->address = w->bit;
    if (w->error != XXBYTE_STATUS_OK) {
        return w->error;
    }
    total = (uint64_t)w->size * 8u;
    if (w->bit >= total) {
        if (w->depth != 0) {
            return fail(w, XXBYTE_STATUS_TRUNCATED);
        }
        return XXBYTE_STATUS_END_OF_INPUT;
    }
    sync_state(w);
    byte = (size_t)(w->bit >> 3);
    s = xxbyte_decode_ex(XXBYTE_FAMILY_LLVMBC, w->mode, &w->state, w->data + byte, w->size - byte, w->bit, insn);
    if (s != XXBYTE_STATUS_OK) {
        return fail(w, s);
    }
    if (w->depth == 0 && insn->id != XXBYTE_LLVMBC_ID_ENTER_SUBBLOCK) {
        return fail(w, XXBYTE_STATUS_INVALID_INSTRUCTION); /* "Invalid record at top-level" */
    }
    s = apply(w, insn);
    if (s != XXBYTE_STATUS_OK) {
        return s;
    }
    w->bit += xxbyte_llvmbc_entry_bits(insn);
    sync_state(w);
    return XXBYTE_STATUS_OK;
}

const char *xxbyte_llvmbc_walker_block_name(const xxbyte_llvmbc_walker *w, uint32_t block_id)
{
    const llvmbc_info *info;
    if (w == NULL) {
        return NULL;
    }
    info = find_info(w, block_id);
    if (info != NULL && info->name != NULL && info->name[0] != 0) {
        return info->name;
    }
    return xxbyte_llvmbc_block_name(w->mode, block_id);
}

const char *xxbyte_llvmbc_walker_record_name(const xxbyte_llvmbc_walker *w, uint32_t block_id, uint64_t code)
{
    const llvmbc_info *info;
    uint32_t i;
    if (w == NULL) {
        return NULL;
    }
    info = find_info(w, block_id);
    if (info != NULL) {
        for (i = 0; i < info->record_count; ++i) {
            if (info->records[i].code == code) {
                return info->records[i].name;
            }
        }
    }
    return xxbyte_llvmbc_record_name(w->mode, block_id, code);
}

/* A name xxasm can read back: an identifier that is not one of the
 * listing's annotation words. */
static int printable_name(const char *s)
{
    static const char *const reserved[] = {"count", "alen", "blen", "pad", "bpad", "apad", "lit", "fixed", "vbr", "array", "char6", "blob"};
    size_t i;
    if (s == NULL || !((s[0] >= 'A' && s[0] <= 'Z') || (s[0] >= 'a' && s[0] <= 'z') || s[0] == '_')) {
        return 0;
    }
    for (i = 1; s[i]; ++i) {
        char c = s[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.')) {
            return 0;
        }
        if (i > 200) {
            return 0;
        }
    }
    for (i = 0; i < sizeof(reserved) / sizeof(reserved[0]); ++i) {
        if (strcmp(s, reserved[i]) == 0) {
            return 0;
        }
    }
    return 1;
}

/* The first block id (ascending) whose name is name, as xxasm looks it up. */
static int lookup_block(const xxbyte_llvmbc_walker *w, const char *name, uint32_t *id)
{
    uint32_t best = UINT32_MAX, i;
    int found = 0;
    for (i = 0; i < w->info_count; ++i) {
        const char *n = xxbyte_llvmbc_walker_block_name(w, w->infos[i].block_id);
        if (n != NULL && strcmp(n, name) == 0 && (!found || w->infos[i].block_id < best)) {
            best = w->infos[i].block_id;
            found = 1;
        }
    }
    for (i = 0; i < xxbyte_llvmbc_block_name_count; ++i) {
        const char *n = xxbyte_llvmbc_walker_block_name(w, i);
        if (n != NULL && strcmp(n, name) == 0 && (!found || i < best)) {
            best = i;
            found = 1;
        }
    }
    *id = best;
    return found;
}

static int lookup_record(const xxbyte_llvmbc_walker *w, uint32_t block_id, const char *name, uint64_t *code)
{
    const llvmbc_info *info = find_info(w, block_id);
    uint64_t best = UINT64_MAX;
    int found = 0;
    uint32_t i;
    if (info != NULL) {
        for (i = 0; i < info->record_count; ++i) {
            uint64_t c = info->records[i].code;
            const char *n = xxbyte_llvmbc_walker_record_name(w, block_id, c);
            if (n != NULL && strcmp(n, name) == 0 && (!found || c < best)) {
                best = c;
                found = 1;
            }
        }
    }
    {
        uint64_t c;
        if (xxbyte_llvmbc_record_from_name(w->mode, block_id, name, &c)) {
            /* a built-in code: valid only if no BLOCKINFO name hides it */
            const char *n = xxbyte_llvmbc_walker_record_name(w, block_id, c);
            if (n != NULL && strcmp(n, name) == 0 && (!found || c < best)) {
                best = c;
                found = 1;
            }
        }
    }
    *code = best;
    return found;
}

size_t xxbyte_llvmbc_walker_resolver(void *context, const xxbyte_instruction *insn, uint32_t operand_index, char *buffer, size_t buffer_size)
{
    const xxbyte_llvmbc_walker *w = (const xxbyte_llvmbc_walker *)context;
    const xxbyte_operand *op;
    const char *name = NULL;
    size_t n;
    if (w == NULL || insn == NULL || operand_index >= insn->operand_count) {
        return 0;
    }
    op = &insn->operands[operand_index];
    if (op->type != XXBYTE_OPERAND_INDEX || (op->kind != XXBYTE_LLVMBC_INDEX_BLOCK && op->kind != XXBYTE_LLVMBC_INDEX_RECORD)) {
        return 0;
    }
    if (op->kind == XXBYTE_LLVMBC_INDEX_BLOCK && (uint64_t)op->value <= 0xFFFFFFFFu) {
        uint32_t id;
        name = xxbyte_llvmbc_walker_block_name(w, (uint32_t)op->value);
        if (!printable_name(name) || !lookup_block(w, name, &id) || id != (uint32_t)op->value) {
            name = NULL;
        }
    } else if (op->kind == XXBYTE_LLVMBC_INDEX_RECORD && op->extra <= 0xFFFFFFFFu) {
        uint64_t code;
        name = xxbyte_llvmbc_walker_record_name(w, (uint32_t)op->extra, (uint64_t)op->value);
        if (!printable_name(name) || !lookup_record(w, (uint32_t)op->extra, name, &code) || code != (uint64_t)op->value) {
            name = NULL;
        }
    }
    if (name == NULL) {
        /* no name that reads back as this id (hidden by a BLOCKINFO name,
         * not an identifier, or not unique): the number, not the built-in
         * name the plain formatter would fall back to */
        char number[24];
        int len = snprintf(number, sizeof(number), "%llu", (unsigned long long)(uint64_t)op->value);
        n = len > 0 ? (size_t)len : 0u;
        if (buffer_size != 0) {
            size_t copy = n < buffer_size ? n : buffer_size - 1u;
            memcpy(buffer, number, copy);
            buffer[copy] = 0;
        }
        return n;
    }
    n = strlen(name);
    if (buffer_size != 0) {
        size_t copy = n < buffer_size ? n : buffer_size - 1u;
        memcpy(buffer, name, copy);
        buffer[copy] = 0;
    }
    return n;
}

/* -------------------------------------------------------------- listing */

static int out_escaped(xx_buf_t *out, const uint8_t *data, size_t size)
{
    size_t i;
    xx_buf_append_char(out, '"');
    for (i = 0; i < size; ++i) {
        uint8_t c = data[i];
        if (c == '"' || c == '\\') {
            xx_buf_append_char(out, '\\');
            xx_buf_append_char(out, (char)c);
        } else if (c >= 0x20u && c < 0x7Fu) {
            xx_buf_append_char(out, (char)c);
        } else {
            xx_buf_appendf(out, "\\x%02X", (unsigned)c);
        }
    }
    return xx_buf_append_char(out, '"');
}

static void out_raw_bytes(xx_buf_t *out, const uint8_t *data, size_t size, int indent)
{
    size_t i;
    for (i = 0; i < size; i += 32u) {
        size_t n = size - i < 32u ? size - i : 32u;
        xx_buf_appendf(out, "%*sraw_bytes ", indent, "");
        out_escaped(out, data + i, n);
        xx_buf_append_char(out, '\n');
    }
}

/* Raw bits [from, to) of the stream: up to the next byte boundary as
 * raw_bits, then whole bytes. */
static void out_raw_bits(xx_buf_t *out, const uint8_t *stream, uint64_t from, uint64_t to, int indent)
{
    while (from < to && ((from & 7u) != 0 || to - from < 8u)) {
        unsigned n = (unsigned)(8u - (from & 7u));
        uint64_t v = (stream[from >> 3] >> (from & 7u)) & ((1u << n) - 1u);
        if (n > to - from) {
            n = (unsigned)(to - from);
            v &= (1u << n) - 1u;
        }
        xx_buf_appendf(out, "%*sraw_bits %u, 0x%llx\n", indent, "", n, (unsigned long long)v);
        from += n;
    }
    if (from < to) {
        uint64_t whole = (to - from) / 8u;
        out_raw_bytes(out, stream + (from >> 3), (size_t)whole, indent);
        from += whole * 8u;
        if (from < to) {
            out_raw_bits(out, stream, from, to, indent);
        }
    }
}

/* Raw bits of an entry inside the stream, in 64-bit pieces. */
static void out_entry_bits(xx_buf_t *out, const uint8_t *stream, uint64_t from, uint64_t bits, int indent)
{
    while (bits != 0) {
        unsigned n = bits > 64u ? 64u : (unsigned)bits;
        uint64_t v = 0;
        unsigned i;
        for (i = 0; i < n; ++i) {
            uint64_t b = from + i;
            v |= (uint64_t)((stream[b >> 3] >> (b & 7u)) & 1u) << i;
        }
        xx_buf_appendf(out, "%*sraw_bits %u, 0x%llx\n", indent, "", n, (unsigned long long)v);
        from += n;
        bits -= n;
    }
}

static int lossy_field(void *user, const xxbyte_llvmbc_field *f)
{
    if (f->flags & XXBYTE_LLVMBC_FIELD_FLAG_LOSSY) {
        *(int *)user = 1;
        return 0;
    }
    return 1;
}

static int entry_lossy(const xxbyte_instruction *insn)
{
    uint32_t i;
    int lossy = 0;
    for (i = 0; i < insn->operand_count; ++i) {
        if (insn->operands[i].flags & XXBYTE_LLVMBC_OPERAND_FLAG_LOSSY) {
            return 1;
        }
    }
    (void)xxbyte_llvmbc_walk_fields(insn, lossy_field, &lossy);
    return lossy;
}

static uint32_t magic_mode(const uint8_t *m)
{
    static const char *const generic[] = {"CPCH", "DIAG", "RMRK", "CTXP"};
    size_t i;
    if (m[0] == 'B' && m[1] == 'C' && m[2] == 0xC0u && m[3] == 0xDEu) {
        return XXBYTE_LLVMBC_MODE_IR;
    }
    for (i = 0; i < sizeof(generic) / sizeof(generic[0]); ++i) {
        if (memcmp(m, generic[i], 4) == 0) {
            return XXBYTE_LLVMBC_MODE_GENERIC;
        }
    }
    if (m[0] == 0xE2u && m[1] == 0x9Cu && m[2] == 0xA8u && m[3] == 0x0Eu) { /* Swift modules */
        return XXBYTE_LLVMBC_MODE_GENERIC;
    }
    return 0;
}

static xxbyte_status list_stream(uint32_t mode, const uint8_t *stream, size_t size, uint32_t flags, xx_buf_t *out)
{
    xxbyte_llvmbc_walker *w = NULL;
    xxbyte_instruction insn;
    xxbyte_status s;
    int addr = (flags & XXBYTE_LISTING_NO_ADDRESS) == 0;
    uint32_t fmt = (flags & XXBYTE_LISTING_UPPERCASE) ? XXBYTE_FORMAT_UPPERCASE : 0u;

    if (size < 4) {
        xx_buf_appendf(out, "; stream shorter than its magic\n");
        out_raw_bytes(out, stream, size, 0);
        return XXBYTE_STATUS_OK;
    }
    xx_buf_append_str(out, "magic ");
    out_escaped(out, stream, 4);
    if (addr) {
        xx_buf_append_str(out, "  ; 00000000.0");
    }
    xx_buf_append_char(out, '\n');
    s = xxbyte_llvmbc_walker_create(mode, stream, size, &w);
    if (s != XXBYTE_STATUS_OK) {
        return s;
    }
    for (;;) {
        uint32_t depth = xxbyte_llvmbc_walker_depth(w);
        uint64_t bit = xxbyte_llvmbc_walker_bit(w);
        int indent;
        uint32_t block_id = w->state.block_id;
        s = xxbyte_llvmbc_walker_next(w, &insn);
        if (s == XXBYTE_STATUS_END_OF_INPUT) {
            s = XXBYTE_STATUS_OK;
            break;
        }
        indent = (int)(depth > 40u ? 40u : depth) * 2;
        if (s == XXBYTE_STATUS_OUT_OF_MEMORY) {
            break;
        }
        if (s != XXBYTE_STATUS_OK) {
            xx_buf_appendf(out, "%*s; %s at %08llx.%u: the rest of the stream is raw\n", indent, "", xxbyte_status_string(s), (unsigned long long)(bit >> 3),
                           (unsigned)(bit & 7u));
            out_raw_bits(out, stream, bit, (uint64_t)size * 8u, indent);
            s = XXBYTE_STATUS_OK;
            break;
        }
        if (insn.id == XXBYTE_LLVMBC_ID_END_BLOCK) {
            indent -= 2;
        }
        if (entry_lossy(&insn)) {
            /* not representable: raw bits; the rest too when the entry
             * changes the block / abbreviation / BLOCKINFO state */
            int state = insn.id != XXBYTE_LLVMBC_ID_UNABBREV_RECORD && insn.id != XXBYTE_LLVMBC_ID_ABBREV_RECORD;
            if (block_id == 0) {
                state = 1;
            }
            xx_buf_appendf(out, "%*s; ", indent, "");
            xxbyte_format_buf(&insn, fmt, xxbyte_llvmbc_walker_resolver, w, out);
            xx_buf_appendf(out, "  (lossy VBR, at %08llx.%u)\n", (unsigned long long)(bit >> 3), (unsigned)(bit & 7u));
            if (state) {
                xx_buf_appendf(out, "%*s; the rest of the stream is raw\n", indent, "");
                out_raw_bits(out, stream, bit, (uint64_t)size * 8u, indent);
                break;
            }
            out_entry_bits(out, stream, bit, xxbyte_llvmbc_entry_bits(&insn), indent);
            continue;
        }
        xx_buf_appendf(out, "%*s", indent, "");
        if (!xxbyte_format_buf(&insn, fmt, xxbyte_llvmbc_walker_resolver, w, out)) {
            s = XXBYTE_STATUS_OUT_OF_MEMORY;
            break;
        }
        if (addr) {
            xx_buf_appendf(out, "  ; %08llx.%u", (unsigned long long)(bit >> 3), (unsigned)(bit & 7u));
        }
        xx_buf_append_char(out, '\n');
    }
    xxbyte_llvmbc_walker_free(w);
    if (s == XXBYTE_STATUS_OK && !xx_buf_ok(out)) {
        s = XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    return s;
}

xxbyte_status xxbyte_llvmbc_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t flags, xx_buf_t *out)
{
    const uint8_t *stream = data;
    size_t stream_size = size, before = 0, after = 0;
    int wrapped = 0;
    uint32_t version = 0, offset = 0, length = 0, cputype = 0;
    xxbyte_status s;

    if (size >= 20 && xxbyte_u32le(data) == 0x0B17C0DEu) {
        version = xxbyte_u32le(data + 4);
        offset = xxbyte_u32le(data + 8);
        length = xxbyte_u32le(data + 12);
        cputype = xxbyte_u32le(data + 16);
        wrapped = 1;
        if (offset < 20u || offset > size || length > size - offset) {
            wrapped = 2; /* a bad header: the rest is raw */
        } else {
            stream = data + offset;
            stream_size = length;
            before = offset - 20u;
            after = size - offset - length;
        }
    }
    if (mode == XXBYTE_MODE_AUTO) {
        mode = wrapped == 1 ? XXBYTE_LLVMBC_MODE_IR : 0;
        if (wrapped != 2 && stream_size >= 4) {
            uint32_t m = magic_mode(stream);
            if (m != 0) {
                mode = m;
            }
        }
        if (mode == 0) {
            return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
    }
    xx_buf_appendf(out, "; LLVM bitstream (%s names), %llu bytes; xxasm processor %s\n", mode == XXBYTE_LLVMBC_MODE_IR ? "LLVM IR" : "BLOCKINFO",
                   (unsigned long long)size, mode == XXBYTE_LLVMBC_MODE_IR ? "llvmbc" : "llvmbc-generic");
    if (wrapped) {
        xx_buf_appendf(out, "wrapper %u, %u, %u, 0x%08X\n", (unsigned)version, (unsigned)offset, (unsigned)length, (unsigned)cputype);
        if (wrapped == 2) {
            xx_buf_appendf(out, "; the wrapper's offset / size are outside the file\n");
            out_raw_bytes(out, data + 20, size - 20u, 0);
            return xx_buf_ok(out) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
        }
        out_raw_bytes(out, data + 20, before, 0);
    }
    s = list_stream(mode, stream, stream_size, flags, out);
    if (s == XXBYTE_STATUS_OK && after != 0) {
        xx_buf_appendf(out, "; after the stream\n");
        out_raw_bytes(out, stream + stream_size, after, 0);
    }
    if (s == XXBYTE_STATUS_OK && !xx_buf_ok(out)) {
        s = XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    return s;
}

#endif
