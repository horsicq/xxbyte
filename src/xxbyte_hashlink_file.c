/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * HashLink module listing (.hl, bytecode versions 2-7). The layout follows
 * the reader of HashLink's src/code.c (MIT, Haxe Foundation), read for the
 * facts: header, ints, floats, strings, bytes, debug files, types, globals,
 * natives, functions (with their debug information), constants.
 */

#include "xxbyte_hashlink_internal.h"

#include "xxbyte/xxbyte_hashlink.h"
#include "xxbyte/xxbyte_xxfc.h"

#include <xxfclib/memory/xx_memory.h>

#if XXBYTE_USE_HASHLINK

#define HL_MAX_VERSION 7u
#define HL_BUILD_ID_SIZE 16u
#define HL_STRING_PREVIEW 80u

enum { HFUN = 10, HOBJ = 11, HREF = 14, HVIRTUAL = 15, HABSTRACT = 17, HENUM = 18, HNULL = 19, HMETHOD = 20, HSTRUCT = 21, HPACKED = 22, HLAST = 24 };

static const char *const hl_kind_names[HLAST] = {"void", "u8",   "u16",      "i32",     "i64",      "f32",  "f64",  "bool",
                                                 "bytes", "dyn", "fun",      "obj",     "array",    "type", "ref",  "virtual",
                                                 "dynobj", "abstract", "enum", "null", "method", "struct", "packed", "guid"};

typedef struct hl_reader {
    const uint8_t *b;
    size_t size, pos;
    xxbyte_status error;
} hl_reader;

typedef struct hl_mod {
    hl_reader r;
    uint32_t version, flags, mode;
    int32_t nints, nfloats, nstrings, nbytes, ntypes, nglobals, nnatives, nfunctions, nconstants, entrypoint, ndebugfiles;
    size_t ints_pos, floats_pos;
    size_t *str_pos; /* offset of each string in b */
    int32_t *str_len;
    size_t bytes_data;
    int32_t bytes_size;
    int32_t *bytes_pos;
    size_t *dbg_pos;
    int32_t *dbg_len;
    uint8_t *type_kind;
    int32_t *type_name; /* string index of the obj, struct, enum or abstract name, -1 */
    int32_t *type_param;
    int32_t *global_type;
    /* function names by findex: object name and member name string indices, or a native */
    int32_t nfindex;
    int32_t *fn_owner, *fn_member, *fn_native;
    int32_t *native_lib, *native_name;
    uint32_t listing_flags;
    xx_buf_t *out;
} hl_mod;

static uint32_t rb(hl_reader *r)
{
    if (r->error) return 0;
    if (r->pos >= r->size) {
        r->error = XXBYTE_STATUS_TRUNCATED;
        return 0;
    }
    return r->b[r->pos++];
}

static int32_t ri(hl_reader *r)
{
    int32_t v = 0;
    uint32_t w = 0;
    if (r->error) return 0;
    if (xxbyte_hashlink_read_index(r->b + r->pos, r->size - r->pos, &v, &w, NULL) != XXBYTE_STATUS_OK) {
        r->error = XXBYTE_STATUS_TRUNCATED;
        return 0;
    }
    r->pos += w;
    return v;
}

static int32_t ru(hl_reader *r)
{
    int32_t v = ri(r);
    if (v < 0 && !r->error) r->error = XXBYTE_STATUS_INVALID_INSTRUCTION;
    return r->error ? 0 : v;
}

static int32_t r32(hl_reader *r)
{
    uint32_t v;
    if (r->error) return 0;
    if (r->size - r->pos < 4) {
        r->error = XXBYTE_STATUS_TRUNCATED;
        return 0;
    }
    v = (uint32_t)r->b[r->pos] | (uint32_t)r->b[r->pos + 1] << 8 | (uint32_t)r->b[r->pos + 2] << 16 | (uint32_t)r->b[r->pos + 3] << 24;
    r->pos += 4;
    return (int32_t)v;
}

/* A count of items that take a byte each at least. */
static int32_t rcount(hl_reader *r)
{
    int32_t n = ru(r);
    if (!r->error && (size_t)n > r->size - r->pos) r->error = XXBYTE_STATUS_TRUNCATED;
    return r->error ? 0 : n;
}

static void *zalloc(size_t count, size_t size)
{
    return xx_mem_calloc(count ? count : 1u, size);
}

static void put_escaped(xx_buf_t *out, const uint8_t *s, size_t n, size_t limit)
{
    size_t i;
    xx_buf_append_char(out, '"');
    for (i = 0; i < n; ++i) {
        uint8_t c = s[i];
        if (limit && i >= limit) {
            xx_buf_append_str(out, "...");
            break;
        }
        if (c == '"' || c == '\\') {
            xx_buf_append_char(out, '\\');
            xx_buf_append_char(out, (char)c);
        } else if (c == '\n') xx_buf_append_str(out, "\\n");
        else if (c == '\r') xx_buf_append_str(out, "\\r");
        else if (c == '\t') xx_buf_append_str(out, "\\t");
        else if (c < 0x20u || c == 0x7Fu) xx_buf_appendf(out, "\\x%02X", (unsigned)c);
        else xx_buf_append_char(out, (char)c);
    }
    xx_buf_append_char(out, '"');
}

static void put_string(hl_mod *m, int32_t index, size_t limit)
{
    if (index >= 0 && index < m->nstrings) put_escaped(m->out, m->r.b + m->str_pos[index], (size_t)m->str_len[index], limit);
    else xx_buf_appendf(m->out, "s%d?", (int)index);
}

static void put_double(xx_buf_t *out, const uint8_t *p)
{
    xxbyte_fmt fmt;
    double d;
    uint64_t bits = 0;
    int i;
    for (i = 7; i >= 0; --i) bits = bits << 8 | p[i];
    memcpy(&d, &bits, sizeof(d));
    memset(&fmt, 0, sizeof(fmt));
    fmt.out = out;
    xxbyte_fmt_double(&fmt, d);
}

/* Short name of a type: "i32", "Main", "ref<i32>". */
static void put_type(hl_mod *m, int32_t t, int depth)
{
    uint32_t k;
    if (t < 0 || t >= m->ntypes || !m->type_kind) {
        xx_buf_appendf(m->out, "t%d?", (int)t);
        return;
    }
    k = m->type_kind[t];
    if (m->type_name[t] >= 0 && m->type_name[t] < m->nstrings) {
        xx_buf_append(m->out, m->r.b + m->str_pos[m->type_name[t]], (size_t)m->str_len[m->type_name[t]]);
        return;
    }
    xx_buf_append_str(m->out, k < HLAST ? hl_kind_names[k] : "?");
    if ((k == HREF || k == HNULL || k == HPACKED) && depth < 4) {
        xx_buf_append_char(m->out, '<');
        put_type(m, m->type_param[t], depth + 1);
        xx_buf_append_char(m->out, '>');
    }
}

static void put_function_name(hl_mod *m, int32_t f)
{
    if (f < 0 || f >= m->nfindex) return;
    if (m->fn_native[f] >= 0) {
        int32_t n = m->fn_native[f];
        if (m->native_lib[n] >= 0 && m->native_lib[n] < m->nstrings)
            xx_buf_append(m->out, m->r.b + m->str_pos[m->native_lib[n]], (size_t)m->str_len[m->native_lib[n]]);
        xx_buf_append_char(m->out, '@');
        if (m->native_name[n] >= 0 && m->native_name[n] < m->nstrings)
            xx_buf_append(m->out, m->r.b + m->str_pos[m->native_name[n]], (size_t)m->str_len[m->native_name[n]]);
        return;
    }
    if (m->fn_owner[f] >= 0 && m->fn_owner[f] < m->nstrings) {
        xx_buf_append(m->out, m->r.b + m->str_pos[m->fn_owner[f]], (size_t)m->str_len[m->fn_owner[f]]);
        if (m->fn_member[f] >= 0) xx_buf_append_char(m->out, '.');
    }
    if (m->fn_member[f] >= 0 && m->fn_member[f] < m->nstrings)
        xx_buf_append(m->out, m->r.b + m->str_pos[m->fn_member[f]], (size_t)m->str_len[m->fn_member[f]]);
}

static int has_function_name(hl_mod *m, int32_t f)
{
    return f >= 0 && f < m->nfindex && (m->fn_native[f] >= 0 || m->fn_owner[f] >= 0 || m->fn_member[f] >= 0);
}

static void free_mod(hl_mod *m)
{
    xx_mem_free(m->str_pos);
    xx_mem_free(m->str_len);
    xx_mem_free(m->bytes_pos);
    xx_mem_free(m->dbg_pos);
    xx_mem_free(m->dbg_len);
    xx_mem_free(m->type_kind);
    xx_mem_free(m->type_name);
    xx_mem_free(m->type_param);
    xx_mem_free(m->global_type);
    xx_mem_free(m->fn_owner);
    xx_mem_free(m->fn_member);
    xx_mem_free(m->fn_native);
    xx_mem_free(m->native_lib);
    xx_mem_free(m->native_name);
}

/* A string block: size, data, count lengths (each string NUL-terminated). */
static int read_strings(hl_mod *m, int32_t count, size_t **pos, int32_t **len)
{
    hl_reader *r = &m->r;
    int32_t size = r32(r), i;
    size_t base, at;
    if (r->error) return 0;
    if (size < 0 || (size_t)size > r->size - r->pos) {
        r->error = size < 0 ? XXBYTE_STATUS_INVALID_INSTRUCTION : XXBYTE_STATUS_TRUNCATED;
        return 0;
    }
    base = r->pos;
    r->pos += (size_t)size;
    *pos = (size_t *)zalloc((size_t)count, sizeof(size_t));
    *len = (int32_t *)zalloc((size_t)count, sizeof(int32_t));
    if (!*pos || !*len) {
        r->error = XXBYTE_STATUS_OUT_OF_MEMORY;
        return 0;
    }
    at = base;
    for (i = 0; i < count; ++i) {
        int32_t n = ru(r);
        if (r->error) return 0;
        if ((size_t)n >= base + (size_t)size - at || r->b[at + (size_t)n] != 0) {
            r->error = XXBYTE_STATUS_INVALID_INSTRUCTION;
            return 0;
        }
        (*pos)[i] = at;
        (*len)[i] = n;
        at += (size_t)n + 1u;
    }
    return 1;
}

static int32_t type_index(hl_mod *m)
{
    int32_t t = ri(&m->r);
    if (!m->r.error && (t < 0 || t >= m->ntypes)) m->r.error = XXBYTE_STATUS_INVALID_INSTRUCTION;
    return m->r.error ? 0 : t;
}

static int32_t string_index(hl_mod *m)
{
    int32_t s = ri(&m->r);
    if (!m->r.error && (s < 0 || s >= m->nstrings)) m->r.error = XXBYTE_STATUS_INVALID_INSTRUCTION;
    return m->r.error ? 0 : s;
}

static void set_member(hl_mod *m, int32_t f, int32_t owner, int32_t member)
{
    if (f >= 0 && f < m->nfindex && m->fn_owner[f] < 0 && m->fn_member[f] < 0) {
        m->fn_owner[f] = owner;
        m->fn_member[f] = member;
    }
}

static int read_type(hl_mod *m, int32_t t)
{
    hl_reader *r = &m->r;
    xx_buf_t *out = m->out;
    uint32_t kind = rb(r);
    int32_t i, j;
    if (r->error) return 0;
    m->type_kind[t] = (uint8_t)kind;
    xx_buf_appendf(out, "  t%d = %s", (int)t, kind < HLAST ? hl_kind_names[kind] : "?");
    switch (kind) {
        case HFUN:
        case HMETHOD: {
            int32_t nargs = (int32_t)rb(r);
            xx_buf_append_char(out, '(');
            for (i = 0; i < nargs && !r->error; ++i) {
                int32_t a = type_index(m);
                if (r->error) return 0;
                xx_buf_appendf(out, "%st%d", i ? ", " : "", (int)a);
            }
            i = type_index(m);
            if (r->error) return 0;
            xx_buf_appendf(out, "): t%d\n", (int)i);
            break;
        }
        case HOBJ:
        case HSTRUCT: {
            int32_t name = string_index(m), super = ri(r), global = ru(r), nfields = rcount(r), nproto = rcount(r), nbind = rcount(r);
            if (r->error) return 0;
            m->type_name[t] = name;
            xx_buf_append_char(out, ' ');
            put_string(m, name, 0);
            if (super >= m->ntypes) {
                r->error = XXBYTE_STATUS_INVALID_INSTRUCTION;
                return 0;
            }
            if (super >= 0) xx_buf_appendf(out, " extends t%d", (int)super);
            if (global) xx_buf_appendf(out, ", global g%d", (int)(global - 1));
            xx_buf_append_char(out, '\n');
            for (i = 0; i < nfields; ++i) {
                int32_t fname = string_index(m), ft = type_index(m);
                if (r->error) return 0;
                xx_buf_appendf(out, "    field fld%d ", (int)i);
                put_string(m, fname, 0);
                xx_buf_appendf(out, ": t%d\n", (int)ft);
            }
            for (i = 0; i < nproto; ++i) {
                int32_t pname = string_index(m), findex = ru(r), pindex = ri(r);
                if (r->error) return 0;
                xx_buf_appendf(out, "    proto fld%d ", (int)i);
                put_string(m, pname, 0);
                xx_buf_appendf(out, ": f%d, slot %d\n", (int)findex, (int)pindex);
                set_member(m, findex, name, pname);
            }
            for (i = 0; i < nbind; ++i) {
                int32_t fid = ru(r), findex = ru(r);
                if (r->error) return 0;
                xx_buf_appendf(out, "    binding fld%d = f%d\n", (int)fid, (int)findex);
            }
            break;
        }
        case HVIRTUAL: {
            int32_t nfields = rcount(r);
            if (r->error) return 0;
            xx_buf_append_char(out, '\n');
            for (i = 0; i < nfields; ++i) {
                int32_t fname = string_index(m), ft = type_index(m);
                if (r->error) return 0;
                xx_buf_appendf(out, "    field fld%d ", (int)i);
                put_string(m, fname, 0);
                xx_buf_appendf(out, ": t%d\n", (int)ft);
            }
            break;
        }
        case HABSTRACT: {
            int32_t name = string_index(m);
            if (r->error) return 0;
            m->type_name[t] = name;
            xx_buf_append_char(out, ' ');
            put_string(m, name, 0);
            xx_buf_append_char(out, '\n');
            break;
        }
        case HENUM: {
            int32_t name = string_index(m), global = ru(r), n = rcount(r);
            if (r->error) return 0;
            m->type_name[t] = name;
            xx_buf_append_char(out, ' ');
            put_string(m, name, 0);
            if (global) xx_buf_appendf(out, ", global g%d", (int)(global - 1));
            xx_buf_append_char(out, '\n');
            for (i = 0; i < n; ++i) {
                int32_t cname = string_index(m), np = rcount(r);
                if (r->error) return 0;
                xx_buf_appendf(out, "    construct ctr%d ", (int)i);
                put_string(m, cname, 0);
                if (np) xx_buf_append_char(out, '(');
                for (j = 0; j < np; ++j) {
                    int32_t pt = type_index(m);
                    if (r->error) return 0;
                    xx_buf_appendf(out, "%st%d", j ? ", " : "", (int)pt);
                }
                if (np) xx_buf_append_char(out, ')');
                if (m->version >= 7 && np) {
                    xx_buf_append_str(out, " names");
                    for (j = 0; j < np; ++j) {
                        int32_t k = ru(r);
                        if (r->error) return 0;
                        xx_buf_append_str(out, j ? ", " : " ");
                        if (k > 0 && k - 1 < m->nstrings) put_string(m, k - 1, 0);
                        else xx_buf_append_char(out, '-');
                    }
                }
                xx_buf_append_char(out, '\n');
            }
            break;
        }
        case HREF:
        case HNULL:
        case HPACKED: {
            int32_t p = type_index(m);
            if (r->error) return 0;
            m->type_param[t] = p;
            xx_buf_appendf(out, " t%d\n", (int)p);
            break;
        }
        default:
            if (kind >= HLAST) {
                r->error = XXBYTE_STATUS_INVALID_INSTRUCTION;
                return 0;
            }
            xx_buf_append_char(out, '\n');
            break;
    }
    return 1;
}

/* Debug positions of nops opcodes (the encoding of HashLink's writer). */
static int read_debug(hl_mod *m, int32_t nops, int32_t *file, int32_t *line)
{
    hl_reader *r = &m->r;
    int32_t curfile = -1, i = 0;
    uint32_t curline = 0; /* wraps on hostile input instead of overflowing */
    while (i < nops) {
        uint32_t c = rb(r);
        if (r->error) return 0;
        if (c & 1u) {
            c >>= 1;
            curfile = (int32_t)(c << 8 | rb(r));
            if (curfile >= m->ndebugfiles) r->error = XXBYTE_STATUS_INVALID_INSTRUCTION;
        } else if (c & 2u) {
            int32_t delta = (int32_t)(c >> 6), count = (int32_t)((c >> 2) & 15u);
            if (i + count > nops) r->error = XXBYTE_STATUS_INVALID_INSTRUCTION;
            while (count-- > 0 && !r->error) {
                file[i] = curfile;
                line[i] = (int32_t)curline;
                ++i;
            }
            curline += (uint32_t)delta;
        } else if (c & 4u) {
            curline += c >> 3;
            file[i] = curfile;
            line[i] = (int32_t)curline;
            ++i;
        } else {
            uint32_t b2 = rb(r), b3 = rb(r);
            curline = (c >> 3) | b2 << 5 | b3 << 13;
            file[i] = curfile;
            line[i] = (int32_t)curline;
            ++i;
        }
        if (r->error) return 0;
    }
    return 1;
}

static void rewind_buf(xx_buf_t *out, size_t mark)
{
    if (mark < out->size && out->data) {
        out->size = mark;
        out->data[mark] = 0;
    }
}

/* What an operand names, after ";". */
static void comment_operand(hl_mod *m, const xxbyte_operand *op, int32_t index, int *first)
{
    xx_buf_t *out = m->out;
    int32_t v = (int32_t)op->value;
    size_t mark = out->size;
    xx_buf_append_str(out, *first ? "  ; " : ", ");
    if (op->type == XXBYTE_OPERAND_IMMEDIATE && (op->flags & XXBYTE_HASHLINK_OPERAND_FLAG_JUMP)) {
        xx_buf_appendf(out, "@%d", (int)(index + 1 + v));
    } else if (op->type != XXBYTE_OPERAND_INDEX) {
        rewind_buf(out, mark);
        return;
    } else if (op->kind == XXBYTE_HASHLINK_INDEX_INT && v >= 0 && v < m->nints) {
        const uint8_t *p = m->r.b + m->ints_pos + 4u * (size_t)v;
        xx_buf_appendf(out, "%d", (int)(int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24));
    } else if (op->kind == XXBYTE_HASHLINK_INDEX_FLOAT && v >= 0 && v < m->nfloats) {
        put_double(out, m->r.b + m->floats_pos + 8u * (size_t)v);
    } else if (op->kind == XXBYTE_HASHLINK_INDEX_STRING && v >= 0 && v < m->nstrings) {
        put_string(m, v, HL_STRING_PREVIEW);
    } else if (op->kind == XXBYTE_INDEX_FUNCTION && has_function_name(m, v)) {
        put_function_name(m, v);
    } else if (op->kind == XXBYTE_INDEX_GLOBAL && v >= 0 && v < m->nglobals) {
        put_type(m, m->global_type[v], 0);
    } else if (op->kind == XXBYTE_HASHLINK_INDEX_TYPE && v >= 0 && v < m->ntypes) {
        put_type(m, v, 0);
    } else {
        rewind_buf(out, mark);
        return;
    }
    *first = 0;
}

static int read_function(hl_mod *m, int32_t number)
{
    hl_reader *r = &m->r;
    xx_buf_t *out = m->out;
    int32_t type = type_index(m), findex = ru(r), nregs = rcount(r), nops = rcount(r), i, lname = 0;
    int32_t *regs = NULL, *dfile = NULL, *dline = NULL;
    size_t *opos = NULL;
    int ok = 0;
    if (r->error) return 0;
    regs = (int32_t *)zalloc((size_t)nregs, sizeof(int32_t));
    opos = (size_t *)zalloc((size_t)nops + 1u, sizeof(size_t));
    if (!regs || !opos) {
        r->error = XXBYTE_STATUS_OUT_OF_MEMORY;
        goto done;
    }
    for (i = 0; i < nregs; ++i) {
        regs[i] = type_index(m);
        if (r->error) goto done;
    }
    for (i = 0; i < nops; ++i) {
        xxbyte_instruction insn;
        xxbyte_status st;
        opos[i] = r->pos;
        st = xxbyte_decode(XXBYTE_FAMILY_HASHLINK, m->mode, r->b + r->pos, r->size - r->pos, r->pos, &insn);
        if (st != XXBYTE_STATUS_OK) {
            r->error = st == XXBYTE_STATUS_END_OF_INPUT ? XXBYTE_STATUS_TRUNCATED : st;
            goto done;
        }
        r->pos += insn.size;
    }
    opos[nops] = r->pos;
    if (m->version >= 7) {
        lname = ru(r);
        if (r->error) goto done;
        if (lname > 0 && lname - 1 < m->nstrings && findex >= 0 && findex < m->nfindex && m->fn_native[findex] < 0) {
            m->fn_owner[findex] = -1;
            m->fn_member[findex] = lname - 1;
        }
    }
    if (m->flags & 1u) {
        dfile = (int32_t *)zalloc((size_t)nops, sizeof(int32_t));
        dline = (int32_t *)zalloc((size_t)nops, sizeof(int32_t));
        if (!dfile || !dline) {
            r->error = XXBYTE_STATUS_OUT_OF_MEMORY;
            goto done;
        }
        if (!read_debug(m, nops, dfile, dline)) goto done;
    }
    xx_buf_appendf(out, "\nf%d: t%d, %d registers, %d opcodes", (int)findex, (int)type, (int)nregs, (int)nops);
    if (has_function_name(m, findex)) {
        xx_buf_append_str(out, "  ; ");
        put_function_name(m, findex);
    }
    xx_buf_appendf(out, "  (function %d)\n", (int)number);
    for (i = 0; i < nregs; ++i) {
        xx_buf_appendf(out, "  r%d: t%d ", (int)i, (int)regs[i]);
        put_type(m, regs[i], 0);
        xx_buf_append_char(out, '\n');
    }
    for (i = 0; i < nops; ++i) {
        xxbyte_instruction insn;
        uint32_t k;
        int first = 1;
        xxbyte_decode(XXBYTE_FAMILY_HASHLINK, m->mode, r->b + opos[i], opos[i + 1] - opos[i], opos[i], &insn);
        xx_buf_appendf(out, "  @%-5d", (int)i);
        if (!(m->listing_flags & XXBYTE_LISTING_NO_ADDRESS)) xx_buf_appendf(out, " %08llX", (unsigned long long)opos[i]);
        if (!(m->listing_flags & XXBYTE_LISTING_NO_BYTES)) {
            size_t j, n = insn.size;
            xx_buf_append_str(out, "  ");
            for (j = 0; j < n && j < 8; ++j) xx_buf_appendf(out, "%s%02X", j ? " " : "", (unsigned)insn.code[j]);
            if (n > 8) xx_buf_append_str(out, " ..");
            for (; j < 8; ++j) xx_buf_append_str(out, "   ");
        }
        xx_buf_append_str(out, "  ");
        if (!xxbyte_format_to_buf(&insn, (m->listing_flags & XXBYTE_LISTING_UPPERCASE) ? XXBYTE_FORMAT_UPPERCASE : 0u, NULL, NULL, out)) {
            r->error = XXBYTE_STATUS_OUT_OF_MEMORY;
            goto done;
        }
        for (k = 0; k < insn.operand_count; ++k) comment_operand(m, &insn.operands[k], i, &first);
        if (insn.opcode == HL_OP_SWITCH) {
            uint32_t e;
            for (e = 0; e < insn.table_count; ++e) {
                int32_t v = 0;
                xxbyte_hashlink_table_entry(&insn, e, &v, NULL, NULL);
                xx_buf_appendf(out, "%s%u: @%d", first ? "  ; " : ", ", (unsigned)e, (int)(i + 1 + v));
                first = 0;
            }
        }
        if (dfile && dfile[i] >= 0 && dfile[i] < m->ndebugfiles) {
            xx_buf_append_str(out, first ? "  ; " : "  ; ");
            xx_buf_append(out, r->b + m->dbg_pos[dfile[i]], (size_t)m->dbg_len[dfile[i]]);
            xx_buf_appendf(out, ":%d", (int)dline[i]);
        }
        xx_buf_append_char(out, '\n');
    }
    if ((m->flags & 1u) && m->version >= 3) {
        int32_t n = rcount(r);
        if (r->error) goto done;
        for (i = 0; i < n; ++i) {
            int32_t name = ru(r), at = ri(r) - 1, end = m->version >= 6 ? ri(r) - 1 : -1;
            if (r->error) goto done;
            xx_buf_append_str(out, "  var ");
            put_string(m, name, 0);
            xx_buf_appendf(out, " @%d", (int)at);
            if (m->version >= 6) xx_buf_appendf(out, " end @%d", (int)end);
            xx_buf_append_char(out, '\n');
        }
    }
    ok = 1;
done:
    xx_mem_free(regs);
    xx_mem_free(opos);
    xx_mem_free(dfile);
    xx_mem_free(dline);
    return ok;
}

static xxbyte_status list_module(hl_mod *m)
{
    hl_reader *r = &m->r;
    xx_buf_t *out = m->out;
    int32_t i, j;
    size_t types_pos;
    if (r->size < 4 || r->b[0] != 'H' || r->b[1] != 'L' || r->b[2] != 'B') return XXBYTE_STATUS_INVALID_INSTRUCTION;
    m->version = r->b[3];
    r->pos = 4;
    if (m->version <= 1 || m->version > HL_MAX_VERSION) return XXBYTE_STATUS_UNSUPPORTED_FORMAT;
    if (m->mode == XXBYTE_MODE_AUTO) m->mode = m->version >= 5 ? XXBYTE_HASHLINK_MODE_HL5 : XXBYTE_HASHLINK_MODE_HL4;
    xx_buf_appendf(out, "; HashLink module, bytecode version %u\n", (unsigned)m->version);
    if (m->version >= 7) {
        int32_t fsize = r32(r);
        if (r->error) return r->error;
        if (r->size - r->pos < HL_BUILD_ID_SIZE) return XXBYTE_STATUS_TRUNCATED;
        xx_buf_appendf(out, "; file size %u", (unsigned)fsize);
        if ((uint32_t)fsize != r->size) xx_buf_appendf(out, " (the data has %llu bytes)", (unsigned long long)r->size);
        xx_buf_append_str(out, ", build id ");
        for (i = 0; i < (int32_t)HL_BUILD_ID_SIZE; ++i) xx_buf_appendf(out, "%02X", (unsigned)r->b[r->pos + (size_t)i]);
        xx_buf_append_char(out, '\n');
        r->pos += HL_BUILD_ID_SIZE;
    }
    m->flags = (uint32_t)ru(r);
    m->nints = rcount(r);
    m->nfloats = rcount(r);
    m->nstrings = rcount(r);
    m->nbytes = m->version >= 5 ? rcount(r) : 0;
    m->ntypes = rcount(r);
    m->nglobals = rcount(r);
    m->nnatives = rcount(r);
    m->nfunctions = rcount(r);
    m->nconstants = m->version >= 4 ? rcount(r) : 0;
    m->entrypoint = ru(r);
    if (r->error) return r->error;
    xx_buf_appendf(out, "; flags 0x%X%s, entrypoint f%d\n", (unsigned)m->flags, (m->flags & 1u) ? " (debug information)" : "", (int)m->entrypoint);
    xx_buf_appendf(out, "; ints %d, floats %d, strings %d, bytes %d, types %d, globals %d, natives %d, functions %d, constants %d\n", (int)m->nints,
                   (int)m->nfloats, (int)m->nstrings, (int)m->nbytes, (int)m->ntypes, (int)m->nglobals, (int)m->nnatives, (int)m->nfunctions,
                   (int)m->nconstants);
    /* ints and floats */
    if ((size_t)m->nints * 4u > r->size - r->pos) return XXBYTE_STATUS_TRUNCATED;
    m->ints_pos = r->pos;
    r->pos += (size_t)m->nints * 4u;
    if ((size_t)m->nfloats * 8u > r->size - r->pos) return XXBYTE_STATUS_TRUNCATED;
    m->floats_pos = r->pos;
    r->pos += (size_t)m->nfloats * 8u;
    if (m->nints) xx_buf_append_str(out, "\nints:\n");
    for (i = 0; i < m->nints; ++i) {
        const uint8_t *p = r->b + m->ints_pos + 4u * (size_t)i;
        xx_buf_appendf(out, "  i%d = %d\n", (int)i, (int)(int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24));
    }
    if (m->nfloats) xx_buf_append_str(out, "\nfloats:\n");
    for (i = 0; i < m->nfloats; ++i) {
        xx_buf_appendf(out, "  d%d = ", (int)i);
        put_double(out, r->b + m->floats_pos + 8u * (size_t)i);
        xx_buf_append_char(out, '\n');
    }
    if (!read_strings(m, m->nstrings, &m->str_pos, &m->str_len)) return r->error;
    if (m->nstrings) xx_buf_append_str(out, "\nstrings:\n");
    for (i = 0; i < m->nstrings; ++i) {
        xx_buf_appendf(out, "  s%d = ", (int)i);
        put_string(m, i, 0);
        xx_buf_append_char(out, '\n');
    }
    if (m->version >= 5) {
        m->bytes_size = r32(r);
        if (r->error) return r->error;
        if (m->bytes_size < 0) return XXBYTE_STATUS_INVALID_INSTRUCTION;
        if ((size_t)m->bytes_size > r->size - r->pos) return XXBYTE_STATUS_TRUNCATED;
        m->bytes_data = r->pos;
        r->pos += (size_t)m->bytes_size;
        m->bytes_pos = (int32_t *)zalloc((size_t)m->nbytes, sizeof(int32_t));
        if (!m->bytes_pos) return XXBYTE_STATUS_OUT_OF_MEMORY;
        for (i = 0; i < m->nbytes; ++i) m->bytes_pos[i] = ru(r);
        if (r->error) return r->error;
        if (m->nbytes) xx_buf_appendf(out, "\nbytes: %d bytes of data\n", (int)m->bytes_size);
        for (i = 0; i < m->nbytes; ++i) {
            int32_t at = m->bytes_pos[i], end = m->bytes_size, k;
            for (k = 0; k < m->nbytes; ++k)
                if (m->bytes_pos[k] > at && m->bytes_pos[k] < end) end = m->bytes_pos[k];
            xx_buf_appendf(out, "  b%d = +%d", (int)i, (int)at);
            if (at <= m->bytes_size) {
                xx_buf_appendf(out, ", %d bytes", (int)(end - at));
                for (k = 0; k < end - at && k < 16; ++k) xx_buf_appendf(out, "%s%02X", k ? " " : ": ", (unsigned)r->b[m->bytes_data + (size_t)(at + k)]);
                if (end - at > 16) xx_buf_append_str(out, " ..");
            } else {
                xx_buf_append_str(out, " (outside the data)");
            }
            xx_buf_append_char(out, '\n');
        }
    }
    if (m->flags & 1u) {
        m->ndebugfiles = rcount(r);
        if (r->error) return r->error;
        if (!read_strings(m, m->ndebugfiles, &m->dbg_pos, &m->dbg_len)) return r->error;
        if (m->ndebugfiles) xx_buf_append_str(out, "\ndebug files:\n");
        for (i = 0; i < m->ndebugfiles; ++i) {
            xx_buf_appendf(out, "  %d ", (int)i);
            put_escaped(out, r->b + m->dbg_pos[i], (size_t)m->dbg_len[i], 0);
            xx_buf_append_char(out, '\n');
        }
    }
    m->type_kind = (uint8_t *)zalloc((size_t)m->ntypes, 1);
    m->type_name = (int32_t *)zalloc((size_t)m->ntypes, sizeof(int32_t));
    m->type_param = (int32_t *)zalloc((size_t)m->ntypes, sizeof(int32_t));
    m->global_type = (int32_t *)zalloc((size_t)m->nglobals, sizeof(int32_t));
    m->native_lib = (int32_t *)zalloc((size_t)m->nnatives, sizeof(int32_t));
    m->native_name = (int32_t *)zalloc((size_t)m->nnatives, sizeof(int32_t));
    m->nfindex = m->nfunctions + m->nnatives;
    m->fn_owner = (int32_t *)zalloc((size_t)m->nfindex, sizeof(int32_t));
    m->fn_member = (int32_t *)zalloc((size_t)m->nfindex, sizeof(int32_t));
    m->fn_native = (int32_t *)zalloc((size_t)m->nfindex, sizeof(int32_t));
    if (!m->type_kind || !m->type_name || !m->type_param || !m->global_type || !m->native_lib || !m->native_name || !m->fn_owner || !m->fn_member ||
        !m->fn_native)
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    for (i = 0; i < m->ntypes; ++i) m->type_name[i] = m->type_param[i] = -1;
    for (i = 0; i < m->nfindex; ++i) m->fn_owner[i] = m->fn_member[i] = m->fn_native[i] = -1;
    /* Names first: a quiet pass over the types (object methods), globals and
     * natives, so that type, register and opcode lines can name them. */
    types_pos = r->pos;
    {
        xx_buf_t scratch;
        xx_buf_init(&scratch);
        m->out = &scratch;
        for (i = 0; i < m->ntypes && !r->error; ++i) read_type(m, i);
        for (i = 0; i < m->nglobals && !r->error; ++i) m->global_type[i] = type_index(m);
        for (i = 0; i < m->nnatives && !r->error; ++i) {
            int32_t lib = string_index(m), name = string_index(m), findex;
            type_index(m);
            findex = ru(r);
            if (r->error) break;
            m->native_lib[i] = lib;
            m->native_name[i] = name;
            if (findex >= 0 && findex < m->nfindex) m->fn_native[findex] = i;
        }
        m->out = out;
        xx_buf_free(&scratch);
        if (r->error) return r->error;
        r->pos = types_pos;
    }
    if (m->ntypes) xx_buf_append_str(out, "\ntypes:\n");
    for (i = 0; i < m->ntypes; ++i)
        if (!read_type(m, i)) return r->error;
    if (m->nglobals) xx_buf_append_str(out, "\nglobals:\n");
    for (i = 0; i < m->nglobals; ++i) {
        m->global_type[i] = type_index(m);
        if (r->error) return r->error;
        xx_buf_appendf(out, "  g%d: t%d ", (int)i, (int)m->global_type[i]);
        put_type(m, m->global_type[i], 0);
        xx_buf_append_char(out, '\n');
    }
    if (m->nnatives) xx_buf_append_str(out, "\nnatives:\n");
    for (i = 0; i < m->nnatives; ++i) {
        int32_t lib = string_index(m), name = string_index(m), nt = type_index(m), findex = ru(r);
        if (r->error) return r->error;
        xx_buf_appendf(out, "  f%d = ", (int)findex);
        put_string(m, lib, 0);
        xx_buf_append_char(out, '@');
        put_string(m, name, 0);
        xx_buf_appendf(out, ": t%d\n", (int)nt);
    }
    if (m->nfunctions) xx_buf_append_str(out, "\nfunctions:\n");
    for (i = 0; i < m->nfunctions; ++i)
        if (!read_function(m, i)) return r->error;
    if (m->nconstants) xx_buf_append_str(out, "\nconstants:\n");
    for (i = 0; i < m->nconstants; ++i) {
        int32_t g = ru(r), n = rcount(r);
        if (r->error) return r->error;
        xx_buf_appendf(out, "  g%d = [", (int)g);
        for (j = 0; j < n; ++j) {
            int32_t f = ru(r);
            if (r->error) return r->error;
            xx_buf_appendf(out, "%s%d", j ? ", " : "", (int)f);
        }
        xx_buf_append_str(out, "]\n");
    }
    if (r->pos != r->size) xx_buf_appendf(out, "\n; %llu bytes after the module\n", (unsigned long long)(r->size - r->pos));
    return XXBYTE_STATUS_OK;
}

xxbyte_status xxbyte_hashlink_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    hl_mod m;
    xxbyte_status st;
    if (size > 0x7FFFFFFFu) return XXBYTE_STATUS_UNSUPPORTED_FORMAT;
    memset(&m, 0, sizeof(m));
    m.r.b = data;
    m.r.size = size;
    m.mode = mode;
    m.listing_flags = listing_flags;
    m.out = out;
    st = list_module(&m);
    free_mod(&m);
    if (st == XXBYTE_STATUS_OK && !xx_buf_ok(out)) st = XXBYTE_STATUS_OUT_OF_MEMORY;
    return st;
}

#endif
