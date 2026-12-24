/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * GameMaker data files (FORM: GEN8, CODE, VARI, FUNC, STRG) and the listing
 * of a code entry in the layout of UndertaleModTool's disassembler.
 */

#include "xxbyte_gamemaker_internal.h"

#include <xxfclib/memory/xx_memory.h>

#include <string.h>

#if XXBYTE_USE_GAMEMAKER

struct xxbyte_gamemaker_file {
    uint32_t mode;
    xxbyte_gamemaker_context context;
    xxbyte_gamemaker_string *strings;
    xxbyte_gamemaker_variable *variables;
    xxbyte_gamemaker_string *functions;
    xxbyte_gamemaker_ref *refs;
    xxbyte_gamemaker_code *codes;
    uint32_t code_count;
    xxbyte_gamemaker_local *locals;
    const uint8_t *data;
    size_t size;
};

typedef struct gm_chunk {
    size_t at; /* data offset */
    size_t size;
    int present;
} gm_chunk;

static uint32_t rd32(const uint8_t *data, size_t size, size_t at, int *bad)
{
    if (at > size || size - at < 4) {
        *bad = 1;
        return 0;
    }
    return (uint32_t)data[at] | ((uint32_t)data[at + 1] << 8) | ((uint32_t)data[at + 2] << 16) | ((uint32_t)data[at + 3] << 24);
}

/* A string pointer (to the characters, the length before them). */
static xxbyte_gamemaker_string rd_string(const uint8_t *data, size_t size, uint32_t pointer, int *bad)
{
    xxbyte_gamemaker_string s;
    uint32_t length;

    s.data = "";
    s.size = 0;
    if (pointer == 0) {
        return s;
    }
    if (pointer < 4) {
        *bad = 1;
        return s;
    }
    length = rd32(data, size, (size_t)pointer - 4, bad);
    if (*bad || length > size - pointer) {
        *bad = 1;
        return s;
    }
    s.data = (const char *)data + pointer;
    s.size = length;
    return s;
}

static void *alloc_array(size_t count, size_t item)
{
    void *p;
    if (count == 0) {
        count = 1;
    }
    if (count > SIZE_MAX / item) {
        return NULL;
    }
    p = xx_mem_alloc(count * item);
    if (p != NULL) {
        memset(p, 0, count * item);
    }
    return p;
}

void xxbyte_gamemaker_free_file(xxbyte_gamemaker_file *file)
{
    if (file == NULL) {
        return;
    }
    xx_mem_free(file->strings);
    xx_mem_free(file->variables);
    xx_mem_free(file->functions);
    xx_mem_free(file->refs);
    xx_mem_free(file->codes);
    xx_mem_free(file->locals);
    xx_mem_free(file);
}

static int ref_less(const xxbyte_gamemaker_ref *a, const xxbyte_gamemaker_ref *b)
{
    return a->address < b->address || (a->address == b->address && (a->kind < b->kind || (a->kind == b->kind && a->index < b->index)));
}

/* Bottom-up merge sort (refs may be many; qsort is not used by the core). */
static int sort_refs(xxbyte_gamemaker_ref *refs, uint32_t count)
{
    xxbyte_gamemaker_ref *tmp;
    uint32_t width;

    if (count < 2) {
        return 1;
    }
    tmp = (xxbyte_gamemaker_ref *)alloc_array(count, sizeof(*tmp));
    if (tmp == NULL) {
        return 0;
    }
    for (width = 1; width < count; width *= 2) {
        uint32_t lo;
        for (lo = 0; lo < count; lo += 2 * width) {
            uint32_t mid = lo + width < count ? lo + width : count;
            uint32_t hi = lo + 2 * width < count ? lo + 2 * width : count;
            uint32_t i = lo, j = mid, k = lo;
            while (i < mid && j < hi) {
                tmp[k++] = ref_less(&refs[j], &refs[i]) ? refs[j++] : refs[i++];
            }
            while (i < mid) {
                tmp[k++] = refs[i++];
            }
            while (j < hi) {
                tmp[k++] = refs[j++];
            }
        }
        memcpy(refs, tmp, count * sizeof(*refs));
        if (width > UINT32_MAX / 2) {
            break;
        }
    }
    xx_mem_free(tmp);
    return 1;
}

/* Follows the chain of uses of one variable or function. */
static int add_chain(xxbyte_gamemaker_file *f, uint32_t *ref_count, uint32_t ref_capacity, uint32_t kind, uint32_t index, uint32_t uses, uint32_t first)
{
    uint64_t address = first;
    uint32_t k;
    int bad = 0;

    for (k = 0; k < uses; ++k) {
        uint32_t word;
        if (address + 8 > f->size || *ref_count >= ref_capacity) {
            return 0;
        }
        f->refs[*ref_count].address = address;
        f->refs[*ref_count].kind = kind;
        f->refs[*ref_count].index = index;
        ++*ref_count;
        if (k + 1 == uses) {
            break;
        }
        word = rd32(f->data, f->size, (size_t)address + 4, &bad);
        if (bad || (word & 0x07FFFFFFu) == 0) {
            return 0;
        }
        address += word & 0x07FFFFFFu;
    }
    return 1;
}

xxbyte_status xxbyte_gamemaker_parse_file(const uint8_t *data, size_t size, xxbyte_gamemaker_file **out)
{
    xxbyte_gamemaker_file *f;
    gm_chunk gen8, code, vari, func, strg;
    size_t at, end, total_refs = 0;
    uint32_t version, i, n;
    uint32_t ref_count = 0, ref_capacity;
    uint32_t variable_count = 0, function_count = 0;
    int bad = 0;

    if (out == NULL || (data == NULL && size != 0)) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    *out = NULL;
    if (size < 8) {
        return size >= 4 && memcmp(data, "FORM", 4) == 0 ? XXBYTE_STATUS_TRUNCATED : XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    if (memcmp(data, "FORM", 4) != 0) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    end = (size_t)rd32(data, size, 4, &bad);
    if (end > size - 8) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    end += 8;
    memset(&gen8, 0, sizeof(gen8));
    code = vari = func = strg = gen8;
    for (at = 8; at + 8 <= end;) {
        size_t csize = rd32(data, size, at + 4, &bad);
        gm_chunk *c = NULL;
        if (csize > end - at - 8) {
            return XXBYTE_STATUS_TRUNCATED;
        }
        if (memcmp(data + at, "GEN8", 4) == 0) {
            c = &gen8;
        } else if (memcmp(data + at, "CODE", 4) == 0) {
            c = &code;
        } else if (memcmp(data + at, "VARI", 4) == 0) {
            c = &vari;
        } else if (memcmp(data + at, "FUNC", 4) == 0) {
            c = &func;
        } else if (memcmp(data + at, "STRG", 4) == 0) {
            c = &strg;
        }
        if (c != NULL && !c->present) {
            c->present = 1;
            c->at = at + 8;
            c->size = csize;
        }
        at += 8 + csize;
    }
    if (!gen8.present || gen8.size < 2) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    version = data[gen8.at + 1];
    if (!xxbyte_gamemaker_mode_ok(version)) {
        return XXBYTE_STATUS_UNSUPPORTED_MODE;
    }
    f = (xxbyte_gamemaker_file *)alloc_array(1, sizeof(*f));
    if (f == NULL) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    f->mode = version;
    f->data = data;
    f->size = size;

    /* STRG: count, pointers to (length, characters, NUL) */
    if (strg.present && strg.size >= 4) {
        n = rd32(data, size, strg.at, &bad);
        if (n > (strg.size - 4) / 4) {
            goto malformed;
        }
        f->strings = (xxbyte_gamemaker_string *)alloc_array(n, sizeof(*f->strings));
        if (f->strings == NULL) {
            goto oom;
        }
        for (i = 0; i < n; ++i) {
            uint32_t p = rd32(data, size, strg.at + 4 + 4 * (size_t)i, &bad);
            f->strings[i] = rd_string(data, size, p + 4u, &bad);
            if (bad || p > UINT32_MAX - 4) {
                goto malformed;
            }
        }
        f->context.string_count = n;
    }
    f->context.strings = f->strings;

    /* VARI */
    if (vari.present) {
        size_t base = vari.at, entry = version >= 15 ? 20 : 12;
        if (version >= 15) {
            if (vari.size < 12) {
                goto malformed;
            }
            base += 12;
        }
        variable_count = (uint32_t)((vari.at + vari.size - base) / entry);
        f->variables = (xxbyte_gamemaker_variable *)alloc_array(variable_count, sizeof(*f->variables));
        if (f->variables == NULL) {
            goto oom;
        }
        for (i = 0; i < variable_count; ++i) {
            size_t e = base + i * entry;
            uint32_t uses;
            f->variables[i].name = rd_string(data, size, rd32(data, size, e, &bad), &bad);
            if (version >= 15) {
                f->variables[i].instance_type = (int32_t)rd32(data, size, e + 4, &bad);
                f->variables[i].var_id = (int32_t)rd32(data, size, e + 8, &bad);
            }
            uses = rd32(data, size, e + entry - 8, &bad);
            total_refs += uses;
        }
        if (bad) {
            goto malformed;
        }
    }
    /* FUNC */
    if (func.present) {
        size_t base = func.at;
        if (version >= 15) {
            if (func.size < 4) {
                goto malformed;
            }
            function_count = rd32(data, size, base, &bad);
            base += 4;
            if (function_count > (func.size - 4) / 12) {
                goto malformed;
            }
        } else {
            function_count = (uint32_t)(func.size / 12);
        }
        f->functions = (xxbyte_gamemaker_string *)alloc_array(function_count, sizeof(*f->functions));
        if (f->functions == NULL) {
            goto oom;
        }
        for (i = 0; i < function_count; ++i) {
            f->functions[i] = rd_string(data, size, rd32(data, size, base + i * 12, &bad), &bad);
            total_refs += rd32(data, size, base + i * 12 + 4, &bad);
        }
        if (bad) {
            goto malformed;
        }
    }
    if (total_refs > size / 8) {
        goto malformed; /* every use takes at least two words */
    }
    ref_capacity = (uint32_t)total_refs;
    f->refs = (xxbyte_gamemaker_ref *)alloc_array(ref_capacity, sizeof(*f->refs));
    if (f->refs == NULL) {
        goto oom;
    }
    for (i = 0; i < variable_count; ++i) {
        size_t e = vari.at + (version >= 15 ? 12 : 0) + i * (version >= 15 ? 20u : 12u);
        uint32_t uses = rd32(data, size, e + (version >= 15 ? 12 : 4), &bad);
        uint32_t first = rd32(data, size, e + (version >= 15 ? 16 : 8), &bad);
        if (uses != 0 && !add_chain(f, &ref_count, ref_capacity, XXBYTE_GAMEMAKER_REF_VARIABLE, i, uses, first)) {
            goto malformed;
        }
    }
    for (i = 0; i < function_count; ++i) {
        size_t e = func.at + (version >= 15 ? 4 : 0) + i * 12u;
        uint32_t uses = rd32(data, size, e + 4, &bad);
        uint32_t first = rd32(data, size, e + 8, &bad);
        if (uses != 0 && !add_chain(f, &ref_count, ref_capacity, XXBYTE_GAMEMAKER_REF_FUNCTION, i, uses, first)) {
            goto malformed;
        }
    }
    if (bad || !sort_refs(f->refs, ref_count)) {
        goto malformed;
    }
    f->context.variables = f->variables;
    f->context.variable_count = variable_count;
    f->context.functions = f->functions;
    f->context.function_count = function_count;
    f->context.refs = f->refs;
    f->context.ref_count = ref_count;

    /* CODE */
    if (code.present && code.size >= 4) {
        n = rd32(data, size, code.at, &bad);
        if (n > (code.size - 4) / 4) {
            goto malformed;
        }
        f->codes = (xxbyte_gamemaker_code *)alloc_array(n, sizeof(*f->codes));
        if (f->codes == NULL) {
            goto oom;
        }
        for (i = 0; i < n; ++i) {
            xxbyte_gamemaker_code *c = &f->codes[i];
            uint32_t p = rd32(data, size, code.at + 4 + 4 * (size_t)i, &bad);
            uint32_t k;
            c->name = rd_string(data, size, rd32(data, size, p, &bad), &bad);
            c->size = rd32(data, size, (size_t)p + 4, &bad);
            c->parent = -1;
            if (version <= 14) {
                c->address = (uint64_t)p + 8;
            } else {
                uint32_t counts = rd32(data, size, (size_t)p + 8, &bad);
                int32_t relative = (int32_t)rd32(data, size, (size_t)p + 12, &bad);
                c->locals = counts & 0xFFFFu;
                c->arguments = counts >> 16;
                c->address = (uint64_t)((int64_t)p + 12 + relative);
                c->offset = rd32(data, size, (size_t)p + 16, &bad);
                for (k = 0; k < i; ++k) {
                    /* an entry sharing the code of an earlier one is its child (2.3
                     * child function; UTMT does this in every version 15+); an
                     * empty entry is nobody's parent */
                    if (f->codes[k].parent < 0 && f->codes[k].size != 0 && f->codes[k].address == c->address) {
                        c->parent = (int32_t)k;
                        c->size = f->codes[k].size;
                        break;
                    }
                }
            }
            if (bad || (int64_t)c->address < 0 || c->address > size || c->size > size - c->address) {
                goto malformed;
            }
        }
        f->code_count = n;
    }
    /* FUNC code locals (15+): count, then per code: n, name, n x (index, name) */
    if (version >= 15 && func.present) {
        size_t p = func.at + 4 + (size_t)function_count * 12, fend = func.at + func.size;
        uint32_t entries, total = 0, used = 0, e;
        if (p + 4 <= fend) {
            size_t q;
            entries = rd32(data, size, p, &bad);
            q = p + 4;
            for (e = 0; e < entries && !bad; ++e) {
                uint32_t count = rd32(data, size, q, &bad);
                if (count > (fend - q) / 8) {
                    goto malformed;
                }
                total += count;
                q += 8 + (size_t)count * 8;
                if (q > fend) {
                    goto malformed;
                }
            }
            if (bad) {
                goto malformed;
            }
            f->locals = (xxbyte_gamemaker_local *)alloc_array(total, sizeof(*f->locals));
            if (f->locals == NULL) {
                goto oom;
            }
            q = p + 4;
            for (e = 0; e < entries; ++e) {
                uint32_t count = rd32(data, size, q, &bad), j;
                xxbyte_gamemaker_string name = rd_string(data, size, rd32(data, size, q + 4, &bad), &bad);
                xxbyte_gamemaker_local *list = f->locals + used;
                q += 8;
                for (j = 0; j < count; ++j) {
                    list[j].index = rd32(data, size, q, &bad);
                    list[j].name = rd_string(data, size, rd32(data, size, q + 4, &bad), &bad);
                    q += 8;
                }
                used += count;
                if (bad) {
                    goto malformed;
                }
                for (j = 0; j < f->code_count; ++j) {
                    xxbyte_gamemaker_code *c = &f->codes[j];
                    if (!c->has_locals && c->name.size == name.size && memcmp(c->name.data, name.data, name.size) == 0) {
                        c->has_locals = 1;
                        c->local_names = list;
                        c->local_count = count;
                    }
                }
            }
        }
    }
    *out = f;
    return XXBYTE_STATUS_OK;
malformed:
    xxbyte_gamemaker_free_file(f);
    return XXBYTE_STATUS_INVALID_INSTRUCTION;
oom:
    xxbyte_gamemaker_free_file(f);
    return XXBYTE_STATUS_OUT_OF_MEMORY;
}

uint32_t xxbyte_gamemaker_file_mode(const xxbyte_gamemaker_file *file)
{
    return file != NULL ? file->mode : 0;
}

uint32_t xxbyte_gamemaker_file_code_count(const xxbyte_gamemaker_file *file)
{
    return file != NULL ? file->code_count : 0;
}

const xxbyte_gamemaker_code *xxbyte_gamemaker_file_code(const xxbyte_gamemaker_file *file, uint32_t index)
{
    return file != NULL && index < file->code_count ? &file->codes[index] : NULL;
}

const xxbyte_gamemaker_context *xxbyte_gamemaker_file_context(const xxbyte_gamemaker_file *file)
{
    return file != NULL ? &file->context : NULL;
}

/* ---- listing ---- */

typedef struct gm_listing {
    uint32_t *blocks; /* sorted, unique, in UTMT words from the code start */
    uint32_t block_count;
    uint64_t base;    /* file offset of the code */
    uint32_t words;   /* code length in words */
    uint32_t current; /* UTMT address of the instruction being printed */
} gm_listing;

/*
 * UTMT numbers instructions by its own length of each instruction, which
 * counts an operand word for push.f, push.b and pushes of types 7..14
 * although it reads none (black-box probes, tools/gamemaker/README.md):
 * branch targets and block starts are in these units, while a target
 * equal to the code length in words prints as "[end]".
 */
static uint32_t utmt_words(const xxbyte_instruction *insn)
{
    if (xxbyte_gamemaker_shape(insn->id) == GM_SHAPE_PUSH && insn->size == 4 && insn->operands[0].value != XXBYTE_GAMEMAKER_TYPE_INT16) {
        return 2;
    }
    return insn->size / 4;
}

static int add_block(uint32_t *blocks, uint32_t *count, uint32_t capacity, uint32_t word)
{
    if (*count >= capacity) {
        return 0;
    }
    blocks[(*count)++] = word;
    return 1;
}

static void sort_unique(uint32_t *v, uint32_t *count)
{
    /* shell sort, then drop duplicates */
    uint32_t gap, i, j, n = *count, m = 0;
    for (gap = n / 2; gap > 0; gap /= 2) {
        for (i = gap; i < n; ++i) {
            uint32_t x = v[i];
            for (j = i; j >= gap && v[j - gap] > x; j -= gap) {
                v[j] = v[j - gap];
            }
            v[j] = x;
        }
    }
    for (i = 0; i < n; ++i) {
        if (m == 0 || v[m - 1] != v[i]) {
            v[m++] = v[i];
        }
    }
    *count = m;
}

static int64_t block_index(const gm_listing *l, uint32_t word)
{
    uint32_t lo = 0, hi = l->block_count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (l->blocks[mid] < word) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo < l->block_count && l->blocks[lo] == word ? (int64_t)lo : -1;
}

/* The branch target in UTMT words (wrapping as UTMT's unsigned address). */
static uint32_t target_word(uint32_t at, const xxbyte_instruction *insn)
{
    return at + (uint32_t)(int32_t)(int64_t)insn->operands[0].extra;
}

static int put_label(void *self, const xxbyte_instruction *insn, xx_buf_t *out)
{
    const gm_listing *l = (const gm_listing *)self;
    uint32_t word = target_word(l->current, insn);
    if (word == l->words) {
        return xx_buf_append_str(out, "[end]") ? 1 : 0;
    }
    return xx_buf_appendf(out, "[%lld]", (long long)block_index(l, word)) ? 1 : 0;
}

/* Child functions starting at UTMT address word (offset / 4): each one a
 * "> name (locals=N, argc=N)" line after a blank line (none at the very
 * start); they start no block. Returns how many were printed. */
static uint32_t put_children(xx_buf_t *out, const xxbyte_gamemaker_file *file, uint32_t parent, uint32_t word, int first)
{
    uint32_t k, count = 0;
    for (k = 0; k < file->code_count; ++k) {
        const xxbyte_gamemaker_code *c = &file->codes[k];
        if (c->parent == (int32_t)parent && c->offset / 4 == word) {
            if (!first || count != 0) {
                xx_buf_append_char(out, '\n');
            }
            xx_buf_append_str(out, "> ");
            xx_buf_append(out, c->name.data, c->name.size);
            xx_buf_appendf(out, " (locals=%u, argc=%u)\n", (unsigned)c->locals, (unsigned)(c->arguments & 0x7FFFu));
            ++count;
        }
    }
    return count;
}

xxbyte_status xxbyte_gamemaker_list_code(const xxbyte_gamemaker_file *file, uint32_t mode, uint32_t index, uint32_t listing_flags, xx_buf_t *out)
{
    const xxbyte_gamemaker_code *c;
    gm_listing l;
    uint32_t capacity, at, uat, i, first = 1;
    int columns = (listing_flags & (XXBYTE_LISTING_NO_ADDRESS | XXBYTE_LISTING_NO_BYTES)) != (XXBYTE_LISTING_NO_ADDRESS | XXBYTE_LISTING_NO_BYTES);
    xxbyte_fmt fmt;

    if (file == NULL || out == NULL || index >= file->code_count) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    if (!xxbyte_gamemaker_mode_ok(mode)) {
        return XXBYTE_STATUS_UNSUPPORTED_MODE;
    }
    c = &file->codes[index];
    if (mode >= XXBYTE_GAMEMAKER_MODE_BC15) {
        if (c->has_locals) {
            for (i = 0; i < c->local_count; ++i) {
                xx_buf_appendf(out, ".localvar %u ", (unsigned)c->local_names[i].index);
                xx_buf_append(out, c->local_names[i].name.data, c->local_names[i].name.size);
                xx_buf_append_char(out, '\n');
            }
            xx_buf_append_char(out, '\n');
        } else if ((c->arguments & 0x8000u) == 0) {
            /* (UTMT prints nothing for an entry whose arguments field has bit 15 set) */
            xx_buf_append_str(out, "; WARNING: Missing code locals, possibly due to unsupported bytecode version or a brand new code entry.\n\n");
        }
    }
    if (c->parent >= 0) {
        return xx_buf_append_str(out, ":[end]") ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    memset(&l, 0, sizeof(l));
    l.base = c->address;
    l.words = c->size / 4;
    capacity = 2 * (c->size / 4) + 2;
    l.blocks = (uint32_t *)alloc_array(capacity, sizeof(uint32_t));
    if (l.blocks == NULL) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    add_block(l.blocks, &l.block_count, capacity, 0);
    for (at = 0, uat = 0; at + 4 <= c->size;) {
        xxbyte_instruction insn;
        uint32_t id, next;
        if (xxbyte_decode_ex(XXBYTE_FAMILY_GAMEMAKER, mode, &file->context, file->data + c->address + at, c->size - at, c->address + at, &insn) !=
            XXBYTE_STATUS_OK) {
            at += 4;
            ++uat;
            continue;
        }
        id = insn.id;
        at += insn.size;
        next = uat + utmt_words(&insn);
        if (id == XXBYTE_GAMEMAKER_ID_B || id == XXBYTE_GAMEMAKER_ID_BT || id == XXBYTE_GAMEMAKER_ID_BF || id == XXBYTE_GAMEMAKER_ID_PUSHENV ||
            id == XXBYTE_GAMEMAKER_ID_POPENV) {
            /* the <drop> target (offset -0x100000) of b, bt, bf, pushenv is a block too */
            if (insn.operands[0].type == XXBYTE_OPERAND_BRANCH) {
                add_block(l.blocks, &l.block_count, capacity, target_word(uat, &insn));
            } else if (id != XXBYTE_GAMEMAKER_ID_POPENV) {
                add_block(l.blocks, &l.block_count, capacity, uat + (uint32_t)(int32_t)GM_DROP_OFFSET);
            }
            if (id != XXBYTE_GAMEMAKER_ID_POPENV) {
                add_block(l.blocks, &l.block_count, capacity, next);
            }
        } else if (id == XXBYTE_GAMEMAKER_ID_RET || id == XXBYTE_GAMEMAKER_ID_EXIT) {
            add_block(l.blocks, &l.block_count, capacity, next);
        }
        uat = next;
    }
    sort_unique(l.blocks, &l.block_count);

    fmt.out = out;
    fmt.flags = (listing_flags & XXBYTE_LISTING_UPPERCASE) != 0 ? XXBYTE_FORMAT_UPPERCASE : 0;
    fmt.resolver = NULL;
    fmt.context = NULL;
    for (at = 0, uat = 0; at + 4 <= c->size;) {
        xxbyte_instruction insn;
        const uint8_t *p = file->data + c->address + at;
        int64_t block = block_index(&l, uat);
        xxbyte_status status;
        uint32_t k, size, children;
        children = put_children(out, file, index, uat, first);
        if (children != 0) {
            first = 0;
        }
        if (block >= 0) {
            if (!first && children == 0) {
                xx_buf_append_char(out, '\n');
            }
            xx_buf_appendf(out, ":[%lld]\n", (long long)block);
            first = 0;
        }
        status = xxbyte_decode_ex(XXBYTE_FAMILY_GAMEMAKER, mode, &file->context, p, c->size - at, c->address + at, &insn);
        size = status == XXBYTE_STATUS_OK ? insn.size : 4;
        if (columns) {
            xx_buf_appendf(out, "%08X ", (unsigned)at);
            for (k = 0; k < 3; ++k) {
                if (k * 4 < size) {
                    xx_buf_appendf(out, " %02X%02X%02X%02X", p[k * 4 + 3], p[k * 4 + 2], p[k * 4 + 1], p[k * 4]);
                } else {
                    xx_buf_append_str(out, "         ");
                }
            }
            xx_buf_append_str(out, "  ");
        }
        if (status != XXBYTE_STATUS_OK) {
            xx_buf_appendf(out, "; invalid 0x%02X%02X%02X%02X\n", p[3], p[2], p[1], p[0]);
        } else {
            const char *m = insn.mnemonic;
            if ((fmt.flags & XXBYTE_FORMAT_UPPERCASE) != 0) {
                for (; *m; ++m) {
                    xx_buf_append_char(out, (char)(*m >= 'a' && *m <= 'z' ? *m - 32 : *m));
                }
            } else {
                xx_buf_append_str(out, m);
            }
            l.current = uat;
            xxbyte_gamemaker_format_body(&insn, &fmt, put_label, &l);
            xx_buf_append_char(out, '\n');
        }
        at += size;
        uat += status == XXBYTE_STATUS_OK ? utmt_words(&insn) : 1u;
    }
    if (!first) {
        xx_buf_append_char(out, '\n');
    }
    xx_buf_append_str(out, ":[end]");
    xx_mem_free(l.blocks);
    return xx_buf_ok(out) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
}

xxbyte_status xxbyte_gamemaker_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    xxbyte_gamemaker_file *file = NULL;
    xxbyte_status status = xxbyte_gamemaker_parse_file(data, size, &file);
    uint32_t i;

    if (status != XXBYTE_STATUS_OK) {
        return status;
    }
    if (mode == XXBYTE_MODE_AUTO) {
        mode = file->mode;
    }
    for (i = 0; i < file->code_count && status == XXBYTE_STATUS_OK; ++i) {
        const xxbyte_gamemaker_code *c = &file->codes[i];
        xx_buf_append_str(out, "=== ");
        xx_buf_append(out, c->name.data, c->name.size);
        xx_buf_append_char(out, '\n');
        status = xxbyte_gamemaker_list_code(file, mode, i, listing_flags, out);
        xx_buf_append_char(out, '\n');
    }
    xxbyte_gamemaker_free_file(file);
    if (status == XXBYTE_STATUS_OK && !xx_buf_ok(out)) {
        status = XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    return status;
}

#else
typedef int xxbyte_gamemaker_file_disabled;
#endif
