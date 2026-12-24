/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Neko module listing (.n): magic "NEKO", the global, field and code word
 * counts, the globals (1 variable name, 2 function, 3 string, 4 float,
 * 5 debug information), the field names, then the code.
 */

#include "xxbyte_neko_internal.h"

#include "xxbyte/xxbyte_xxfc.h"

#include <xxfclib/memory/xx_memory.h>

#if XXBYTE_USE_NEKO

#define NEKO_PREVIEW 80u

enum { G_VAR = 1, G_FUNCTION = 2, G_STRING = 3, G_FLOAT = 4, G_DEBUG = 5 };

/* Builtins ($name) that compiled code reaches through AccBuiltin. */
static const char *const neko_builtins[] = {
    "print",    "array",     "amake",     "acopy",      "asize",       "asub",     "ablit",     "aconcat",  "string",   "smake",   "ssize",
    "scopy",    "ssub",      "sget",      "sset",       "sget16",      "sset16",   "sget32",    "sset32",   "sgetf",    "ssetf",   "sgetd",
    "ssetd",    "sblit",     "sfind",     "new",        "objget",      "objset",   "objcall",   "objfield", "objremove", "objfields", "hash",
    "fasthash", "field",     "objsetproto", "objgetproto", "int",      "float",    "itof",      "ftoi",     "itod",     "dtoi",    "istrue",
    "isnan",    "isinfinite", "closure",  "apply",      "varargs",     "call",     "iskind",    "hnew",     "hget",     "hset",    "hadd",
    "hremove",  "hresize",   "hkey",      "hcount",     "hiter",       "hmem",     "nargs",     "not",      "typeof",   "compare", "pcompare",
    "excstack", "callstack", "version",   "setresolver", "throw",      "rethrow",  "loader",    "exports",  "tnull",    "tint",    "tfloat",
    "tbool",    "tstring",   "tobject",   "tarray",     "tfunction",   "tabstract", "getkind",  "sethandler", "int32",  "int32_new",
};

typedef struct neko_global {
    uint8_t type;
    size_t pos; /* the name, string or float text */
    uint32_t len;
    uint32_t code; /* function: code position */
    uint32_t nargs;
} neko_global;

typedef struct neko_mod {
    const uint8_t *b;
    size_t size, pos;
    uint32_t nglobals, nfields, codesize;
    neko_global *globals;
    size_t *field_pos;
    uint32_t *field_len;
    int32_t *field_hash;
    int32_t builtin_hash[sizeof(neko_builtins) / sizeof(neko_builtins[0])];
    uint32_t nfiles;
    size_t *file_pos;
    uint32_t *file_len;
    uint32_t *pos_file, *pos_line; /* per code word, or NULL */
    xx_buf_t *out;
} neko_mod;

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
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

/* A zero-terminated string at m->pos. */
static xxbyte_status read_cstring(neko_mod *m, size_t *pos, uint32_t *len)
{
    size_t i = m->pos;
    while (i < m->size && m->b[i]) ++i;
    if (i >= m->size) return XXBYTE_STATUS_TRUNCATED;
    *pos = m->pos;
    *len = (uint32_t)(i - m->pos);
    m->pos = i + 1;
    return XXBYTE_STATUS_OK;
}

static xxbyte_status read_byte(neko_mod *m, uint32_t *v)
{
    if (m->pos >= m->size) return XXBYTE_STATUS_TRUNCATED;
    *v = m->b[m->pos++];
    return XXBYTE_STATUS_OK;
}

/* Debug information: files, then a position for every code word. */
static xxbyte_status read_debug(neko_mod *m)
{
    uint32_t c, c2, i, npos, curfile = 0, curline = 0;
    xxbyte_status st;
    if ((st = read_byte(m, &c)) != XXBYTE_STATUS_OK) return st;
    if (c >= 0x80u) {
        if ((st = read_byte(m, &c2)) != XXBYTE_STATUS_OK) return st;
        m->nfiles = (c & 0x7Fu) << 8 | c2;
    } else {
        m->nfiles = c;
    }
    if (m->nfiles > m->size - m->pos) return XXBYTE_STATUS_TRUNCATED;
    m->file_pos = (size_t *)zalloc(m->nfiles, sizeof(size_t));
    m->file_len = (uint32_t *)zalloc(m->nfiles, sizeof(uint32_t));
    if (!m->file_pos || !m->file_len) return XXBYTE_STATUS_OUT_OF_MEMORY;
    for (i = 0; i < m->nfiles; ++i)
        if ((st = read_cstring(m, &m->file_pos[i], &m->file_len[i])) != XXBYTE_STATUS_OK) return st;
    if (m->size - m->pos < 4) return XXBYTE_STATUS_TRUNCATED;
    npos = le32(m->b + m->pos);
    m->pos += 4;
    if (npos != m->codesize || !m->nfiles) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    m->pos_file = (uint32_t *)zalloc(npos, sizeof(uint32_t));
    m->pos_line = (uint32_t *)zalloc(npos, sizeof(uint32_t));
    if (!m->pos_file || !m->pos_line) return XXBYTE_STATUS_OUT_OF_MEMORY;
    i = 0;
    while (i < npos) {
        if ((st = read_byte(m, &c)) != XXBYTE_STATUS_OK) return st;
        if (c & 1u) {
            c >>= 1;
            if (m->nfiles >= 0x80u) {
                if ((st = read_byte(m, &c2)) != XXBYTE_STATUS_OK) return st;
                c = c << 8 | c2;
            }
            if (c >= m->nfiles) return XXBYTE_STATUS_INVALID_INSTRUCTION;
            curfile = c;
        } else if (c & 2u) {
            uint32_t delta = c >> 6, count = (c >> 2) & 15u;
            if (i + count > npos) return XXBYTE_STATUS_INVALID_INSTRUCTION;
            while (count--) {
                m->pos_file[i] = curfile;
                m->pos_line[i] = curline;
                ++i;
            }
            curline += delta;
        } else if (c & 4u) {
            curline += c >> 3;
            m->pos_file[i] = curfile;
            m->pos_line[i] = curline;
            ++i;
        } else {
            uint32_t b0, b1;
            if ((st = read_byte(m, &b0)) != XXBYTE_STATUS_OK || (st = read_byte(m, &b1)) != XXBYTE_STATUS_OK) return st;
            curline = (c >> 3) | b0 << 5 | b1 << 13;
            m->pos_file[i] = curfile;
            m->pos_line[i] = curline;
            ++i;
        }
    }
    return XXBYTE_STATUS_OK;
}

static void put_global(neko_mod *m, uint32_t g)
{
    const neko_global *x;
    if (g >= m->nglobals) return;
    x = &m->globals[g];
    switch (x->type) {
        case G_VAR:
            xx_buf_append_str(m->out, "var ");
            xx_buf_append(m->out, m->b + x->pos, x->len);
            break;
        case G_FUNCTION: xx_buf_appendf(m->out, "function @%u, %u arguments", (unsigned)x->code, (unsigned)x->nargs); break;
        case G_STRING: put_escaped(m->out, m->b + x->pos, x->len, NEKO_PREVIEW); break;
        case G_FLOAT:
            xx_buf_append_str(m->out, "float ");
            xx_buf_append(m->out, m->b + x->pos, x->len);
            break;
        default: xx_buf_append_str(m->out, "debug information"); break;
    }
}

static int put_hash_name(neko_mod *m, int32_t h, int builtin)
{
    uint32_t i;
    if (builtin) {
        for (i = 0; i < sizeof(neko_builtins) / sizeof(neko_builtins[0]); ++i)
            if (m->builtin_hash[i] == h) {
                xx_buf_appendf(m->out, "$%s", neko_builtins[i]);
                return 1;
            }
    }
    for (i = 0; i < m->nfields; ++i)
        if (m->field_hash[i] == h) {
            if (builtin) xx_buf_append_char(m->out, '$');
            xx_buf_append(m->out, m->b + m->field_pos[i], m->field_len[i]);
            return 1;
        }
    return 0;
}

static void free_mod(neko_mod *m)
{
    xx_mem_free(m->globals);
    xx_mem_free(m->field_pos);
    xx_mem_free(m->field_len);
    xx_mem_free(m->field_hash);
    xx_mem_free(m->file_pos);
    xx_mem_free(m->file_len);
    xx_mem_free(m->pos_file);
    xx_mem_free(m->pos_line);
}

static xxbyte_status list_code(neko_mod *m, uint32_t listing_flags)
{
    xx_buf_t *out = m->out;
    uint32_t word = 0, g;
    size_t pos = m->pos;
    xx_buf_append_str(out, "\ncode:\n");
    while (word < m->codesize) {
        xxbyte_instruction insn;
        xxbyte_status st;
        uint32_t words, k;
        size_t mark;
        for (g = 0; g < m->nglobals; ++g)
            if (m->globals[g].type == G_FUNCTION && m->globals[g].code == word)
                xx_buf_appendf(out, "; function g%u, %u arguments\n", (unsigned)g, (unsigned)m->globals[g].nargs);
        st = xxbyte_decode(XXBYTE_FAMILY_NEKO, XXBYTE_NEKO_MODE_NEKO2, m->b + pos, m->size - pos, pos, &insn);
        if (st != XXBYTE_STATUS_OK) {
            xx_buf_appendf(out, "  @%-5u %08llX  bad opcode byte 0x%02X (%s)\n", (unsigned)word, (unsigned long long)pos, pos < m->size ? (unsigned)m->b[pos] : 0u,
                           xxbyte_status_string(st));
            return st == XXBYTE_STATUS_END_OF_INPUT ? XXBYTE_STATUS_TRUNCATED : st;
        }
        words = 1u + (insn.operand_count ? 1u : 0u) + 2u * insn.table_count;
        if (word + words > m->codesize) return XXBYTE_STATUS_INVALID_INSTRUCTION;
        xx_buf_appendf(out, "  @%-5u", (unsigned)word);
        if (!(listing_flags & XXBYTE_LISTING_NO_ADDRESS)) xx_buf_appendf(out, " %08llX", (unsigned long long)pos);
        if (!(listing_flags & XXBYTE_LISTING_NO_BYTES)) {
            uint32_t j;
            xx_buf_append_str(out, "  ");
            for (j = 0; j < insn.size && j < 5; ++j) xx_buf_appendf(out, "%s%02X", j ? " " : "", (unsigned)insn.code[j]);
            if (insn.size > 5) xx_buf_append_str(out, " ..");
            for (; j < 5; ++j) xx_buf_append_str(out, "   ");
        }
        xx_buf_append_str(out, "  ");
        if (!xxbyte_format_to_buf(&insn, (listing_flags & XXBYTE_LISTING_UPPERCASE) ? XXBYTE_FORMAT_UPPERCASE : 0u, NULL, NULL, out))
            return XXBYTE_STATUS_OUT_OF_MEMORY;
        mark = out->size;
        xx_buf_append_str(out, "  ; ");
        if (insn.operand_count) {
            const xxbyte_operand *op = &insn.operands[0];
            int32_t v = (int32_t)op->value;
            if (op->flags & XXBYTE_NEKO_OPERAND_FLAG_JUMP) xx_buf_appendf(out, "@%lld", (long long)word + v);
            else if (op->type == XXBYTE_OPERAND_INDEX && op->kind == XXBYTE_INDEX_GLOBAL && (uint32_t)v < m->nglobals) put_global(m, (uint32_t)v);
            else if (op->type == XXBYTE_OPERAND_INDEX && (op->kind == XXBYTE_NEKO_INDEX_FIELD || op->kind == XXBYTE_NEKO_INDEX_BUILTIN))
                put_hash_name(m, v, op->kind == XXBYTE_NEKO_INDEX_BUILTIN);
            {
                /* one pass over the table (xxbyte_neko_table_entry per entry would be quadratic) */
                size_t tpos = insn.table_offset;
                for (k = 0; k < insn.table_count; ++k) {
                    uint32_t jop = 0, jw = 0;
                    int jhas = 0;
                    int32_t off = 0;
                    if (tpos > insn.size || xxbyte_neko_read_op(insn.code + tpos, insn.size - tpos, &jop, &jhas, &off, &jw) != XXBYTE_STATUS_OK) break;
                    tpos += 1u + jw;
                    xx_buf_appendf(out, "%s%u: @%lld", k ? ", " : "", (unsigned)k, (long long)word + 2 + 2 * (long long)k + off);
                }
            }
        }
        if (m->pos_file && m->pos_file[word] < m->nfiles) {
            if (out->size > mark + 4) xx_buf_append_str(out, "  ; ");
            xx_buf_append(out, m->b + m->file_pos[m->pos_file[word]], m->file_len[m->pos_file[word]]);
            xx_buf_appendf(out, ":%u", (unsigned)m->pos_line[word]);
        }
        if (out->size == mark + 4 && out->data) {
            out->size = mark;
            out->data[mark] = 0;
        }
        xx_buf_append_char(out, '\n');
        word += words;
        pos += insn.size;
    }
    if (pos != m->size) xx_buf_appendf(out, "\n; %llu bytes after the code\n", (unsigned long long)(m->size - pos));
    return XXBYTE_STATUS_OK;
}

static xxbyte_status list_module(neko_mod *m, uint32_t listing_flags)
{
    xx_buf_t *out = m->out;
    uint32_t i;
    size_t code_pos;
    xxbyte_status st;
    if (m->size < 4 || memcmp(m->b, "NEKO", 4) != 0) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    if (m->size < 16) return XXBYTE_STATUS_TRUNCATED;
    m->nglobals = le32(m->b + 4);
    m->nfields = le32(m->b + 8);
    m->codesize = le32(m->b + 12);
    m->pos = 16;
    if (m->nglobals > 0xFFFFu || m->nfields > 0xFFFFu || m->codesize > 0xFFFFFFu) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    xx_buf_appendf(out, "; Neko module: %u globals, %u fields, %u code words\n", (unsigned)m->nglobals, (unsigned)m->nfields, (unsigned)m->codesize);
    if (m->nglobals > m->size - m->pos || m->nfields > m->size - m->pos) return XXBYTE_STATUS_TRUNCATED;
    m->globals = (neko_global *)zalloc(m->nglobals, sizeof(neko_global));
    m->field_pos = (size_t *)zalloc(m->nfields, sizeof(size_t));
    m->field_len = (uint32_t *)zalloc(m->nfields, sizeof(uint32_t));
    m->field_hash = (int32_t *)zalloc(m->nfields, sizeof(int32_t));
    if (!m->globals || !m->field_pos || !m->field_len || !m->field_hash) return XXBYTE_STATUS_OUT_OF_MEMORY;
    for (i = 0; i < sizeof(neko_builtins) / sizeof(neko_builtins[0]); ++i) m->builtin_hash[i] = xxbyte_neko_hash(neko_builtins[i]);
    for (i = 0; i < m->nglobals; ++i) {
        neko_global *g = &m->globals[i];
        uint32_t t;
        if ((st = read_byte(m, &t)) != XXBYTE_STATUS_OK) return st;
        g->type = (uint8_t)t;
        switch (t) {
            case G_VAR:
            case G_FLOAT:
                if ((st = read_cstring(m, &g->pos, &g->len)) != XXBYTE_STATUS_OK) return st;
                break;
            case G_FUNCTION: {
                uint32_t v;
                if (m->size - m->pos < 4) return XXBYTE_STATUS_TRUNCATED;
                v = le32(m->b + m->pos);
                m->pos += 4;
                g->code = v & 0xFFFFFFu;
                g->nargs = v >> 24;
                if (g->code >= m->codesize) return XXBYTE_STATUS_INVALID_INSTRUCTION;
                break;
            }
            case G_STRING: {
                uint32_t n;
                if (m->size - m->pos < 2) return XXBYTE_STATUS_TRUNCATED;
                n = (uint32_t)m->b[m->pos] | (uint32_t)m->b[m->pos + 1] << 8;
                m->pos += 2;
                if (n > m->size - m->pos) return XXBYTE_STATUS_TRUNCATED;
                g->pos = m->pos;
                g->len = n;
                m->pos += n;
                break;
            }
            case G_DEBUG:
                if (m->pos_file) return XXBYTE_STATUS_INVALID_INSTRUCTION;
                if ((st = read_debug(m)) != XXBYTE_STATUS_OK) return st;
                break;
            default: return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
    }
    for (i = 0; i < m->nfields; ++i) {
        if ((st = read_cstring(m, &m->field_pos[i], &m->field_len[i])) != XXBYTE_STATUS_OK) return st;
        {
            /* xxbyte_neko_hash over the stored bytes (a name may hold a NUL-free tail of any length) */
            uint32_t acc = 0, k;
            for (k = 0; k < m->field_len[i]; ++k) {
                acc = acc * 223u + m->b[m->field_pos[i] + k];
                acc = (uint32_t)((int32_t)(acc << 1) >> 1);
            }
            m->field_hash[i] = (int32_t)acc;
        }
    }
    code_pos = m->pos;
    if (m->nglobals) xx_buf_append_str(out, "\nglobals:\n");
    for (i = 0; i < m->nglobals; ++i) {
        xx_buf_appendf(out, "  g%u = ", (unsigned)i);
        if (m->globals[i].type == G_DEBUG) {
            uint32_t f;
            xx_buf_appendf(out, "debug information, %u files:", (unsigned)m->nfiles);
            for (f = 0; f < m->nfiles; ++f) {
                xx_buf_append_char(out, ' ');
                put_escaped(out, m->b + m->file_pos[f], m->file_len[f], 0);
            }
        } else if (m->globals[i].type == G_STRING) {
            xx_buf_append_str(out, "string ");
            put_escaped(out, m->b + m->globals[i].pos, m->globals[i].len, 0);
        } else {
            put_global(m, i);
        }
        xx_buf_append_char(out, '\n');
    }
    if (m->nfields) xx_buf_append_str(out, "\nfields:\n");
    for (i = 0; i < m->nfields; ++i) {
        xx_buf_appendf(out, "  %d ", (int)m->field_hash[i]);
        put_escaped(out, m->b + m->field_pos[i], m->field_len[i], 0);
        xx_buf_append_char(out, '\n');
    }
    m->pos = code_pos;
    return list_code(m, listing_flags);
}

xxbyte_status xxbyte_neko_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    neko_mod m;
    xxbyte_status st;
    (void)mode;
    memset(&m, 0, sizeof(m));
    m.b = data;
    m.size = size;
    m.out = out;
    st = list_module(&m, listing_flags);
    free_mod(&m);
    if (st == XXBYTE_STATUS_OK && !xx_buf_ok(out)) st = XXBYTE_STATUS_OUT_OF_MEMORY;
    return st;
}

#endif
