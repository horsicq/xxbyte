/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * CFF / CFF2 tables: INDEX and DICT reading, the charstring runs that give
 * every hint mask its length (the semantics of fontTools' decompiler,
 * SimpleT2Decompiler), xxbyte_cff_list_charstring and the file listing of
 * OpenType fonts, collections, WOFF 1.0 files and bare CFF / CFF2 tables.
 */

#include "xxbyte_cff_internal.h"

#include <xxfclib/memory/xx_memory.h>

#include <string.h>

#if XXBYTE_USE_CFF

#define CFF_MAX_DEPTH 64u
#define CFF_RUN_BUDGET (1u << 20)   /* tokens one run may execute */
#define CFF_FONT_BUDGET (1u << 26)  /* tokens all the runs of one font may execute */
#define CFF_STACK_LIMIT (1u << 20)  /* operand stack entries */
#define CFF_TAG(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))
#define CFF_MAX_SFNT_TABLES 1024u
#define CFF_WOFF_TABLE_LIMIT (256u * 1024u * 1024u)

static uint32_t be16(const uint8_t *p)
{
    return ((uint32_t)p[0] << 8) | p[1];
}

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static uint32_t be_n(const uint8_t *p, uint32_t n)
{
    uint32_t v = 0, i;
    for (i = 0; i < n; ++i) {
        v = (v << 8) | p[i];
    }
    return v;
}

/* ---- INDEX ---- */

typedef struct cff_index {
    uint32_t count;
    const uint8_t *t;   /* the table */
    size_t offsets;     /* offset array */
    uint32_t off_size;
    size_t data;        /* the byte before the data: offsets are 1-based */
    size_t end;         /* first byte after the INDEX */
} cff_index;

static int index_read(const uint8_t *t, size_t size, size_t at, int cff2, cff_index *ix)
{
    size_t head = cff2 ? 4u : 2u;
    uint64_t need;

    memset(ix, 0, sizeof(*ix));
    ix->t = t;
    if (at > size || size - at < head) {
        return 0;
    }
    ix->count = cff2 ? be32(t + at) : be16(t + at);
    if (ix->count == 0) {
        ix->end = at + head;
        return 1;
    }
    if (size - at < head + 1) {
        return 0;
    }
    ix->off_size = t[at + head];
    if (ix->off_size < 1 || ix->off_size > 4) {
        return 0;
    }
    ix->offsets = at + head + 1;
    need = ((uint64_t)ix->count + 1u) * ix->off_size;
    if (need > size - ix->offsets) {
        return 0;
    }
    ix->data = ix->offsets + (size_t)need - 1u;
    {
        uint32_t last = be_n(t + ix->offsets + (size_t)ix->count * ix->off_size, ix->off_size);
        if (last < 1 || last > size - ix->data) {
            return 0;
        }
        ix->end = ix->data + last;
    }
    return 1;
}

static int index_item(const cff_index *ix, uint32_t i, const uint8_t **p, size_t *n)
{
    uint32_t a, b;

    if (i >= ix->count) {
        return 0;
    }
    a = be_n(ix->t + ix->offsets + (size_t)i * ix->off_size, ix->off_size);
    b = be_n(ix->t + ix->offsets + ((size_t)i + 1u) * ix->off_size, ix->off_size);
    if (a < 1 || b < a || ix->data + b > ix->end) {
        return 0;
    }
    *p = ix->t + ix->data + a;
    *n = b - a;
    return 1;
}

/* ---- DICT ---- */

typedef struct cff_dict {
    int has_charstrings, has_private, is_cid, has_fdarray, has_fdselect, has_varstore, has_subrs;
    int64_t charstrings, charset, private_size, private_offset, fdarray, fdselect, charstring_type, varstore, subrs, vsindex;
} cff_dict;

static void dict_read(const uint8_t *p, size_t n, int cff2, cff_dict *d)
{
    int64_t stack[48];
    uint32_t sp = 0;
    size_t at = 0;

    memset(d, 0, sizeof(*d));
    d->charstring_type = 2;
    while (at < n) {
        uint32_t b0 = p[at], op;
        int64_t v;
        if (b0 >= 32 && b0 <= 246) {
            v = (int64_t)b0 - 139;
            at += 1;
        } else if (b0 >= 247 && b0 <= 254) {
            if (at + 2 > n) {
                return;
            }
            v = b0 <= 250 ? ((int64_t)b0 - 247) * 256 + p[at + 1] + 108 : -((int64_t)b0 - 251) * 256 - p[at + 1] - 108;
            at += 2;
        } else if (b0 == 28) {
            if (at + 3 > n) {
                return;
            }
            v = (int16_t)(uint16_t)be16(p + at + 1);
            at += 3;
        } else if (b0 == 29) {
            if (at + 5 > n) {
                return;
            }
            v = (int32_t)be32(p + at + 1);
            at += 5;
        } else if (b0 == 30) {
            /* a real: nibbles up to 0xF; only integers are needed here */
            ++at;
            while (at < n && (p[at] & 0x0F) != 0x0F && (p[at] >> 4) != 0x0F) {
                ++at;
            }
            if (at >= n) {
                return;
            }
            ++at;
            v = 0;
        } else if (b0 <= 27) {
            if (b0 == 12) {
                if (at + 2 > n) {
                    return;
                }
                op = 0x0C00u | p[at + 1];
                at += 2;
            } else {
                op = b0;
                at += 1;
            }
            if (cff2 && op == 23) {
                /* blend: the count goes, the default values stay */
                if (sp != 0) {
                    --sp;
                }
                continue;
            }
            if (sp != 0) {
                int64_t last = stack[sp - 1];
                switch (op) {
                    case 17: d->has_charstrings = 1; d->charstrings = last; break;
                    case 15: d->charset = last; break;
                    case 18:
                        if (sp >= 2) {
                            d->has_private = 1;
                            d->private_size = stack[sp - 2];
                            d->private_offset = last;
                        }
                        break;
                    case 0x0C24: d->has_fdarray = 1; d->fdarray = last; break;
                    case 0x0C25: d->has_fdselect = 1; d->fdselect = last; break;
                    case 0x0C06: d->charstring_type = last; break;
                    case 24: if (cff2) { d->has_varstore = 1; d->varstore = last; } break;
                    case 19: d->has_subrs = 1; d->subrs = last; break;
                    case 22: if (cff2) d->vsindex = last; break;
                    default: break;
                }
            }
            if (op == 0x0C1E) {
                d->is_cid = 1;
            }
            sp = 0;
            continue;
        } else {
            return; /* 31, 255: reserved */
        }
        if (sp == sizeof(stack) / sizeof(stack[0])) {
            memmove(stack, stack + 1, (sp - 1) * sizeof(stack[0]));
            --sp;
        }
        stack[sp++] = v;
    }
}

/* ---- the font ---- */

typedef struct cff_rec {
    uint8_t done;    /* run once: masks and end are final */
    uint32_t end;    /* end of the program (an undefined operator ends it early) */
    size_t first;    /* masks in the pool */
    uint32_t count;
} cff_rec;

typedef struct cff_fd {
    int has_private;
    cff_index subrs;
    int has_subrs;
    int64_t vsindex;
    cff_rec *recs;   /* one per local subr */
} cff_fd;

typedef struct cff_mask {
    uint32_t off, len, depth;
} cff_mask;

typedef struct cff_font {
    const uint8_t *t;
    size_t size;
    int cff2;
    cff_index charstrings;
    cff_index gsubrs;
    cff_rec *grecs;
    cff_index strings;
    int has_strings;
    cff_dict top;
    uint32_t nfd;
    cff_fd *fds;
    uint32_t nvardata;
    uint32_t *regions;   /* region count of each VarData, 0xFFFFFFFF when unreadable */
    int has_vstore;
    cff_mask *pool;
    size_t npool, cappool;
    uint32_t tokens;     /* executed by all runs, against CFF_FONT_BUDGET */
} cff_font;

/* ---- the run ---- */

typedef struct cff_val {
    int32_t v;
    uint8_t fixed;
} cff_val;

typedef struct cff_run {
    cff_font *font;          /* NULL: xxbyte_cff_list_charstring, calls are not followed */
    const cff_fd *fd;        /* the glyph's font dict, or NULL */
    uint32_t list_regions;   /* xxbyte_cff_list_charstring */
    cff_val *stack;
    size_t sp, cap;
    uint32_t hint_count, mask_bytes, num_regions;
    cff_mask *pend;
    size_t npend, cappend;
    uint32_t budget;
    const char *why;
    uint32_t stop;
    int oom;
} cff_run;

static int grow(void **p, size_t *cap, size_t need, size_t elem)
{
    size_t ncap;
    void *q;
    if (need <= *cap) {
        return 1;
    }
    ncap = *cap ? *cap * 2 : 64;
    while (ncap < need) {
        ncap *= 2;
    }
    q = xx_mem_alloc(ncap * elem);
    if (q == NULL) {
        return 0;
    }
    if (*cap != 0) {
        memcpy(q, *p, *cap * elem);
    }
    xx_mem_free(*p);
    *p = q;
    *cap = ncap;
    return 1;
}

static int fail(cff_run *r, const char *why)
{
    if (r->why == NULL) {
        r->why = why;
    }
    return 0;
}

static int push(cff_run *r, int32_t v, int fixed)
{
    if (r->sp >= CFF_STACK_LIMIT) {
        return fail(r, "operand stack overflow");
    }
    if (!grow((void **)&r->stack, &r->cap, r->sp + 1, sizeof(cff_val))) {
        r->oom = 1;
        return fail(r, "out of memory");
    }
    r->stack[r->sp].v = v;
    r->stack[r->sp].fixed = (uint8_t)fixed;
    ++r->sp;
    return 1;
}

static uint32_t subr_bias(uint32_t count)
{
    return count < 1240u ? 107u : count < 33900u ? 1131u : 32768u;
}

/* Python-style list index: negative counts from the end. */
static int py_index(int64_t i, uint32_t count, uint32_t *out)
{
    if (i < 0) {
        i += count;
    }
    if (i < 0 || i >= (int64_t)count) {
        return 0;
    }
    *out = (uint32_t)i;
    return 1;
}

/* Region count of VarData vi (Python indexing), or 0 with why set. */
static int regions_of(cff_run *r, int64_t vi, uint32_t *count)
{
    uint32_t k;
    if (r->font == NULL) {
        *count = r->list_regions;
        return 1;
    }
    if (!r->font->has_vstore) {
        return fail(r, "blend or vsindex without a variation store");
    }
    if (!py_index(vi, r->font->nvardata, &k) || r->font->regions[k] == 0xFFFFFFFFu) {
        return fail(r, "vsindex out of range");
    }
    *count = r->font->regions[k];
    return 1;
}

static int execute(cff_run *r, const uint8_t *data, size_t size, cff_rec *rec, uint32_t depth);

static int call(cff_run *r, uint32_t op, uint32_t depth)
{
    cff_val v;
    const cff_index *ix;
    cff_rec *recs;
    uint32_t k;
    const uint8_t *p;
    size_t n;

    if (r->sp == 0) {
        return fail(r, "call with an empty stack");
    }
    v = r->stack[--r->sp];
    if (v.fixed) {
        return fail(r, "call with a fixed-point number");
    }
    if (r->font == NULL) {
        return 1;
    }
    if (op == 29) {
        ix = &r->font->gsubrs;
        recs = r->font->grecs;
    } else if (r->fd != NULL && r->fd->has_subrs) {
        ix = &r->fd->subrs;
        recs = r->fd->recs;
    } else {
        return fail(r, "callsubr without local subrs");
    }
    if (!py_index((int64_t)v.v + subr_bias(ix->count), ix->count, &k)) {
        return fail(r, "subr number out of range");
    }
    if (depth + 1 >= CFF_MAX_DEPTH) {
        return fail(r, "subr calls nested too deep");
    }
    if (!index_item(ix, k, &p, &n)) {
        return fail(r, "damaged subr INDEX");
    }
    return execute(r, p, n, recs != NULL ? &recs[k] : NULL, depth + 1);
}

static void count_hints(cff_run *r)
{
    r->hint_count += (uint32_t)(r->sp / 2);
    r->sp = 0;
}

static int step_op(cff_run *r, uint32_t op, uint32_t depth)
{
    switch (op) {
        case 1: case 3: case 18: case 23:
            count_hints(r);
            return 1;
        case 10: case 29:
            return call(r, op, depth);
        case 11: case 14: case 0x0C00:
            return 1;
        case 15: {
            cff_val v;
            uint32_t n = 0;
            if (r->sp == 0) {
                return fail(r, "vsindex with an empty stack");
            }
            v = r->stack[--r->sp];
            if (v.fixed && r->font != NULL) {
                return fail(r, "vsindex with a fixed-point number");
            }
            if (!regions_of(r, v.v, &n)) {
                return 0;
            }
            r->num_regions = n;
            return 1;
        }
        case 16: {
            cff_val v;
            int64_t start;
            if (r->num_regions == 0) {
                uint32_t n = 0;
                if (r->font != NULL && (r->fd == NULL || !r->fd->has_private)) {
                    return fail(r, "blend without a Private DICT");
                }
                if (!regions_of(r, r->fd != NULL ? r->fd->vsindex : 0, &n)) {
                    return 0;
                }
                r->num_regions = n;
            }
            if (r->sp == 0) {
                return fail(r, "blend with an empty stack");
            }
            v = r->stack[--r->sp];
            if (v.fixed) {
                return fail(r, "blend with a fixed-point count");
            }
            /* del stack[-(n * regions):], Python slice rules */
            start = -((int64_t)v.v * (int64_t)r->num_regions);
            if (start < 0) {
                start += (int64_t)r->sp;
                if (start < 0) {
                    start = 0;
                }
            }
            if (start < (int64_t)r->sp) {
                r->sp = (size_t)start;
            }
            return 1;
        }
        default:
            if (op >= 0x0C03u && op <= 0x0C1Eu) {
                return fail(r, "arithmetic or storage operator");
            }
            r->sp = 0;
            return 1;
    }
}

static int execute(cff_run *r, const uint8_t *data, size_t size, cff_rec *rec, uint32_t depth)
{
    int done = rec != NULL && rec->done;
    size_t end = done ? rec->end : size, pos = 0, pstart = r->npend;
    /* an index, not a pointer: a nested first run may move the pool */
    size_t first = done ? rec->first : 0;
    uint32_t nmasks = done ? rec->count : 0, k = 0;

    while (pos < end) {
        uint32_t b0 = data[pos], op, len, index;
        if (++r->budget > CFF_RUN_BUDGET || (r->font != NULL && ++r->font->tokens > CFF_FONT_BUDGET)) {
            r->stop = depth == 0 ? (uint32_t)pos : r->stop;
            return fail(r, "run too long");
        }
        if (b0 >= 32) {
            int32_t v;
            int fixed = 0;
            if (b0 <= 246) {
                v = (int32_t)b0 - 139;
                len = 1;
            } else if (b0 <= 254) {
                if (pos + 2 > size) {
                    r->stop = depth == 0 ? (uint32_t)pos : r->stop;
                    return fail(r, "truncated number");
                }
                v = b0 <= 250 ? ((int32_t)b0 - 247) * 256 + data[pos + 1] + 108 : -((int32_t)b0 - 251) * 256 - data[pos + 1] - 108;
                len = 2;
            } else {
                if (pos + 5 > size) {
                    r->stop = depth == 0 ? (uint32_t)pos : r->stop;
                    return fail(r, "truncated number");
                }
                v = (int32_t)be32(data + pos + 1);
                fixed = 1;
                len = 5;
            }
            if (!push(r, v, fixed)) {
                r->stop = depth == 0 ? (uint32_t)pos : r->stop;
                return 0;
            }
            pos += len;
            continue;
        }
        if (b0 == 28) {
            if (pos + 3 > size) {
                r->stop = depth == 0 ? (uint32_t)pos : r->stop;
                return fail(r, "truncated number");
            }
            if (!push(r, (int16_t)(uint16_t)be16(data + pos + 1), 0)) {
                r->stop = depth == 0 ? (uint32_t)pos : r->stop;
                return 0;
            }
            pos += 3;
            continue;
        }
        if (b0 == 12) {
            if (pos + 2 > size) {
                r->stop = depth == 0 ? (uint32_t)pos : r->stop;
                return fail(r, "truncated operator");
            }
            op = 0x0C00u | data[pos + 1];
            index = xxbyte_cff_escape[data[pos + 1]];
            len = 2;
        } else {
            op = b0;
            index = xxbyte_cff_one_byte[b0];
            len = 1;
        }
        if (index == 0) {
            /* fontTools ends the program at an operator it does not know */
            end = pos;
            break;
        }
        if (op == 19 || op == 20) {
            uint32_t n;
            if (r->mask_bytes == 0) {
                count_hints(r);
                r->mask_bytes = (r->hint_count + 7u) / 8u;
            }
            if (done) {
                while (k < nmasks && r->font->pool[first + k].off < pos) {
                    ++k;
                }
                n = (k < nmasks && r->font->pool[first + k].off == pos) ? r->font->pool[first + k].len : 0;
                if (n != r->mask_bytes) {
                    /* fontTools: a subr's mask must have the length this glyph needs */
                    r->stop = depth == 0 ? (uint32_t)pos : r->stop;
                    return fail(r, "hint mask length differs from the subr's first run");
                }
            } else {
                n = r->mask_bytes;
                if (pos + 1 + n > size) {
                    r->stop = depth == 0 ? (uint32_t)pos : r->stop;
                    return fail(r, "hint mask runs past the end");
                }
                if (!grow((void **)&r->pend, &r->cappend, r->npend + 1, sizeof(cff_mask))) {
                    r->oom = 1;
                    r->stop = depth == 0 ? (uint32_t)pos : r->stop;
                    return fail(r, "out of memory");
                }
                r->pend[r->npend].off = (uint32_t)pos;
                r->pend[r->npend].len = n;
                r->pend[r->npend].depth = depth;
                ++r->npend;
            }
            pos += 1 + n;
            continue;
        }
        if (!step_op(r, op, depth)) {
            r->stop = depth == 0 ? (uint32_t)pos : r->stop;
            return 0;
        }
        pos += len;
    }
    if (rec != NULL && !done) {
        size_t i, n = 0;
        cff_font *f = r->font;
        for (i = pstart; i < r->npend; ++i) {
            n += r->pend[i].depth == depth;
        }
        if (!grow((void **)&f->pool, &f->cappool, f->npool + n, sizeof(cff_mask))) {
            r->oom = 1;
            return fail(r, "out of memory");
        }
        rec->first = f->npool;
        rec->count = (uint32_t)n;
        for (i = pstart; i < r->npend; ++i) {
            if (r->pend[i].depth == depth) {
                f->pool[f->npool++] = r->pend[i];
            }
        }
        rec->end = (uint32_t)end;
        rec->done = 1;
        r->npend = pstart;
    }
    return 1;
}

static void run_reset(cff_run *r)
{
    r->sp = 0;
    r->hint_count = 0;
    r->mask_bytes = 0;
    r->num_regions = 0;
    r->npend = 0;
    r->budget = 0;
    r->why = NULL;
    r->stop = 0;
}

static void run_free(cff_run *r)
{
    xx_mem_free(r->stack);
    xx_mem_free(r->pend);
    r->stack = NULL;
    r->pend = NULL;
    r->cap = r->cappend = 0;
}

/* Lists code with the masks given (sorted by offset). */
static xxbyte_status list_with_masks(uint32_t mode, const uint8_t *code, size_t size, const cff_mask *masks, size_t nmasks, int depth_filter, uint32_t flags,
                                     xx_buf_t *out)
{
    size_t pos = 0, k = 0;
    xxbyte_status status;

    while (pos < size) {
        xxbyte_cff_context ctx;
        xxbyte_instruction insn;
        ctx.mask_bytes = 0;
        if (code[pos] == 19 || code[pos] == 20) {
            while (k < nmasks && (masks[k].off < pos || (depth_filter && masks[k].depth != 0))) {
                ++k;
            }
            if (k < nmasks && masks[k].off == pos) {
                ctx.mask_bytes = masks[k].len;
            }
        }
        memset(&insn, 0, sizeof(insn));
        insn.family = XXBYTE_FAMILY_CFF;
        if (xxbyte_cff_decode_insn(mode, &ctx, code + pos, size - pos, pos, &insn) == XXBYTE_STATUS_OK && insn.size != 0) {
            status = xxbyte_disasm_buf_ex(XXBYTE_FAMILY_CFF, mode, &ctx, code + pos, insn.size, pos, flags, NULL, NULL, out);
            pos += insn.size;
        } else if (code[pos] == 12 && pos + 1 < size) {
            /* an escape the mode does not have: one "db" line for both bytes */
            if ((flags & XXBYTE_LISTING_NO_ADDRESS) == 0) {
                xx_buf_appendf(out, "%08llX  ", (unsigned long long)pos);
            }
            if ((flags & XXBYTE_LISTING_NO_BYTES) == 0) {
                xx_buf_appendf(out, "%02X %02X%*s", code[pos], code[pos + 1], 25 - 5, "");
            }
            xx_buf_appendf(out, "db 0x0C, 0x%02X\n", code[pos + 1]);
            status = XXBYTE_STATUS_OK;
            pos += 2;
        } else {
            status = xxbyte_disasm_buf_ex(XXBYTE_FAMILY_CFF, mode, &ctx, code + pos, 1, pos, flags, NULL, NULL, out);
            pos += 1;
        }
        if (status != XXBYTE_STATUS_OK) {
            return status;
        }
    }
    return xx_buf_ok(out) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
}

xxbyte_status xxbyte_cff_list_charstring(uint32_t mode, const uint8_t *code, size_t code_size, uint32_t num_regions, uint32_t listing_flags, xx_buf_t *out)
{
    cff_run r;
    xxbyte_status status;

    if (out == NULL || (code == NULL && code_size != 0) || (listing_flags & ~(uint32_t)XXBYTE_LISTING_KNOWN_FLAGS) != 0) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    if (mode != XXBYTE_CFF_MODE_CFF && mode != XXBYTE_CFF_MODE_CFF2) {
        return XXBYTE_STATUS_UNSUPPORTED_MODE;
    }
    memset(&r, 0, sizeof(r));
    r.list_regions = num_regions;
    if (code_size != 0) {
        (void)execute(&r, code, code_size, NULL, 0);
    }
    if (r.oom) {
        run_free(&r);
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    status = list_with_masks(mode, code, code_size, r.pend, r.npend, 1, listing_flags, out);
    run_free(&r);
    return status;
}

/* ---- names ---- */

static void put_quoted(xx_buf_t *out, const uint8_t *s, size_t n)
{
    size_t i;
    xx_buf_append_str(out, " \"");
    for (i = 0; i < n; ++i) {
        if (s[i] < 0x20 || s[i] >= 0x7F || s[i] == '"' || s[i] == '\\') {
            xx_buf_appendf(out, "\\x%02x", (unsigned)s[i]);
        } else {
            xx_buf_append_char(out, (char)s[i]);
        }
    }
    xx_buf_append_char(out, '"');
}

static void put_sid(const cff_font *f, uint32_t sid, xx_buf_t *out)
{
    const uint8_t *p;
    size_t n;
    if (sid < 391) {
        put_quoted(out, (const uint8_t *)xxbyte_cff_standard_strings[sid], strlen(xxbyte_cff_standard_strings[sid]));
    } else if (f->has_strings && index_item(&f->strings, sid - 391, &p, &n)) {
        put_quoted(out, p, n);
    }
}

/* SIDs (or CIDs) of the glyphs from the charset, 0xFFFFFFFF where there is
 * none; NULL for CFF2 or on allocation failure. */
static uint32_t *charset_read(const cff_font *f, uint32_t nglyphs)
{
    uint32_t *ids, gid;
    int64_t at = f->top.charset;

    if (f->cff2 || nglyphs == 0) {
        return NULL;
    }
    ids = (uint32_t *)xx_mem_alloc((size_t)nglyphs * sizeof(*ids));
    if (ids == NULL) {
        return NULL;
    }
    for (gid = 0; gid < nglyphs; ++gid) {
        ids[gid] = 0xFFFFFFFFu;
    }
    ids[0] = 0;
    if (at >= 0 && at <= 2 && !f->top.is_cid) {
        uint32_t count = 0;
        const uint16_t *pre = xxbyte_cff_predefined_charset((uint32_t)at, &count);
        for (gid = 0; gid < nglyphs && gid < count; ++gid) {
            ids[gid] = pre[gid];
        }
        return ids;
    }
    if (at <= 2 || (uint64_t)at >= f->size) {
        return ids;
    }
    {
        const uint8_t *t = f->t;
        size_t p = (size_t)at + 1;
        uint32_t format = t[at];
        gid = 1;
        if (format == 0) {
            for (; gid < nglyphs && p + 2 <= f->size; ++gid, p += 2) {
                ids[gid] = be16(t + p);
            }
        } else if (format == 1 || format == 2) {
            size_t rec = format == 1 ? 3u : 4u;
            while (gid < nglyphs && p + rec <= f->size) {
                uint32_t first = be16(t + p), left = format == 1 ? t[p + 2] : be16(t + p + 2), i;
                for (i = 0; i <= left && gid < nglyphs; ++i) {
                    ids[gid++] = first + i;
                }
                p += rec;
            }
        }
    }
    return ids;
}

/* ---- FDSelect ---- */

static int64_t fd_of(const cff_font *f, uint32_t gid)
{
    const uint8_t *t = f->t;
    size_t at, n;

    if (!f->top.has_fdselect) {
        return f->nfd != 0 ? 0 : -1;
    }
    if (f->top.fdselect < 0 || (uint64_t)f->top.fdselect >= f->size) {
        return -1;
    }
    at = (size_t)f->top.fdselect;
    n = f->size;
    if (t[at] == 0) {
        if (at + 1 + gid >= n) {
            return -1;
        }
        return t[at + 1 + gid] < f->nfd ? t[at + 1 + gid] : -1;
    }
    if (t[at] == 3 && at + 3 <= n) {
        uint32_t ranges = be16(t + at + 1), i;
        int64_t fd = -1;
        if ((n - at - 3) / 3 < ranges || n - at - 3 - 3 * (size_t)ranges < 2) {
            return -1;
        }
        for (i = 0; i < ranges; ++i) {
            const uint8_t *r = t + at + 3 + 3 * (size_t)i;
            if (be16(r) <= gid) {
                fd = r[2];
            } else {
                break;
            }
        }
        if (gid >= be16(t + at + 3 + 3 * (size_t)ranges)) {
            return -1;
        }
        return fd >= 0 && fd < (int64_t)f->nfd ? fd : -1;
    }
    if (t[at] == 4 && f->cff2 && at + 5 <= n) {
        uint32_t ranges = be32(t + at + 1), i;
        int64_t fd = -1;
        if ((n - at - 5) / 6 < ranges || n - at - 5 - 6 * (size_t)ranges < 4) {
            return -1;
        }
        for (i = 0; i < ranges; ++i) {
            const uint8_t *r = t + at + 5 + 6 * (size_t)i;
            if (be32(r) <= gid) {
                fd = be16(r + 4);
            } else {
                break;
            }
        }
        if (gid >= be32(t + at + 5 + 6 * (size_t)ranges)) {
            return -1;
        }
        return fd >= 0 && fd < (int64_t)f->nfd ? fd : -1;
    }
    return -1;
}

/* ---- font setup ---- */

static void fd_read(cff_font *f, int64_t size, int64_t offset, cff_fd *fd)
{
    cff_dict d;
    memset(fd, 0, sizeof(*fd));
    if (size < 0 || offset < 0 || (uint64_t)offset > f->size || (uint64_t)size > f->size - (size_t)offset) {
        return;
    }
    fd->has_private = 1;
    dict_read(f->t + offset, (size_t)size, f->cff2, &d);
    fd->vsindex = d.vsindex;
    if (d.has_subrs && d.subrs >= 0 && (uint64_t)offset + (uint64_t)d.subrs <= f->size &&
        index_read(f->t, f->size, (size_t)(offset + d.subrs), f->cff2, &fd->subrs)) {
        fd->has_subrs = 1;
    }
}

static void varstore_read(cff_font *f)
{
    size_t vs, n;
    uint32_t i, count;

    if (!f->top.has_varstore || f->top.varstore < 0 || (uint64_t)f->top.varstore + 2 > f->size) {
        return;
    }
    vs = (size_t)f->top.varstore + 2; /* after the uint16 length */
    n = f->size;
    if (vs + 8 > n || be16(f->t + vs) != 1) {
        return;
    }
    count = be16(f->t + vs + 6);
    if ((n - vs - 8) / 4 < count) {
        return;
    }
    f->regions = (uint32_t *)xx_mem_alloc((count ? count : 1) * sizeof(uint32_t));
    if (f->regions == NULL) {
        return;
    }
    for (i = 0; i < count; ++i) {
        uint32_t off = be32(f->t + vs + 8 + 4 * (size_t)i);
        f->regions[i] = (off <= n - vs && n - vs - off >= 6) ? be16(f->t + vs + off + 4) : 0xFFFFFFFFu;
    }
    f->nvardata = count;
    f->has_vstore = 1;
}

static void font_free(cff_font *f)
{
    uint32_t i;
    for (i = 0; i < f->nfd; ++i) {
        xx_mem_free(f->fds[i].recs);
    }
    xx_mem_free(f->fds);
    xx_mem_free(f->grecs);
    xx_mem_free(f->regions);
    xx_mem_free(f->pool);
    f->fds = NULL;
    f->grecs = NULL;
    f->regions = NULL;
    f->pool = NULL;
    f->nfd = 0;
}

static cff_rec *recs_alloc(uint32_t count)
{
    cff_rec *r = (cff_rec *)xx_mem_alloc((count ? count : 1) * sizeof(cff_rec));
    if (r != NULL) {
        memset(r, 0, (count ? count : 1) * sizeof(cff_rec));
    }
    return r;
}

/* Lists one charstring after running it (rec: its record, or NULL for a
 * glyph). */
static xxbyte_status list_one(cff_run *r, uint32_t mode, const uint8_t *p, size_t n, cff_rec *rec, uint32_t flags, xx_buf_t *out)
{
    cff_rec glyph;
    int ok = 1;

    memset(&glyph, 0, sizeof(glyph));
    if (rec == NULL) {
        rec = &glyph;
    }
    run_reset(r);
    if (!rec->done) {
        ok = execute(r, p, n, rec, 0);
    }
    if (r->oom) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    if (!ok) {
        xx_buf_appendf(out, "; run stopped at %u: %s\n", (unsigned)r->stop, r->why != NULL ? r->why : "error");
        return list_with_masks(mode, p, n, r->pend, r->npend, 1, flags, out);
    }
    return list_with_masks(mode, p, n, r->font->pool + rec->first, rec->count, 0, flags, out);
}

static xxbyte_status list_font(uint32_t mode, cff_font *f, uint32_t index, const uint8_t *name, size_t name_len, uint32_t flags, xx_buf_t *out)
{
    cff_run r;
    uint32_t gid, i, nglyphs;
    uint32_t *ids = NULL;
    xxbyte_status status = XXBYTE_STATUS_OK;

    xx_buf_appendf(out, "; font %u", (unsigned)index);
    if (name != NULL) {
        put_quoted(out, name, name_len);
    }
    if (f->top.charstring_type != 2) {
        xx_buf_appendf(out, ": CharstringType %lld is not read\n", (long long)f->top.charstring_type);
        return XXBYTE_STATUS_OK;
    }
    if (!f->top.has_charstrings || f->top.charstrings <= 0 || (uint64_t)f->top.charstrings >= f->size ||
        !index_read(f->t, f->size, (size_t)f->top.charstrings, f->cff2, &f->charstrings)) {
        xx_buf_append_str(out, ": no readable CharStrings INDEX\n");
        return XXBYTE_STATUS_OK;
    }
    nglyphs = f->charstrings.count;
    /* font dicts */
    if (f->cff2 || f->top.is_cid) {
        cff_index fda;
        if (f->top.has_fdarray && f->top.fdarray > 0 && (uint64_t)f->top.fdarray < f->size &&
            index_read(f->t, f->size, (size_t)f->top.fdarray, f->cff2, &fda)) {
            f->fds = (cff_fd *)xx_mem_alloc((fda.count ? fda.count : 1) * sizeof(cff_fd));
            if (f->fds == NULL) {
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
            for (i = 0; i < fda.count; ++i) {
                const uint8_t *p;
                size_t n;
                cff_dict d;
                memset(&f->fds[i], 0, sizeof(cff_fd));
                if (index_item(&fda, i, &p, &n)) {
                    dict_read(p, n, f->cff2, &d);
                    if (d.has_private) {
                        fd_read(f, d.private_size, d.private_offset, &f->fds[i]);
                    }
                }
            }
            f->nfd = fda.count;
        }
    } else {
        f->fds = (cff_fd *)xx_mem_alloc(sizeof(cff_fd));
        if (f->fds == NULL) {
            return XXBYTE_STATUS_OUT_OF_MEMORY;
        }
        memset(f->fds, 0, sizeof(cff_fd));
        if (f->top.has_private) {
            fd_read(f, f->top.private_size, f->top.private_offset, &f->fds[0]);
        }
        f->nfd = 1;
    }
    for (i = 0; i < f->nfd; ++i) {
        if (f->fds[i].has_subrs && (f->fds[i].recs = recs_alloc(f->fds[i].subrs.count)) == NULL) {
            return XXBYTE_STATUS_OUT_OF_MEMORY;
        }
    }
    if ((f->grecs = recs_alloc(f->gsubrs.count)) == NULL) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    if (f->cff2) {
        varstore_read(f);
    }
    xx_buf_appendf(out, ": %s, %u glyphs, %u global subrs, %u private dicts\n", f->cff2 ? "CFF2" : "CFF", (unsigned)nglyphs, (unsigned)f->gsubrs.count,
                   (unsigned)f->nfd);
    ids = charset_read(f, nglyphs);
    memset(&r, 0, sizeof(r));
    r.font = f;
    for (gid = 0; gid < nglyphs && status == XXBYTE_STATUS_OK; ++gid) {
        const uint8_t *p;
        size_t n;
        int64_t fd = fd_of(f, gid);
        xx_buf_appendf(out, "; glyph %u", (unsigned)gid);
        if (ids != NULL && ids[gid] != 0xFFFFFFFFu) {
            if (gid == 0) {
                put_quoted(out, (const uint8_t *)".notdef", 7);
            } else if (f->top.is_cid) {
                xx_buf_appendf(out, " \"cid%05u\"", (unsigned)ids[gid]);
            } else {
                put_sid(f, ids[gid], out);
            }
        }
        if (!index_item(&f->charstrings, gid, &p, &n)) {
            xx_buf_append_str(out, ": damaged CharStrings INDEX\n");
            continue;
        }
        if (fd >= 0) {
            xx_buf_appendf(out, ": fd %u, %u bytes\n", (unsigned)fd, (unsigned)n);
        } else {
            xx_buf_appendf(out, ": no font dict, %u bytes\n", (unsigned)n);
        }
        r.fd = fd >= 0 ? &f->fds[fd] : NULL;
        status = list_one(&r, mode, p, n, NULL, flags, out);
    }
    /* global subrs not run by a glyph run with font dict 0 */
    r.fd = f->nfd != 0 ? &f->fds[0] : NULL;
    for (i = 0; i < f->gsubrs.count && status == XXBYTE_STATUS_OK; ++i) {
        const uint8_t *p;
        size_t n;
        xx_buf_appendf(out, "; global subr %u (call %lld)", (unsigned)i, (long long)i - (long long)subr_bias(f->gsubrs.count));
        if (!index_item(&f->gsubrs, i, &p, &n)) {
            xx_buf_append_str(out, ": damaged INDEX\n");
            continue;
        }
        xx_buf_appendf(out, ": %u bytes\n", (unsigned)n);
        status = list_one(&r, mode, p, n, &f->grecs[i], flags, out);
    }
    for (i = 0; i < f->nfd && status == XXBYTE_STATUS_OK; ++i) {
        uint32_t s;
        const cff_fd *fd = &f->fds[i];
        if (!fd->has_subrs) {
            continue;
        }
        r.fd = fd;
        for (s = 0; s < fd->subrs.count && status == XXBYTE_STATUS_OK; ++s) {
            const uint8_t *p;
            size_t n;
            xx_buf_appendf(out, "; local subr %u of fd %u (call %lld)", (unsigned)s, (unsigned)i, (long long)s - (long long)subr_bias(fd->subrs.count));
            if (!index_item(&fd->subrs, s, &p, &n)) {
                xx_buf_append_str(out, ": damaged INDEX\n");
                continue;
            }
            xx_buf_appendf(out, ": %u bytes\n", (unsigned)n);
            status = list_one(&r, mode, p, n, &fd->recs[s], flags, out);
        }
    }
    run_free(&r);
    xx_mem_free(ids);
    if (status == XXBYTE_STATUS_OK && !xx_buf_ok(out)) {
        status = XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    return status;
}

static int is_cff_table(const uint8_t *t, size_t size)
{
    if (size < 4) {
        return 0;
    }
    if (t[0] == 1) {
        return t[2] >= 4 && t[3] >= 1 && t[3] <= 4;
    }
    return t[0] == 2 && size >= 5 && t[2] >= 5;
}

/* Lists a CFF or CFF2 table. */
static xxbyte_status list_table(uint32_t mode, const uint8_t *t, size_t size, uint32_t flags, xx_buf_t *out)
{
    cff_font f;
    xxbyte_status status = XXBYTE_STATUS_OK;
    uint32_t table_mode;

    if (!is_cff_table(t, size)) {
        xx_buf_append_str(out, "; not a CFF or CFF2 table\n");
        return XXBYTE_STATUS_OK;
    }
    table_mode = t[0] == 2 ? XXBYTE_CFF_MODE_CFF2 : XXBYTE_CFF_MODE_CFF;
    if (mode != XXBYTE_MODE_AUTO && mode != table_mode) {
        xx_buf_appendf(out, "; a %s table, but the mode is %s\n", table_mode == XXBYTE_CFF_MODE_CFF2 ? "CFF2" : "CFF",
                       mode == XXBYTE_CFF_MODE_CFF2 ? "CFF2" : "CFF");
        return XXBYTE_STATUS_OK;
    }
    memset(&f, 0, sizeof(f));
    f.t = t;
    f.size = size;
    f.cff2 = table_mode == XXBYTE_CFF_MODE_CFF2;
    if (f.cff2) {
        size_t hdr = t[2], len = be16(t + 3);
        if (hdr > size || len > size - hdr) {
            xx_buf_append_str(out, "; CFF2 Top DICT outside the table\n");
            return XXBYTE_STATUS_OK;
        }
        dict_read(t + hdr, len, 1, &f.top);
        if (!index_read(t, size, hdr + len, 1, &f.gsubrs)) {
            xx_buf_append_str(out, "; damaged Global Subr INDEX\n");
            return XXBYTE_STATUS_OK;
        }
        status = list_font(table_mode, &f, 0, NULL, 0, flags, out);
        font_free(&f);
    } else {
        cff_index names, tops;
        uint32_t i;
        if (!index_read(t, size, t[2], 0, &names) || !index_read(t, size, names.end, 0, &tops) || !index_read(t, size, tops.end, 0, &f.strings) ||
            !index_read(t, size, f.strings.end, 0, &f.gsubrs)) {
            xx_buf_append_str(out, "; damaged CFF header INDEX\n");
            return XXBYTE_STATUS_OK;
        }
        f.has_strings = 1;
        for (i = 0; i < tops.count && status == XXBYTE_STATUS_OK; ++i) {
            const uint8_t *p, *name = NULL;
            size_t n, name_len = 0;
            cff_index gsubrs = f.gsubrs, strings = f.strings;
            memset(&f, 0, sizeof(f));
            f.t = t;
            f.size = size;
            f.gsubrs = gsubrs;
            f.strings = strings;
            f.has_strings = 1;
            if (!index_item(&tops, i, &p, &n)) {
                xx_buf_appendf(out, "; font %u: damaged Top DICT INDEX\n", (unsigned)i);
                continue;
            }
            if (!index_item(&names, i, &name, &name_len)) {
                name = NULL;
            }
            dict_read(p, n, 0, &f.top);
            status = list_font(table_mode, &f, i, name, name_len, flags, out);
            font_free(&f);
        }
    }
    return status;
}

/* ---- sfnt containers ---- */

typedef struct sfnt_table {
    uint32_t tag;
    const uint8_t *data;
    size_t size;
    uint8_t *owned;
} sfnt_table;

static int sfnt_version_ok(uint32_t v)
{
    return v == 0x00010000u || v == CFF_TAG('t', 'r', 'u', 'e') || v == CFF_TAG('O', 'T', 'T', 'O') || v == CFF_TAG('t', 'y', 'p', '1');
}

static xxbyte_status list_sfnt_tables(uint32_t mode, sfnt_table *tables, uint32_t n, uint32_t font, uint32_t flags, xx_buf_t *out)
{
    uint32_t i, found = 0;
    xxbyte_status status = XXBYTE_STATUS_OK;

    for (i = 0; i < n && status == XXBYTE_STATUS_OK; ++i) {
        if (tables[i].tag != CFF_TAG('C', 'F', 'F', ' ') && tables[i].tag != CFF_TAG('C', 'F', 'F', '2')) {
            continue;
        }
        ++found;
        if (tables[i].data == NULL) {
            xx_buf_appendf(out, "; sfnt font %u: '%s' table outside the file\n", (unsigned)font, tables[i].tag == CFF_TAG('C', 'F', 'F', '2') ? "CFF2" : "CFF ");
            continue;
        }
        xx_buf_appendf(out, "; sfnt font %u: '%s' table, %u bytes\n", (unsigned)font, tables[i].tag == CFF_TAG('C', 'F', 'F', '2') ? "CFF2" : "CFF ",
                       (unsigned)tables[i].size);
        status = list_table(mode, tables[i].data, tables[i].size, flags, out);
    }
    if (found == 0) {
        xx_buf_appendf(out, "; sfnt font %u: no CFF or CFF2 table\n", (unsigned)font);
    }
    return status;
}

static xxbyte_status list_sfnt(uint32_t mode, const uint8_t *data, size_t size, size_t offset, uint32_t font, uint32_t flags, xx_buf_t *out)
{
    sfnt_table *tables;
    uint32_t n, i;
    xxbyte_status status;

    if (offset > size || size - offset < 12 || !sfnt_version_ok(be32(data + offset))) {
        xx_buf_appendf(out, "; sfnt font %u: not an sfnt font\n", (unsigned)font);
        return XXBYTE_STATUS_OK;
    }
    n = be16(data + offset + 4);
    if (n > CFF_MAX_SFNT_TABLES || (size - offset - 12) / 16 < n) {
        xx_buf_appendf(out, "; sfnt font %u: damaged table directory\n", (unsigned)font);
        return XXBYTE_STATUS_OK;
    }
    tables = (sfnt_table *)xx_mem_alloc((n ? n : 1) * sizeof(*tables));
    if (tables == NULL) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    for (i = 0; i < n; ++i) {
        const uint8_t *r = data + offset + 12 + 16 * (size_t)i;
        uint32_t off = be32(r + 8), len = be32(r + 12);
        tables[i].tag = be32(r);
        tables[i].owned = NULL;
        tables[i].size = len;
        tables[i].data = (off <= size && len <= size - off) ? data + off : NULL;
    }
    status = list_sfnt_tables(mode, tables, n, font, flags, out);
    xx_mem_free(tables);
    return status;
}

static xxbyte_status list_woff(uint32_t mode, const uint8_t *data, size_t size, uint32_t flags, xx_buf_t *out)
{
    sfnt_table *tables;
    uint32_t n, i;
    size_t inflated = 0; /* all the tables together stay within CFF_WOFF_TABLE_LIMIT */
    xxbyte_status status;

    if (size < 44) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    n = be16(data + 12);
    if (n > CFF_MAX_SFNT_TABLES || (size - 44) / 20 < n) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    tables = (sfnt_table *)xx_mem_alloc((n ? n : 1) * sizeof(*tables));
    if (tables == NULL) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    for (i = 0; i < n; ++i) {
        const uint8_t *r = data + 44 + 20 * (size_t)i;
        uint32_t tag = be32(r), off = be32(r + 4), comp = be32(r + 8), orig = be32(r + 12);
        tables[i].tag = tag;
        tables[i].owned = NULL;
        tables[i].data = NULL;
        tables[i].size = orig;
        if (off > size || comp > size - off || (tag != CFF_TAG('C', 'F', 'F', ' ') && tag != CFF_TAG('C', 'F', 'F', '2'))) {
            continue;
        }
        if (comp == orig) {
            tables[i].data = data + off;
        } else if (comp < orig && orig <= CFF_WOFF_TABLE_LIMIT - inflated) {
            size_t got = 0;
            inflated += orig;
            tables[i].owned = (uint8_t *)xx_mem_alloc(orig ? orig : 1);
            if (tables[i].owned == NULL) {
                uint32_t j;
                for (j = 0; j < i; ++j) {
                    xx_mem_free(tables[j].owned);
                }
                xx_mem_free(tables);
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
            if (xxbyte_inflate(data + off, comp, 1, tables[i].owned, orig, &got, NULL) == XXBYTE_STATUS_OK && got == orig) {
                tables[i].data = tables[i].owned;
            }
        }
    }
    status = list_sfnt_tables(mode, tables, n, 0, flags, out);
    for (i = 0; i < n; ++i) {
        xx_mem_free(tables[i].owned);
    }
    xx_mem_free(tables);
    return status;
}

xxbyte_status xxbyte_cff_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    uint32_t tag;

    if (size < 4) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    tag = be32(data);
    if (tag == CFF_TAG('w', 'O', 'F', '2')) {
        return XXBYTE_STATUS_UNSUPPORTED_FORMAT;
    }
    if (tag == CFF_TAG('w', 'O', 'F', 'F')) {
        return list_woff(mode, data, size, listing_flags, out);
    }
    if (tag == CFF_TAG('t', 't', 'c', 'f')) {
        uint32_t n, i;
        xxbyte_status status = XXBYTE_STATUS_OK;
        if (size < 12) {
            return XXBYTE_STATUS_TRUNCATED;
        }
        n = be32(data + 8);
        if ((size - 12) / 4 < n) {
            return XXBYTE_STATUS_TRUNCATED;
        }
        for (i = 0; i < n && status == XXBYTE_STATUS_OK; ++i) {
            status = list_sfnt(mode, data, size, be32(data + 12 + 4 * (size_t)i), i, listing_flags, out);
        }
        return status;
    }
    if (sfnt_version_ok(tag)) {
        return list_sfnt(mode, data, size, 0, 0, listing_flags, out);
    }
    if (is_cff_table(data, size)) {
        return list_table(mode, data, size, listing_flags, out);
    }
    return XXBYTE_STATUS_UNSUPPORTED_FORMAT;
}

#else
typedef int xxbyte_cff_file_disabled;
#endif
