/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * SPIR-V instructions: decoding, the decode context and spirv-dis text.
 * The grammar (src/xxbyte_spirv_tables.c) was derived by running spirv-dis
 * (SPIRV-Tools 2026.4) as a black box; see tools/spirv/README.md.
 */

#include "xxbyte_spirv_internal.h"

#if XXBYTE_USE_SPIRV

#include <xxfclib/memory/xx_memory.h>

/* ------------------------------------------------------------------ tables */

const spv_opcode_desc *xxbyte_spirv_find_opcode(uint32_t opcode)
{
    uint32_t lo = 0, hi = spv_opcode_count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2u;
        if (spv_opcodes[mid].opcode == opcode) {
            return &spv_opcodes[mid];
        }
        if (spv_opcodes[mid].opcode < opcode) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return NULL;
}

const spv_enum_value *xxbyte_spirv_find_enum(uint32_t kind, uint32_t value)
{
    const spv_enum_kind *k;
    uint32_t lo = 0, hi;
    if (kind >= spv_enum_kind_count) {
        return NULL;
    }
    k = &spv_enum_kinds[kind];
    hi = k->count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2u;
        if (k->values[mid].value == value) {
            return &k->values[mid];
        }
        if (k->values[mid].value < value) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return NULL;
}

const spv_ext_inst *xxbyte_spirv_find_ext(uint32_t set, uint32_t number)
{
    const spv_ext_set *s;
    uint32_t lo = 0, hi;
    if (set >= spv_ext_set_count) {
        return NULL;
    }
    s = &spv_ext_sets[set];
    hi = s->count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2u;
        if (s->insts[mid].number == number) {
            return &s->insts[mid];
        }
        if (s->insts[mid].number < number) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return NULL;
}

int xxbyte_spirv_match_set(const char *name, size_t length)
{
    uint32_t i;
    /* exact names first, then the prefixes in table order */
    for (i = 0; i < spv_ext_set_count; ++i) {
        const spv_ext_set *s = &spv_ext_sets[i];
        if (!s->prefix && strlen(s->match) == length && memcmp(s->match, name, length) == 0) {
            return (int)i;
        }
    }
    for (i = 0; i < spv_ext_set_count; ++i) {
        const spv_ext_set *s = &spv_ext_sets[i];
        size_t n = strlen(s->match);
        if (s->prefix && length >= n && memcmp(s->match, name, n) == 0) {
            return (int)i;
        }
    }
    return -1;
}

const char *xxbyte_spirv_opcode_name(uint32_t opcode)
{
    const spv_opcode_desc *op = xxbyte_spirv_find_opcode(opcode);
    return op ? op->name : NULL;
}

const char *xxbyte_spirv_enum_kind_name(uint32_t kind)
{
    return kind < spv_enum_kind_count ? spv_enum_kinds[kind].name : NULL;
}

const xxbyte_spirv_operand_desc *xxbyte_spirv_opcode_operands(uint32_t opcode, uint32_t *count)
{
    const spv_opcode_desc *op = xxbyte_spirv_find_opcode(opcode);
    if (op == NULL) {
        return NULL;
    }
    if (count) {
        *count = op->count;
    }
    return &spv_operands[op->first];
}

int xxbyte_spirv_opcode_from_name(const char *name, size_t length, uint32_t *opcode)
{
    uint32_t i;
    if (name == NULL) {
        return 0;
    }
    for (i = 0; i < spv_opcode_count; ++i) {
        if (strncmp(spv_opcodes[i].name, name, length) == 0 && spv_opcodes[i].name[length] == '\0') {
            if (opcode) {
                *opcode = spv_opcodes[i].opcode;
            }
            return 1;
        }
    }
    return 0;
}

int xxbyte_spirv_spec_opcode(uint32_t opcode)
{
    const spv_opcode_desc *op = xxbyte_spirv_find_opcode(opcode);
    return op != NULL && (op->flags & SPV_OPF_SPECOP) != 0;
}

int xxbyte_spirv_enum_is_mask(uint32_t kind)
{
    return kind < spv_enum_kind_count && spv_enum_kinds[kind].mask;
}

int xxbyte_spirv_enum_from_name(uint32_t kind, const char *name, size_t length, uint32_t *value)
{
    uint32_t i;
    if (kind >= spv_enum_kind_count || name == NULL) {
        return 0;
    }
    for (i = 0; i < spv_enum_kinds[kind].count; ++i) {
        const spv_enum_value *e = &spv_enum_kinds[kind].values[i];
        if (strncmp(e->name, name, length) == 0 && e->name[length] == '\0') {
            if (value) {
                *value = e->value;
            }
            return 1;
        }
    }
    return 0;
}

const xxbyte_spirv_operand_desc *xxbyte_spirv_enum_params(uint32_t kind, uint32_t value, uint32_t *count)
{
    const spv_enum_value *e = xxbyte_spirv_find_enum(kind, value);
    if (e == NULL) {
        return NULL;
    }
    if (count) {
        *count = e->count;
    }
    return &spv_operands[e->first];
}

int xxbyte_spirv_ext_set_match(const char *name, size_t length)
{
    return name ? xxbyte_spirv_match_set(name, length) : -1;
}

int xxbyte_spirv_ext_set_nonsemantic(int set)
{
    return set >= 0 && (uint32_t)set < spv_ext_set_count && spv_ext_sets[set].nonsemantic;
}

int xxbyte_spirv_ext_inst_from_name(int set, const char *name, size_t length, uint32_t *number)
{
    uint32_t i;
    if (set < 0 || (uint32_t)set >= spv_ext_set_count || name == NULL) {
        return 0;
    }
    for (i = 0; i < spv_ext_sets[set].count; ++i) {
        const spv_ext_inst *x = &spv_ext_sets[set].insts[i];
        if (strncmp(x->name, name, length) == 0 && x->name[length] == '\0') {
            if (number) {
                *number = x->number;
            }
            return 1;
        }
    }
    return 0;
}

const xxbyte_spirv_operand_desc *xxbyte_spirv_ext_inst_operands(int set, uint32_t number, uint32_t *count)
{
    const spv_ext_inst *x = set >= 0 ? xxbyte_spirv_find_ext((uint32_t)set, number) : NULL;
    if (x == NULL) {
        return NULL;
    }
    if (count) {
        *count = x->count;
    }
    return &spv_operands[x->first];
}

int xxbyte_spirv_enum_value_at(uint32_t kind, uint32_t index, uint32_t *value)
{
    if (kind >= spv_enum_kind_count || index >= spv_enum_kinds[kind].count) {
        return 0;
    }
    if (value) {
        *value = spv_enum_kinds[kind].values[index].value;
    }
    return 1;
}

uint32_t xxbyte_spirv_enum_kind_count(void)
{
    return spv_enum_kind_count;
}

const char *xxbyte_spirv_ext_set_name(int set)
{
    return set >= 0 && (uint32_t)set < spv_ext_set_count ? spv_ext_sets[set].grammar : NULL;
}

int xxbyte_spirv_ext_inst_at(int set, uint32_t index, uint32_t *number)
{
    if (set < 0 || (uint32_t)set >= spv_ext_set_count || index >= spv_ext_sets[set].count) {
        return 0;
    }
    if (number) {
        *number = spv_ext_sets[set].insts[index].number;
    }
    return 1;
}

int xxbyte_spirv_opcode_at(uint32_t index, uint32_t *opcode)
{
    if (index >= spv_opcode_count) {
        return 0;
    }
    if (opcode) {
        *opcode = spv_opcodes[index].opcode;
    }
    return 1;
}

/* -------------------------------------------------------------------- walk */

typedef struct spv_walker {
    const uint8_t *code;
    uint32_t n; /* word count */
    uint32_t pos;
    int big;
    const spv_walk_info *info;
    spv_item_fn fn;
    void *user;
    int depth;
} spv_walker;

static const spv_operand_desc spv_rest_ids[1] = {{SPV_OK_ID, SPV_Q_STAR, 1, 0, 0xFFFFu}};

static xxbyte_status walk_list(spv_walker *w, const spv_operand_desc *d, uint32_t count);

static xxbyte_status emit(spv_walker *w, uint32_t kind, uint32_t enum_kind, uint32_t count, uint64_t format)
{
    spv_item it;
    it.kind = kind;
    it.enum_kind = enum_kind;
    it.word = w->pos;
    it.count = count;
    it.format = format;
    w->pos += count;
    if (w->fn != NULL) {
        int r = w->fn(w->user, &it);
        if (r != 0) {
            return (xxbyte_status)r;
        }
    }
    return XXBYTE_STATUS_OK;
}

static xxbyte_status walk_one(spv_walker *w, const spv_operand_desc *d)
{
    uint32_t v, i;
    xxbyte_status st;
    if (w->pos >= w->n) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION; /* expected more operands */
    }
    v = xxbyte_spirv_word(w->code, w->pos, w->big);
    switch (d->kind) {
        case SPV_OK_RTYPE:
        case SPV_OK_RESULT:
        case SPV_OK_ID:
        case SPV_OK_EXTSET:
            if (v == 0) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION; /* Id is 0 */
            }
            return emit(w, d->kind, 0, 1, 0);
        case SPV_OK_LIT:
        case SPV_OK_F32: return emit(w, d->kind, 0, 1, 0);
        case SPV_OK_STR:
            for (i = w->pos; i < w->n; ++i) {
                uint32_t x = xxbyte_spirv_word(w->code, i, w->big);
                if ((x & 0xFFu) == 0 || (x & 0xFF00u) == 0 || (x & 0xFF0000u) == 0 || (x & 0xFF000000u) == 0) {
                    return emit(w, d->kind, 0, i - w->pos + 1u, 0);
                }
            }
            return XXBYTE_STATUS_INVALID_INSTRUCTION; /* truncated string */
        case SPV_OK_ENUM: {
            const spv_enum_value *e = xxbyte_spirv_find_enum(d->enum_kind, v);
            if (e == NULL) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION;
            }
            st = emit(w, d->kind, d->enum_kind, 1, 0);
            if (st != XXBYTE_STATUS_OK || e->count == 0) {
                return st;
            }
            if (++w->depth > 8) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION;
            }
            st = walk_list(w, &spv_operands[e->first], e->count);
            --w->depth;
            return st;
        }
        case SPV_OK_MASK: {
            uint32_t bit;
            for (bit = 0; bit < 32u; ++bit) {
                if ((v >> bit) & 1u) {
                    if (xxbyte_spirv_find_enum(d->enum_kind, UINT32_C(1) << bit) == NULL) {
                        return XXBYTE_STATUS_INVALID_INSTRUCTION;
                    }
                }
            }
            st = emit(w, d->kind, d->enum_kind, 1, 0);
            if (st != XXBYTE_STATUS_OK) {
                return st;
            }
            if (++w->depth > 8) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION;
            }
            for (bit = 0; bit < 32u && st == XXBYTE_STATUS_OK; ++bit) {
                if ((v >> bit) & 1u) {
                    const spv_enum_value *e = xxbyte_spirv_find_enum(d->enum_kind, UINT32_C(1) << bit);
                    if (e->count != 0) {
                        st = walk_list(w, &spv_operands[e->first], e->count);
                    }
                }
            }
            --w->depth;
            return st;
        }
        case SPV_OK_CTXNUM: {
            uint64_t f = w->info->ctx_format;
            uint32_t count = SPV_NUM_CLASS(f) == SPV_NUM_RAW ? w->n - w->pos : xxbyte_spirv_number_words(f);
            if ((count == 0 && SPV_NUM_CLASS(f) != SPV_NUM_RAW) || count > w->n - w->pos) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION;
            }
            return emit(w, d->kind, 0, count, f);
        }
        case SPV_OK_SWLIT: {
            uint64_t f = w->info->switch_format;
            uint32_t count = SPV_NUM_CLASS(f) == SPV_NUM_RAW ? 1u : xxbyte_spirv_number_words(f);
            if (count == 0 || count > w->n - w->pos) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION;
            }
            return emit(w, d->kind, 0, count, f);
        }
        case SPV_OK_EXTNUM: {
            int set = w->info->ext_set;
            const spv_ext_inst *x = set >= 0 ? xxbyte_spirv_find_ext((uint32_t)set, v) : NULL;
            if (set >= 0 && x == NULL && !spv_ext_sets[set].nonsemantic) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION;
            }
            st = emit(w, d->kind, 0, 1, 0);
            if (st != XXBYTE_STATUS_OK) {
                return st;
            }
            if (x != NULL) {
                return x->count ? walk_list(w, &spv_operands[x->first], x->count) : XXBYTE_STATUS_OK;
            }
            return walk_list(w, spv_rest_ids, 1);
        }
        case SPV_OK_SPECOP: {
            const spv_opcode_desc *op = xxbyte_spirv_find_opcode(v);
            uint32_t skip = 0;
            if (op == NULL || (op->flags & SPV_OPF_SPECOP) == 0) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION;
            }
            st = emit(w, d->kind, 0, 1, 0);
            if (st != XXBYTE_STATUS_OK) {
                return st;
            }
            while (skip < op->count && (spv_operands[op->first + skip].kind == SPV_OK_RTYPE || spv_operands[op->first + skip].kind == SPV_OK_RESULT)) {
                ++skip;
            }
            if (++w->depth > 8) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION;
            }
            st = walk_list(w, &spv_operands[op->first + skip], op->count - skip);
            --w->depth;
            return st;
        }
        default: return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
}

static xxbyte_status walk_list(spv_walker *w, const spv_operand_desc *d, uint32_t count)
{
    uint32_t i = 0, j;
    xxbyte_status st;
    while (i < count) {
        uint32_t g = d[i].group ? d[i].group : 1u;
        if (i + g > count) {
            g = count - i;
        }
        switch (d[i].quant) {
            case SPV_Q_OPT:
                if (w->pos < w->n) {
                    for (j = 0; j < g; ++j) {
                        if ((st = walk_one(w, &d[i + j])) != XXBYTE_STATUS_OK) {
                            return st;
                        }
                    }
                }
                i += g;
                break;
            case SPV_Q_STAR:
                while (w->pos < w->n) {
                    for (j = 0; j < g; ++j) {
                        if ((st = walk_one(w, &d[i + j])) != XXBYTE_STATUS_OK) {
                            return st;
                        }
                    }
                }
                i += g;
                break;
            default:
                if ((st = walk_one(w, &d[i])) != XXBYTE_STATUS_OK) {
                    return st;
                }
                ++i;
                break;
        }
    }
    return XXBYTE_STATUS_OK;
}

xxbyte_status xxbyte_spirv_walk(const uint8_t *code, uint32_t word_count, int big, const spv_opcode_desc *op, const spv_walk_info *info, spv_item_fn fn,
                                void *user)
{
    spv_walker w;
    xxbyte_status st;
    w.code = code;
    w.n = word_count;
    w.pos = 1;
    w.big = big;
    w.info = info;
    w.fn = fn;
    w.user = user;
    w.depth = 0;
    st = walk_list(&w, op->count ? &spv_operands[op->first] : NULL, op->count);
    if (st == XXBYTE_STATUS_OK && w.pos != w.n) {
        st = XXBYTE_STATUS_INVALID_INSTRUCTION; /* expected no more operands */
    }
    return st;
}

/* ----------------------------------------------------------------- strings */

size_t xxbyte_spirv_get_string(const uint8_t *code, uint32_t word, uint32_t count, int big, char *dst, size_t capacity)
{
    size_t n = 0;
    uint32_t i, k;
    /* the first character is the low-order byte of the word (big: 0 reads
     * the bytes in file order, as spirv-dis matches import names) */
    for (i = 0; i < count; ++i) {
        for (k = 0; k < 4u; ++k) {
            char c = (char)code[4u * ((size_t)word + i) + (big ? 3u - k : k)];
            if (c == '\0') {
                goto done;
            }
            if (dst != NULL && n + 1u < capacity) {
                dst[n] = c;
            }
            ++n;
        }
    }
done:
    if (dst != NULL && capacity != 0) {
        dst[n < capacity ? n : capacity - 1u] = '\0';
    }
    return n;
}

int xxbyte_spirv_print_string(xx_buf_t *out, const uint8_t *code, uint32_t word, uint32_t count, int big)
{
    uint32_t i, k;
    if (!xx_buf_append_char(out, '"')) {
        return 0;
    }
    for (i = 0; i < count; ++i) {
        for (k = 0; k < 4u; ++k) {
            char c = (char)code[4u * ((size_t)word + i) + (big ? 3u - k : k)];
            if (c == '\0') {
                return xx_buf_append_char(out, '"') ? 1 : 0;
            }
            if ((c == '"' || c == '\\') && !xx_buf_append_char(out, '\\')) {
                return 0;
            }
            if (!xx_buf_append_char(out, c)) {
                return 0;
            }
        }
    }
    return xx_buf_append_char(out, '"') ? 1 : 0;
}

/* ------------------------------------------------------------------ context */

#define SPV_ID_DEFINED 0x01u
#define SPV_ID_TYPE 0x02u
#define SPV_ID_HAS_TYPE 0x04u
#define SPV_ID_EXTSET 0x08u
#define SPV_T_OTHER 0u
#define SPV_T_INT 1u
#define SPV_T_FLOAT 2u

typedef struct spv_id_info {
    uint32_t id; /* 0 = empty slot */
    uint8_t flags;
    uint8_t tkind;
    uint16_t ext_set; /* 1 + spv_ext_sets index */
    uint32_t width;
    uint32_t enc; /* INT: signedness; FLOAT: 1 + FP encoding, 0 none */
    uint32_t type_id;
} spv_id_info;

struct xxbyte_spirv_context {
    spv_id_info *slots;
    uint32_t capacity; /* power of two */
    uint32_t count;
};

xxbyte_spirv_context *xxbyte_spirv_context_create(void)
{
    xxbyte_spirv_context *c = (xxbyte_spirv_context *)xx_mem_alloc(sizeof(*c));
    if (c != NULL) {
        memset(c, 0, sizeof(*c));
    }
    return c;
}

void xxbyte_spirv_context_destroy(xxbyte_spirv_context *context)
{
    if (context != NULL) {
        xx_mem_free(context->slots);
        xx_mem_free(context);
    }
}

void xxbyte_spirv_context_reset(xxbyte_spirv_context *context)
{
    if (context != NULL && context->slots != NULL) {
        memset(context->slots, 0, sizeof(spv_id_info) * context->capacity);
        context->count = 0;
    }
}

static uint32_t spv_hash(uint32_t id)
{
    id ^= id >> 16;
    id *= 0x7FEB352Du;
    id ^= id >> 15;
    id *= 0x846CA68Bu;
    id ^= id >> 16;
    return id;
}

static const spv_id_info *ctx_find(const xxbyte_spirv_context *c, uint32_t id)
{
    uint32_t i;
    if (c == NULL || c->slots == NULL || id == 0) {
        return NULL;
    }
    for (i = spv_hash(id) & (c->capacity - 1u);; i = (i + 1u) & (c->capacity - 1u)) {
        if (c->slots[i].id == id) {
            return &c->slots[i];
        }
        if (c->slots[i].id == 0) {
            return NULL;
        }
    }
}

static spv_id_info *ctx_insert(xxbyte_spirv_context *c, uint32_t id)
{
    uint32_t i;
    if (c->slots == NULL || (c->count + 1u) * 2u > c->capacity) {
        uint32_t cap = c->capacity ? c->capacity * 2u : 64u, k;
        spv_id_info *old = c->slots, *s;
        if (cap == 0 || cap > UINT32_C(0x40000000)) {
            return NULL;
        }
        s = (spv_id_info *)xx_mem_alloc(sizeof(spv_id_info) * cap);
        if (s == NULL) {
            return NULL;
        }
        memset(s, 0, sizeof(spv_id_info) * cap);
        for (k = 0; k < c->capacity; ++k) {
            if (old[k].id != 0) {
                for (i = spv_hash(old[k].id) & (cap - 1u); s[i].id != 0; i = (i + 1u) & (cap - 1u)) {
                }
                s[i] = old[k];
            }
        }
        xx_mem_free(old);
        c->slots = s;
        c->capacity = cap;
    }
    for (i = spv_hash(id) & (c->capacity - 1u);; i = (i + 1u) & (c->capacity - 1u)) {
        if (c->slots[i].id == id) {
            return &c->slots[i];
        }
        if (c->slots[i].id == 0) {
            memset(&c->slots[i], 0, sizeof(c->slots[i]));
            c->slots[i].id = id;
            ++c->count;
            return &c->slots[i];
        }
    }
}

static uint64_t type_format(const spv_id_info *t)
{
    if (t->tkind == SPV_T_INT) {
        return SPV_NUM_MAKE(t->enc ? SPV_NUM_SINT : SPV_NUM_UINT, t->width, 0);
    }
    if (t->enc != 0) {
        return SPV_NUM_MAKE(SPV_NUM_ENCODED, t->width, t->enc - 1u);
    }
    return SPV_NUM_MAKE(SPV_NUM_FLOAT, t->width, 0);
}

static int insn_big(const xxbyte_instruction *insn)
{
    return (insn->mode & 0xFu) == XXBYTE_SPIRV_MODE_BE;
}

xxbyte_status xxbyte_spirv_context_add(xxbyte_spirv_context *context, const xxbyte_instruction *instruction)
{
    const uint8_t *code;
    uint32_t opcode, result = 0, rtype = 0, i, n;
    const spv_opcode_desc *op;
    spv_id_info *info;
    int big;
    if (context == NULL || instruction == NULL || instruction->code == NULL || instruction->size < 4u) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    code = instruction->code;
    big = insn_big(instruction);
    opcode = instruction->opcode;
    op = xxbyte_spirv_find_opcode(opcode);
    if (op == NULL) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    n = instruction->size / 4u;
    for (i = 0; i < instruction->operand_count && i < 2u; ++i) {
        unsigned k = XXBYTE_SPIRV_OPKIND(instruction->operands[i].flags);
        if (k == XXBYTE_SPIRV_OPKIND_RESULT) {
            result = (uint32_t)instruction->operands[i].value;
        } else if (k == XXBYTE_SPIRV_OPKIND_RESULT_TYPE) {
            rtype = (uint32_t)instruction->operands[i].value;
        }
    }
    if (result == 0) {
        return XXBYTE_STATUS_OK;
    }
    info = ctx_insert(context, result);
    if (info == NULL) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    info->flags |= SPV_ID_DEFINED;
    if (rtype != 0) {
        info->flags |= SPV_ID_HAS_TYPE;
        info->type_id = rtype;
    }
    if (op->flags & SPV_OPF_TYPE) {
        info->flags |= SPV_ID_TYPE;
        if (opcode == 21u && n >= 4u) { /* OpTypeInt */
            info->tkind = SPV_T_INT;
            info->width = xxbyte_spirv_word(code, 2, big);
            info->enc = xxbyte_spirv_word(code, 3, big) != 0;
        } else if (opcode == 22u && n >= 3u) { /* OpTypeFloat */
            info->tkind = SPV_T_FLOAT;
            info->width = xxbyte_spirv_word(code, 2, big);
            info->enc = n >= 4u ? xxbyte_spirv_word(code, 3, big) + 1u : 0;
        }
    }
    if (opcode == 11u && n >= 3u) { /* OpExtInstImport */
        char name[256];
        /* spirv-dis matches the import name in file byte order (it prints
         * it in word order): a big-endian module names "GLSL.std.450" with
         * the bytes "GLSL" in the file, printed "LSLG..." */
        size_t len = xxbyte_spirv_get_string(code, 2, n - 2u, 0, name, sizeof(name));
        int set = len < sizeof(name) ? xxbyte_spirv_match_set(name, len) : -1;
        if (set >= 0) {
            info->flags |= SPV_ID_EXTSET;
            info->ext_set = (uint16_t)(set + 1);
        }
    }
    return XXBYTE_STATUS_OK;
}

int xxbyte_spirv_context_type(const xxbyte_spirv_context *context, uint32_t id, uint32_t *width, uint32_t *sign_or_encoding)
{
    const spv_id_info *t = ctx_find(context, id);
    if (t == NULL || !(t->flags & SPV_ID_TYPE)) {
        return XXBYTE_SPIRV_TYPE_NONE;
    }
    if (width) {
        *width = t->width;
    }
    if (sign_or_encoding) {
        *sign_or_encoding = t->enc;
    }
    return t->tkind == SPV_T_INT ? XXBYTE_SPIRV_TYPE_INT : t->tkind == SPV_T_FLOAT ? XXBYTE_SPIRV_TYPE_FLOAT : XXBYTE_SPIRV_TYPE_OTHER;
}

int xxbyte_spirv_context_defined(const xxbyte_spirv_context *context, uint32_t id)
{
    const spv_id_info *v = ctx_find(context, id);
    return v != NULL && (v->flags & SPV_ID_DEFINED) != 0;
}

uint32_t xxbyte_spirv_context_value_type(const xxbyte_spirv_context *context, uint32_t id)
{
    const spv_id_info *v = ctx_find(context, id);
    return v != NULL && (v->flags & SPV_ID_HAS_TYPE) ? v->type_id : 0;
}

int xxbyte_spirv_context_ext_set(const xxbyte_spirv_context *context, uint32_t id)
{
    const spv_id_info *v = ctx_find(context, id);
    return v != NULL && (v->flags & SPV_ID_EXTSET) ? (int)v->ext_set - 1 : -1;
}

/* ------------------------------------------------------------------ decode */

static xxbyte_status spirv_check_mode(uint32_t mode)
{
    uint32_t order = mode & 0xFu;
    if ((order != XXBYTE_SPIRV_MODE_LE && order != XXBYTE_SPIRV_MODE_BE) || (mode & ~(uint32_t)(0xFu | XXBYTE_SPIRV_LIST_OPTIONS)) != 0) {
        return XXBYTE_STATUS_UNSUPPORTED_MODE;
    }
    return XXBYTE_STATUS_OK;
}

typedef struct spv_fill {
    xxbyte_instruction *insn;
    const uint8_t *code;
    int big;
    uint32_t total;
    uint32_t cases;
    int ext_set;
} spv_fill;

static int fill_item(void *user, const spv_item *it)
{
    spv_fill *f = (spv_fill *)user;
    xxbyte_operand *o;
    uint32_t v;
    if (it->kind == SPV_OK_SWLIT) {
        ++f->cases;
    }
    if (f->total++ >= XXBYTE_MAX_OPERANDS) {
        return 0;
    }
    o = &f->insn->operands[f->insn->operand_count++];
    memset(o, 0, sizeof(*o));
    o->flags = (uint16_t)(it->kind << 12);
    o->size = 4u * it->count;
    v = it->count ? xxbyte_spirv_word(f->code, it->word, f->big) : 0;
    switch (it->kind) {
        case SPV_OK_RTYPE:
        case SPV_OK_RESULT:
        case SPV_OK_ID:
        case SPV_OK_EXTSET:
            o->type = XXBYTE_OPERAND_INDEX;
            o->kind = (uint8_t)XXBYTE_SPIRV_INDEX_ID;
            o->value = v;
            if (it->kind == SPV_OK_EXTSET) {
                o->extra = (uint64_t)(f->ext_set + 1);
            }
            break;
        case SPV_OK_STR:
            o->type = XXBYTE_OPERAND_BYTES;
            o->value = 4 * (int64_t)it->word;
            o->size = (uint32_t)xxbyte_spirv_get_string(f->code, it->word, it->count, f->big, NULL, 0);
            break;
        case SPV_OK_ENUM:
        case SPV_OK_MASK:
            o->type = XXBYTE_OPERAND_IMMEDIATE;
            o->value = v;
            o->extra = it->enum_kind;
            break;
        case SPV_OK_CTXNUM:
        case SPV_OK_SWLIT: {
            uint32_t cls = SPV_NUM_CLASS(it->format), width = SPV_NUM_WIDTH(it->format);
            uint64_t x = v;
            if (it->count >= 2u) {
                x |= (uint64_t)xxbyte_spirv_word(f->code, it->word + 1u, f->big) << 32;
            }
            o->extra = it->format;
            o->value = (int64_t)x;
            o->type = XXBYTE_OPERAND_IMMEDIATE;
            if (cls == SPV_NUM_SINT) {
                o->flags |= XXBYTE_OPERAND_FLAG_SIGNED;
                if (it->count == 1u) {
                    o->value = (int64_t)(int32_t)v;
                }
            } else if (cls == SPV_NUM_FLOAT && ((width == 32u && it->count == 1u) || it->count == 2u)) {
                o->type = XXBYTE_OPERAND_FLOAT;
                o->size = it->count == 1u ? 4u : 8u;
            }
            if (it->count >= 2u) {
                o->flags |= XXBYTE_OPERAND_FLAG_WIDE;
            }
            break;
        }
        default:
            o->type = XXBYTE_OPERAND_IMMEDIATE;
            o->value = v;
            break;
    }
    return 0;
}

static uint32_t spirv_group(uint32_t opcode)
{
    switch (opcode) {
        case 57u: return XXBYTE_GROUP_CALL;                                  /* OpFunctionCall */
        case 249u: return XXBYTE_GROUP_JUMP | XXBYTE_GROUP_STOP;             /* OpBranch */
        case 250u: return XXBYTE_GROUP_CONDITIONAL | XXBYTE_GROUP_STOP;      /* OpBranchConditional */
        case 251u: return XXBYTE_GROUP_SWITCH | XXBYTE_GROUP_STOP;           /* OpSwitch */
        case 253u:                                                           /* OpReturn */
        case 254u: return XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP;           /* OpReturnValue */
        case 252u:                                                           /* OpKill */
        case 255u:                                                           /* OpUnreachable */
        case 4416u:                                                          /* OpTerminateInvocation */
        case 4448u:                                                          /* OpIgnoreIntersectionKHR */
        case 4449u:                                                          /* OpTerminateRayKHR */
        case 5121u:                                                          /* OpAbortKHR */
        case 5294u: return XXBYTE_GROUP_STOP;                                /* OpEmitMeshTasksEXT */
        default: return XXBYTE_GROUP_NONE;
    }
}

/* Literal formats and the extended set from the decode context; also the
 * module checks spirv-dis makes. */
static xxbyte_status spirv_context_info(const xxbyte_spirv_context *ctx, const uint8_t *code, uint32_t n, int big, const spv_opcode_desc *op,
                                        spv_walk_info *info)
{
    uint32_t opcode = op->opcode;
    info->ctx_format = 0;
    info->switch_format = 0;
    info->ext_set = -1;
    if (ctx == NULL) {
        return XXBYTE_STATUS_OK;
    }
    if (op->count >= 2u && n >= 3u && spv_operands[op->first].kind == SPV_OK_RTYPE && spv_operands[op->first + 1u].kind == SPV_OK_RESULT) {
        const spv_id_info *r = ctx_find(ctx, xxbyte_spirv_word(code, 2, big));
        if (r != NULL && (r->flags & SPV_ID_DEFINED)) {
            return XXBYTE_STATUS_INVALID_INSTRUCTION; /* defined more than once */
        }
    } else if (op->count >= 1u && n >= 2u && spv_operands[op->first].kind == SPV_OK_RESULT) {
        const spv_id_info *r = ctx_find(ctx, xxbyte_spirv_word(code, 1, big));
        if (r != NULL && (r->flags & SPV_ID_DEFINED)) {
            return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
    }
    if ((opcode == 43u || opcode == 50u) && n >= 2u) { /* OpConstant, OpSpecConstant */
        const spv_id_info *t = ctx_find(ctx, xxbyte_spirv_word(code, 1, big));
        if (t == NULL || !(t->flags & SPV_ID_TYPE) || (t->tkind != SPV_T_INT && t->tkind != SPV_T_FLOAT)) {
            return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
        info->ctx_format = type_format(t);
    } else if (opcode == 251u && n > 3u) { /* OpSwitch: spirv-dis looks at the selector at the first case */
        const spv_id_info *s = ctx_find(ctx, xxbyte_spirv_word(code, 1, big)), *t;
        if (s == NULL || !(s->flags & SPV_ID_HAS_TYPE)) {
            return XXBYTE_STATUS_INVALID_INSTRUCTION; /* no type, or a type */
        }
        t = ctx_find(ctx, s->type_id);
        if (t == NULL || t->tkind != SPV_T_INT) {
            return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
        info->switch_format = type_format(t);
    } else if ((opcode == 12u || opcode == 4433u) && n >= 4u) { /* OpExtInst */
        const spv_id_info *s = ctx_find(ctx, xxbyte_spirv_word(code, 3, big));
        if (s == NULL || !(s->flags & SPV_ID_EXTSET)) {
            return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
        info->ext_set = (int)s->ext_set - 1;
    }
    return XXBYTE_STATUS_OK;
}

static xxbyte_status spirv_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    int big = (mode & 0xFu) == XXBYTE_SPIRV_MODE_BE;
    uint32_t w0, wc;
    const spv_opcode_desc *op;
    spv_walk_info info;
    spv_fill fill;
    xxbyte_status st;
    (void)address;
    if (code_size < 4u) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    w0 = xxbyte_spirv_word(code, 0, big);
    wc = w0 >> 16;
    if (wc == 0) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    if ((size_t)wc * 4u > code_size) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    op = xxbyte_spirv_find_opcode(w0 & 0xFFFFu);
    if (op == NULL) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    st = spirv_context_info((const xxbyte_spirv_context *)context, code, wc, big, op, &info);
    if (st != XXBYTE_STATUS_OK) {
        return st;
    }
    memset(&fill, 0, sizeof(fill));
    fill.insn = insn;
    fill.code = code;
    fill.big = big;
    fill.ext_set = info.ext_set;
    insn->operand_count = 0;
    st = xxbyte_spirv_walk(code, wc, big, op, &info, fill_item, &fill);
    if (st != XXBYTE_STATUS_OK) {
        memset(insn->operands, 0, sizeof(insn->operands));
        insn->operand_count = 0;
        return st;
    }
    if (op->opcode == 11u) { /* OpExtInstImport: spirv-dis knows the name */
        char name[256];
        size_t len = xxbyte_spirv_get_string(code, 2, wc - 2u, 0, name, sizeof(name)); /* file byte order */
        if (len >= sizeof(name) || xxbyte_spirv_match_set(name, len) < 0) {
            memset(insn->operands, 0, sizeof(insn->operands));
            insn->operand_count = 0;
            return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
    }
    insn->size = wc * 4u;
    insn->opcode = op->opcode;
    insn->id = op->opcode + 1u;
    insn->group = spirv_group(op->opcode);
    insn->mnemonic = op->name;
    if (op->opcode == 251u) {
        insn->table_count = fill.cases;
        insn->table_offset = 12u;
    }
    return XXBYTE_STATUS_OK;
}

/* ------------------------------------------------------------------ format */

int xxbyte_spirv_print_id(xxbyte_fmt *fmt, const xxbyte_instruction *insn, uint32_t id)
{
    xxbyte_operand entry;
    int r;
    memset(&entry, 0, sizeof(entry));
    entry.type = XXBYTE_OPERAND_INDEX;
    entry.kind = (uint8_t)XXBYTE_SPIRV_INDEX_ID;
    entry.flags = (uint16_t)(XXBYTE_SPIRV_OPKIND_ID << 12);
    entry.size = 4;
    entry.value = id;
    r = xxbyte_fmt_resolve_entry(fmt, insn, &entry);
    if (r != 0) {
        return r > 0;
    }
    return xxbyte_fmt_printf(fmt, "%%%u", (unsigned)id);
}

typedef struct spv_printer {
    xxbyte_fmt *fmt;
    const xxbyte_instruction *insn;
    const uint8_t *code;
    int big;
    int ext_set;
    uint32_t last_extnum;
} spv_printer;

static int print_item(void *user, const spv_item *it)
{
    spv_printer *p = (spv_printer *)user;
    xxbyte_fmt *fmt = p->fmt;
    uint32_t v = it->count ? xxbyte_spirv_word(p->code, it->word, p->big) : 0;
    if (it->kind == SPV_OK_RESULT) {
        return 0; /* printed before the mnemonic */
    }
    if (it->kind == SPV_OK_CTXNUM || it->kind == SPV_OK_SWLIT) {
        uint32_t words[2] = {0, 0}, i;
        size_t mark = xxbyte_fmt_mark(fmt);
        if (!xxbyte_fmt_char(fmt, ' ')) {
            return XXBYTE_STATUS_OUT_OF_MEMORY;
        }
        if (SPV_NUM_CLASS(it->format) == SPV_NUM_RAW && it->count == 2u) {
            if (!xxbyte_fmt_printf(fmt, "0x%08x%08x", (unsigned)xxbyte_spirv_word(p->code, it->word + 1u, p->big), (unsigned)v)) {
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
        } else if (SPV_NUM_CLASS(it->format) == SPV_NUM_RAW) {
            for (i = 0; i < it->count; ++i) {
                if (!xxbyte_fmt_printf(fmt, i ? " 0x%08x" : "0x%08x", (unsigned)xxbyte_spirv_word(p->code, it->word + i, p->big))) {
                    return XXBYTE_STATUS_OUT_OF_MEMORY;
                }
            }
        } else if (it->count <= 2u) {
            for (i = 0; i < it->count; ++i) {
                words[i] = xxbyte_spirv_word(p->code, it->word + i, p->big);
            }
            if (!xxbyte_spirv_print_number(fmt->out, it->format, words, it->count)) {
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
        }
        (void)mark; /* a literal spirv-dis prints as nothing keeps its separator */
        return 0;
    }
    if (!xxbyte_fmt_char(fmt, ' ')) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    switch (it->kind) {
        case SPV_OK_RTYPE:
        case SPV_OK_ID:
        case SPV_OK_EXTSET:
            if (!xxbyte_spirv_print_id(fmt, p->insn, v)) {
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
            break;
        case SPV_OK_LIT:
            if (!xxbyte_fmt_printf(fmt, "%u", (unsigned)v)) {
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
            break;
        case SPV_OK_F32:
            if (!xxbyte_spirv_print_float32(fmt->out, v)) {
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
            break;
        case SPV_OK_STR:
            if (!xxbyte_spirv_print_string(fmt->out, p->code, it->word, it->count, p->big)) {
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
            break;
        case SPV_OK_ENUM: {
            const spv_enum_value *e = xxbyte_spirv_find_enum(it->enum_kind, v);
            if (!xxbyte_fmt_str(fmt, e ? e->name : "?")) {
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
            break;
        }
        case SPV_OK_MASK: {
            uint32_t bit;
            int first = 1;
            if (v == 0) {
                const spv_enum_value *e = xxbyte_spirv_find_enum(it->enum_kind, 0);
                if (e != NULL && !xxbyte_fmt_str(fmt, e->name)) {
                    return XXBYTE_STATUS_OUT_OF_MEMORY;
                }
                break;
            }
            for (bit = 0; bit < 32u; ++bit) {
                if ((v >> bit) & 1u) {
                    const spv_enum_value *e = xxbyte_spirv_find_enum(it->enum_kind, UINT32_C(1) << bit);
                    if ((!first && !xxbyte_fmt_char(fmt, '|')) || !xxbyte_fmt_str(fmt, e ? e->name : "?")) {
                        return XXBYTE_STATUS_OUT_OF_MEMORY;
                    }
                    first = 0;
                }
            }
            break;
        }
        case SPV_OK_EXTNUM: {
            const spv_ext_inst *x = p->ext_set >= 0 ? xxbyte_spirv_find_ext((uint32_t)p->ext_set, v) : NULL;
            if (!(x ? xxbyte_fmt_str(fmt, x->name) : xxbyte_fmt_printf(fmt, "%u", (unsigned)v))) {
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
            break;
        }
        case SPV_OK_SPECOP: {
            const spv_opcode_desc *op = xxbyte_spirv_find_opcode(v);
            if (!xxbyte_fmt_str(fmt, op ? op->name + 2 : "?")) {
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
            break;
        }
        default: break;
    }
    return 0;
}

static void info_from_insn(const xxbyte_instruction *insn, spv_walk_info *info)
{
    uint32_t i;
    info->ctx_format = 0;
    info->switch_format = 0;
    info->ext_set = -1;
    for (i = 0; i < insn->operand_count; ++i) {
        unsigned k = XXBYTE_SPIRV_OPKIND(insn->operands[i].flags);
        if (k == XXBYTE_SPIRV_OPKIND_NUMBER) {
            info->ctx_format = insn->operands[i].extra;
        } else if (k == XXBYTE_SPIRV_OPKIND_SWITCH_LITERAL) {
            info->switch_format = insn->operands[i].extra;
        } else if (k == XXBYTE_SPIRV_OPKIND_EXT_SET) {
            info->ext_set = (int)insn->operands[i].extra - 1;
        }
    }
}

static int spirv_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    const spv_opcode_desc *op = xxbyte_spirv_find_opcode(insn->opcode);
    spv_walk_info info;
    spv_printer p;
    uint32_t i;
    int big = insn_big(insn);
    if (op == NULL || insn->code == NULL) {
        return 0;
    }
    info_from_insn(insn, &info);
    for (i = 0; i < insn->operand_count && i < 2u; ++i) {
        if (XXBYTE_SPIRV_OPKIND(insn->operands[i].flags) == XXBYTE_SPIRV_OPKIND_RESULT) {
            /* "%id = " goes before the mnemonic the core has printed */
            char saved[128];
            size_t len = strlen(insn->mnemonic), end = xxbyte_fmt_mark(fmt);
            if (len >= sizeof(saved) || end < len || fmt->out->data == NULL) {
                return 0;
            }
            memcpy(saved, fmt->out->data + end - len, len);
            saved[len] = '\0';
            xxbyte_fmt_rewind(fmt, end - len);
            if (!xxbyte_spirv_print_id(fmt, insn, (uint32_t)insn->operands[i].value) || !xxbyte_fmt_str(fmt, " = ") || !xxbyte_fmt_str(fmt, saved)) {
                return 0;
            }
            break;
        }
    }
    p.fmt = fmt;
    p.insn = insn;
    p.code = insn->code;
    p.big = big;
    p.ext_set = info.ext_set;
    p.last_extnum = 0;
    return xxbyte_spirv_walk(insn->code, insn->size / 4u, big, op, &info, print_item, &p) == XXBYTE_STATUS_OK;
}

typedef struct spv_case_find {
    uint32_t want;
    uint32_t seen;
    int state; /* 1 after the wanted literal */
    int64_t key;
    int64_t target;
    const uint8_t *code;
    int big;
} spv_case_find;

static int case_item(void *user, const spv_item *it)
{
    spv_case_find *c = (spv_case_find *)user;
    if (it->kind == SPV_OK_SWLIT) {
        if (c->seen++ == c->want) {
            uint64_t x = xxbyte_spirv_word(c->code, it->word, c->big);
            if (it->count >= 2u) {
                x |= (uint64_t)xxbyte_spirv_word(c->code, it->word + 1u, c->big) << 32;
            } else if (SPV_NUM_CLASS(it->format) == SPV_NUM_SINT) {
                x = (uint64_t)(int64_t)(int32_t)(uint32_t)x;
            }
            c->key = (int64_t)x;
            c->state = 1;
        }
    } else if (c->state == 1 && it->kind == SPV_OK_ID) {
        c->target = xxbyte_spirv_word(c->code, it->word, c->big);
        c->state = 2;
    }
    return 0;
}

static xxbyte_status spirv_switch_entry(const xxbyte_instruction *insn, uint32_t index, int64_t *key, int64_t *target)
{
    const spv_opcode_desc *op = xxbyte_spirv_find_opcode(insn->opcode);
    spv_walk_info info;
    spv_case_find c;
    xxbyte_status st;
    if (op == NULL || insn->code == NULL || index >= insn->table_count) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    info_from_insn(insn, &info);
    memset(&c, 0, sizeof(c));
    c.want = index;
    c.code = insn->code;
    c.big = insn_big(insn);
    st = xxbyte_spirv_walk(insn->code, insn->size / 4u, c.big, op, &info, case_item, &c);
    if (st != XXBYTE_STATUS_OK || c.state != 2) {
        return st != XXBYTE_STATUS_OK ? st : XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    if (key) {
        *key = c.key;
    }
    if (target) {
        *target = c.target;
    }
    return XXBYTE_STATUS_OK;
}

static size_t spirv_unit_size(uint32_t mode)
{
    (void)mode;
    return 4u;
}

xxbyte_status xxbyte_spirv_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

const xxbyte_family_ops xxbyte_spirv_ops = {
    XXBYTE_FAMILY_SPIRV, XXBYTE_SPIRV_MODE_LE, spirv_check_mode, spirv_decode, spirv_switch_entry, spirv_format_operands, spirv_unit_size, xxbyte_spirv_list_file,
};

#endif
