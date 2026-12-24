/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * FAS and VLX listing (see xxbyte_fas.h). Spec-only reconstruction: the
 * container layout, the vars-table heuristic and the triage tags are this
 * library's own reading of the public descriptions of the format.
 */

#include "xxbyte_fas_internal.h"

#include "xxbyte/xxbyte_xxfc.h"

#include <xxfclib/memory/xx_memory.h>

#include <string.h>

#if XXBYTE_USE_FAS

#define FAS_PREVIEW 80u
#define FAS_MAX_RECORDS 100000u
#define FAS_MAX_TAGS 64u

enum { LIT_NIL, LIT_T, LIT_INT, LIT_REAL, LIT_STR, LIT_SYM };

typedef struct fas_lit {
    uint8_t kind;
    int64_t ival;
    uint64_t bits;
    const uint8_t *text;
    size_t len;
} fas_lit;

typedef struct fas_list {
    xx_buf_t *out;
    uint32_t flags;
    size_t base; /* file offset of the FAS data (inside a VLX) */
    const xxbyte_fas_info *info;
    uint8_t *code[2]; /* decrypted function and resource streams */
    fas_lit *lits;
    size_t nlits, caplits;
    size_t *entries; /* function starts in the function stream */
    uint32_t *entry_names; /* vars index of the defun, or UINT32_MAX */
    size_t nentries, capentries;
    const char *tag_seen[FAS_MAX_TAGS];
    const uint8_t *tag_text[FAS_MAX_TAGS];
    size_t tag_len[FAS_MAX_TAGS];
    size_t ntags;
    int oom;
} fas_list;

/* ---- triage tags ---- */

typedef struct fas_tag {
    const char *name;
    const char *tag;
    uint8_t prefix;
} fas_tag;

/* AutoLISP functions (symbol names, case-insensitive) worth a look. */
static const fas_tag fas_symbol_tags[] = {
    {"startapp", "exec", 0},
    {"command", "exec", 0},
    {"command-s", "exec", 0},
    {"vl-cmdf", "exec", 0},
    {"vla-sendcommand", "exec", 0},
    {"load", "load", 0},
    {"autoload", "load", 0},
    {"vl-load-all", "load", 0},
    {"vl-load-com", "com", 0},
    {"open", "file", 0},
    {"write-line", "file", 0},
    {"write-char", "file", 0},
    {"findfile", "file", 0},
    {"vl-mkdir", "file", 0},
    {"vl-directory-files", "file", 0},
    {"vl-file-", "file", 1},
    {"vl-registry-", "registry", 1},
    {"setenv", "registry", 0},
    {"getenv", "registry", 0},
    {"setcfg", "registry", 0},
    {"vlax-create-object", "com", 0},
    {"vlax-get-or-create-object", "com", 0},
    {"vlax-get-object", "com", 0},
    {"vlax-invoke-method", "com", 0},
    {"vlax-invoke", "com", 0},
    {"vlax-put-property", "com", 0},
    {"vlax-import-type-library", "com", 0},
    {"vlr-", "reactor", 1},
};

/* Substrings of string literals (case-insensitive). */
static const fas_tag fas_string_tags[] = {
    {"acad.lsp", "startup", 0},
    {"acaddoc.lsp", "startup", 0},
    {"acad.fas", "startup", 0},
    {"acaddoc.fas", "startup", 0},
    {"acad.vlx", "startup", 0},
    {"acaddoc.vlx", "startup", 0},
    {".mnl", "startup", 0},
    {"acadapp", "startup", 0},
    {"http://", "net", 0},
    {"https://", "net", 0},
    {"ftp://", "net", 0},
    {"xmlhttp", "net", 0},
    {"wscript", "com", 0},
    {"scripting.filesystemobject", "com", 0},
    {"shell.application", "com", 0},
    {".exe", "exec", 0},
    {".bat", "exec", 0},
    {".vbs", "exec", 0},
    {"cmd.exe", "exec", 0},
};

static int lower(int c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static int name_matches(const uint8_t *s, size_t n, const fas_tag *t)
{
    size_t k = strlen(t->name), i;
    if (t->prefix ? n < k : n != k) return 0;
    for (i = 0; i < k; ++i)
        if (lower(s[i]) != t->name[i]) return 0;
    return 1;
}

static const char *symbol_tag(const uint8_t *s, size_t n)
{
    size_t i;
    for (i = 0; i < sizeof(fas_symbol_tags) / sizeof(fas_symbol_tags[0]); ++i)
        if (name_matches(s, n, &fas_symbol_tags[i])) return fas_symbol_tags[i].tag;
    return NULL;
}

static const char *string_tag(const uint8_t *s, size_t n)
{
    size_t i, j, k;
    for (i = 0; i < sizeof(fas_string_tags) / sizeof(fas_string_tags[0]); ++i) {
        const char *w = fas_string_tags[i].name;
        size_t m = strlen(w);
        if (n < m) continue;
        for (j = 0; j + m <= n; ++j) {
            for (k = 0; k < m && lower(s[j + k]) == w[k]; ++k) {
            }
            if (k == m) return fas_string_tags[i].tag;
        }
    }
    return NULL;
}

static const char *lit_tag(const fas_lit *l)
{
    if (l->kind == LIT_SYM) return symbol_tag(l->text, l->len);
    if (l->kind == LIT_STR) return string_tag(l->text, l->len);
    return NULL;
}

static void note_tag(fas_list *m, const fas_lit *l, const char *tag)
{
    size_t i;
    for (i = 0; i < m->ntags; ++i)
        if (m->tag_len[i] == l->len && memcmp(m->tag_text[i], l->text, l->len) == 0 && strcmp(m->tag_seen[i], tag) == 0) return;
    if (m->ntags == FAS_MAX_TAGS) return;
    m->tag_seen[m->ntags] = tag;
    m->tag_text[m->ntags] = l->text;
    m->tag_len[m->ntags] = l->len;
    ++m->ntags;
}

/* ---- helpers ---- */

static uint32_t le16(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8;
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put_preview(xx_buf_t *out, const uint8_t *s, size_t n)
{
    xxbyte_fas_put_string(out, s, n > FAS_PREVIEW ? FAS_PREVIEW : n);
    if (n > FAS_PREVIEW) xx_buf_append_str(out, "...");
}

static void put_lit(fas_list *m, const fas_lit *l)
{
    xx_buf_t *out = m->out;
    switch (l->kind) {
        case LIT_NIL: xx_buf_append_str(out, "nil"); break;
        case LIT_T: xx_buf_append_str(out, "T"); break;
        case LIT_INT: xx_buf_appendf(out, "%lld", (long long)l->ival); break;
        case LIT_REAL: {
            double d;
            xxbyte_fmt fmt;
            memset(&fmt, 0, sizeof(fmt));
            fmt.out = out;
            memcpy(&d, &l->bits, sizeof(d));
            xx_buf_append_str(out, "real ");
            if ((l->bits & UINT64_C(0x7FF0000000000000)) == UINT64_C(0x7FF0000000000000) && (l->bits & UINT64_C(0x000FFFFFFFFFFFFF)))
                xx_buf_appendf(out, "nan:0x%016llX", (unsigned long long)l->bits);
            else
                xxbyte_fmt_double(&fmt, d);
            break;
        }
        case LIT_STR: put_preview(out, l->text, l->len); break;
        default:
            xx_buf_append_str(out, "symbol ");
            put_preview(out, l->text, l->len);
            break;
    }
    {
        const char *tag = lit_tag(l);
        if (tag) {
            xx_buf_appendf(out, " [%s]", tag);
            note_tag(m, l, tag);
        }
    }
}

static int add_lit(fas_list *m, const fas_lit *l)
{
    if (m->nlits == m->caplits) {
        size_t cap = m->caplits ? m->caplits * 2 : 64;
        fas_lit *p = (fas_lit *)xx_mem_realloc(m->lits, cap * sizeof(*p));
        if (!p) return 0;
        m->lits = p;
        m->caplits = cap;
    }
    m->lits[m->nlits++] = *l;
    return 1;
}

static int add_entry(fas_list *m, size_t pos, uint32_t name)
{
    size_t i;
    for (i = 0; i < m->nentries; ++i)
        if (m->entries[i] == pos) {
            if (m->entry_names[i] == UINT32_MAX) m->entry_names[i] = name;
            return 1;
        }
    if (m->nentries == m->capentries) {
        size_t cap = m->capentries ? m->capentries * 2 : 32;
        size_t *p = (size_t *)xx_mem_realloc(m->entries, cap * sizeof(*p));
        uint32_t *q;
        if (!p) return 0;
        m->entries = p;
        q = (uint32_t *)xx_mem_realloc(m->entry_names, cap * sizeof(*q));
        if (!q) return 0;
        m->entry_names = q;
        m->capentries = cap;
    }
    m->entries[m->nentries] = pos;
    m->entry_names[m->nentries] = name;
    ++m->nentries;
    return 1;
}

/* A literal pushed by insn, or 0. */
static int literal_of(const xxbyte_instruction *insn, fas_lit *l)
{
    memset(l, 0, sizeof(*l));
    switch (insn->opcode) {
        case 0x01: l->kind = LIT_NIL; return 1;
        case 0x02: l->kind = LIT_T; return 1;
        case 0x32:
        case 0x33:
            l->kind = LIT_INT;
            l->ival = insn->operands[0].value;
            return 1;
        case 0x3B:
            l->kind = LIT_REAL;
            l->bits = (uint64_t)insn->operands[0].value;
            return 1;
        case 0x55:
        case 0x56:
            l->kind = insn->opcode == 0x55 ? LIT_STR : LIT_SYM;
            l->text = insn->code + insn->operands[0].value;
            l->len = insn->operands[0].size;
            return 1;
        default: return 0;
    }
}

/* ---- streams ---- */

/* Pass 1 over a stream: literals (resource stream) or function starts. */
static void scan(fas_list *m, int which)
{
    const xxbyte_fas_stream *st = which ? &m->info->resource_stream : &m->info->function_stream;
    const uint8_t *c = m->code[which];
    size_t pos = 0;
    while (pos < st->size && !m->oom) {
        xxbyte_instruction insn;
        if (xxbyte_decode(XXBYTE_FAMILY_FAS, XXBYTE_FAS_MODE_FAS, c + pos, st->size - pos, pos, &insn) != XXBYTE_STATUS_OK) {
            ++pos;
            continue;
        }
        if (which) {
            fas_lit l;
            if (literal_of(&insn, &l) && !add_lit(m, &l)) m->oom = 1;
        } else if (insn.opcode == 0x14) {
            if (!add_entry(m, pos, UINT32_MAX)) m->oom = 1;
        } else if (insn.opcode == 0x3A && (uint64_t)insn.operands[1].value < st->size) {
            if (!add_entry(m, (size_t)insn.operands[1].value, (uint32_t)insn.operands[0].value)) m->oom = 1;
        }
        pos += insn.size;
    }
}

static void put_var(fas_list *m, uint64_t v)
{
    if (v < m->nlits) {
        xx_buf_appendf(m->out, "v%llu = ", (unsigned long long)v);
        put_lit(m, &m->lits[v]);
    }
}

static void put_function_heading(fas_list *m, size_t pos)
{
    size_t i;
    for (i = 0; i < m->nentries; ++i) {
        if (m->entries[i] != pos) continue;
        xx_buf_appendf(m->out, "\n; function at +%04llX", (unsigned long long)pos);
        if (m->entry_names[i] != UINT32_MAX) {
            xx_buf_appendf(m->out, " (defun v%u", (unsigned)m->entry_names[i]);
            if (m->entry_names[i] < m->nlits) {
                xx_buf_append_char(m->out, ' ');
                put_lit(m, &m->lits[m->entry_names[i]]);
            }
            xx_buf_append_char(m->out, ')');
        }
        xx_buf_append_char(m->out, '\n');
        return;
    }
}

static void put_prefix(fas_list *m, size_t pos, size_t file_offset, const uint8_t *bytes, size_t n)
{
    xx_buf_t *out = m->out;
    xx_buf_appendf(out, "  +%04llX", (unsigned long long)pos);
    if (!(m->flags & XXBYTE_LISTING_NO_ADDRESS)) xx_buf_appendf(out, " %08llX", (unsigned long long)file_offset);
    if (!(m->flags & XXBYTE_LISTING_NO_BYTES)) {
        size_t j;
        xx_buf_append_str(out, "  ");
        /* six bytes, or five and ".." (17 columns) */
        for (j = 0; j < n && j < (n > 6 ? 5u : 6u); ++j) xx_buf_appendf(out, "%s%02X", j ? " " : "", (unsigned)bytes[j]);
        if (n > 6) xx_buf_append_str(out, " ..");
        else
            for (; j < 6; ++j) xx_buf_append_str(out, "   ");
    }
    xx_buf_append_str(out, "  ");
}

static xxbyte_status list_stream(fas_list *m, int which)
{
    const xxbyte_fas_stream *st = which ? &m->info->resource_stream : &m->info->function_stream;
    const uint8_t *c = m->code[which];
    xx_buf_t *out = m->out;
    size_t pos = 0, lit = 0, bad = 0;
    xx_buf_appendf(out, "\n%s stream:\n", which ? "resource" : "function");
    while (pos < st->size) {
        xxbyte_instruction insn;
        size_t mark;
        uint32_t i;
        if (!which) put_function_heading(m, pos);
        if (xxbyte_decode(XXBYTE_FAMILY_FAS, XXBYTE_FAS_MODE_FAS, c + pos, st->size - pos, pos, &insn) != XXBYTE_STATUS_OK) {
            put_prefix(m, pos, m->base + st->data_offset + pos, c + pos, 1);
            xx_buf_appendf(out, "db 0x%02X\n", (unsigned)c[pos]);
            ++pos;
            ++bad;
            continue;
        }
        put_prefix(m, pos, m->base + st->data_offset + pos, c + pos, insn.size);
        if (!xxbyte_format_to_buf(&insn, (m->flags & XXBYTE_LISTING_UPPERCASE) ? XXBYTE_FORMAT_UPPERCASE : 0u, NULL, NULL, out)) return XXBYTE_STATUS_OUT_OF_MEMORY;
        mark = out->size;
        xx_buf_append_str(out, "  ; ");
        if (which) {
            fas_lit l;
            if (literal_of(&insn, &l)) xx_buf_appendf(out, "-> v%llu", (unsigned long long)lit++);
        } else {
            /* control flow first: "call", "return", "jump", "branch"; the
             * operand notes follow it after a blank, each other after ", " */
            size_t flow_end = mark + 4;
            if (insn.group & XXBYTE_GROUP_CALL) xx_buf_append_str(out, "call");
            else if (insn.group & XXBYTE_GROUP_RETURN) xx_buf_append_str(out, "return");
            else if (insn.group & XXBYTE_GROUP_JUMP) xx_buf_append_str(out, "jump");
            else if (insn.group & XXBYTE_GROUP_CONDITIONAL) xx_buf_append_str(out, "branch");
            flow_end = out->size;
#define FAS_SEP() xx_buf_append_str(out, out->size == flow_end ? (flow_end > mark + 4 ? " " : "") : ", ")
            for (i = 0; i < insn.operand_count; ++i) {
                const xxbyte_operand *o = &insn.operands[i];
                if (o->type == XXBYTE_OPERAND_INDEX && o->kind == XXBYTE_FAS_INDEX_VAR && (uint64_t)o->value < m->nlits) {
                    FAS_SEP();
                    put_var(m, (uint64_t)o->value);
                } else if (o->type == XXBYTE_OPERAND_BRANCH) {
                    FAS_SEP();
                    if (o->value < 0) xx_buf_appendf(out, "-> -%04llX", (unsigned long long)-o->value);
                    else xx_buf_appendf(out, "-> +%04llX", (unsigned long long)o->value);
                    if (o->value < 0 || (uint64_t)o->value > st->size) xx_buf_append_str(out, " (outside the stream)");
                } else if (o->type == XXBYTE_OPERAND_BYTES) {
                    fas_lit l;
                    const char *tag;
                    literal_of(&insn, &l);
                    tag = lit_tag(&l);
                    if (tag) {
                        FAS_SEP();
                        xx_buf_appendf(out, "[%s]", tag);
                        note_tag(m, &l, tag);
                    }
                }
            }
#undef FAS_SEP
        }
        if (out->size == mark + 4 && out->data) {
            out->size = mark;
            out->data[mark] = 0;
        }
        xx_buf_append_char(out, '\n');
        pos += insn.size;
    }
    if (bad) xx_buf_appendf(out, "; %llu bytes did not decode\n", (unsigned long long)bad);
    return XXBYTE_STATUS_OK;
}

static void put_stream_info(fas_list *m, const char *what, const xxbyte_fas_stream *st, const uint8_t *data)
{
    xx_buf_appendf(m->out, "; %s stream: offset 0x%llX, %llu bytes, %u vars", what, (unsigned long long)(m->base + st->data_offset), (unsigned long long)st->size,
                   (unsigned)st->vars);
    if (m->info->version == 4) {
        if (st->key_size >= 2) {
            xx_buf_appendf(m->out, ", encrypted, key %llu bytes ", (unsigned long long)st->key_size);
            xxbyte_fas_put_string(m->out, data + st->key_offset, st->key_size);
        } else {
            xx_buf_appendf(m->out, ", key %llu bytes (plain)", (unsigned long long)st->key_size);
        }
    }
    xx_buf_append_char(m->out, '\n');
}

static xxbyte_status list_fas(const uint8_t *data, size_t size, size_t base, uint32_t flags, xx_buf_t *out)
{
    xxbyte_fas_info info;
    fas_list m;
    xxbyte_status st = xxbyte_fas_parse(data, size, &info);
    size_t i;
    int k;
    if (st != XXBYTE_STATUS_OK) return st;
    memset(&m, 0, sizeof(m));
    m.out = out;
    m.flags = flags;
    m.base = base;
    m.info = &info;
    for (k = 0; k < 2; ++k) {
        const xxbyte_fas_stream *s = k ? &info.resource_stream : &info.function_stream;
        m.code[k] = (uint8_t *)xx_mem_alloc(s->size ? s->size : 1u);
        if (!m.code[k]) {
            st = XXBYTE_STATUS_OUT_OF_MEMORY;
            goto done;
        }
        if (s->size) memcpy(m.code[k], data + s->data_offset, s->size);
        if (info.version == 4) xxbyte_fas_crypt(m.code[k], s->size, data + s->key_offset, s->key_size);
    }
    xx_buf_appendf(out, "; AutoLISP FAS%u file (spec-only reconstruction; vars names are heuristic)\n; header ", (unsigned)info.version);
    {
        size_t e = info.header_end - 1;
        while (e > info.magic_offset && (data[e - 1] == '\r' || data[e - 1] == '\n')) --e;
        xxbyte_fas_put_string(out, data + info.magic_offset, e - info.magic_offset);
    }
    xx_buf_append_char(out, '\n');
    put_stream_info(&m, "function", &info.function_stream, data);
    put_stream_info(&m, "resource", &info.resource_stream, data);
    scan(&m, 1);
    scan(&m, 0);
    if (m.oom) {
        st = XXBYTE_STATUS_OUT_OF_MEMORY;
        goto done;
    }
    if ((st = list_stream(&m, 1)) != XXBYTE_STATUS_OK) goto done;
    xx_buf_appendf(out, "\nvars (the resource stream's literals in order, %llu; the header says %u):\n", (unsigned long long)m.nlits, (unsigned)info.resource_stream.vars);
    for (i = 0; i < m.nlits; ++i) {
        xx_buf_append_str(out, "  ");
        put_var(&m, i);
        xx_buf_append_char(out, '\n');
    }
    if ((st = list_stream(&m, 0)) != XXBYTE_STATUS_OK) goto done;
    xx_buf_appendf(out, "\n; trailer: %llu bytes", (unsigned long long)(size - info.trailer_offset));
    if (size > info.trailer_offset) {
        xx_buf_append_char(out, ' ');
        put_preview(out, data + info.trailer_offset, size - info.trailer_offset);
    }
    xx_buf_append_char(out, '\n');
    if (m.ntags) {
        xx_buf_append_str(out, "\ntriage:\n");
        for (i = 0; i < m.ntags; ++i) {
            xx_buf_appendf(out, "  [%s] ", m.tag_seen[i]);
            put_preview(out, m.tag_text[i], m.tag_len[i]);
            xx_buf_append_char(out, '\n');
        }
    }
done:
    xx_mem_free(m.code[0]);
    xx_mem_free(m.code[1]);
    xx_mem_free(m.lits);
    xx_mem_free(m.entries);
    xx_mem_free(m.entry_names);
    return st;
}

/* ---- VLX ---- */

static const char *vlx_type_name(uint32_t type)
{
    /* reconstruction, confidence low; FAS data is found by content */
    switch (type) {
        case 0x0532u: return "fas";
        case 0x04D0u: return "lsp";
        case 0x0537u: return "dcl";
        case 0x053Cu: return "txt";
        default: return NULL;
    }
}

static int looks_like_fas(const uint8_t *d, size_t n)
{
    size_t p = 0;
    while (p < n && p < 64 && (d[p] == ' ' || d[p] == '\t' || d[p] == '\r' || d[p] == '\n')) ++p;
    return n - p >= 9 && memcmp(d + p, "FAS", 3) == 0 && d[p + 3] >= '2' && d[p + 3] <= '4' && memcmp(d + p + 4, "-FILE", 5) == 0;
}

static xxbyte_status list_vlx(const uint8_t *data, size_t size, uint32_t flags, xx_buf_t *out)
{
    size_t pos = 12, end = size;
    uint32_t total, count = 0;
    xxbyte_status result = XXBYTE_STATUS_OK;
    if (size < 12) return XXBYTE_STATUS_TRUNCATED;
    total = le32(data + 8);
    xx_buf_appendf(out, "; VLX file (VRTLIB-1, spec-only reconstruction): %llu bytes, size field %u\n", (unsigned long long)size, (unsigned)total);
    if (total >= 12 && total < size) end = total;
    else if (total > size) xx_buf_append_str(out, "; the size field is past the end of the file\n");
    while (pos < end) {
        uint32_t rec, type, nlen;
        size_t dsize, doff;
        if (end - pos < 4) {
            xx_buf_appendf(out, "; %llu stray bytes at 0x%llX\n", (unsigned long long)(end - pos), (unsigned long long)pos);
            break;
        }
        rec = le32(data + pos);
        if (rec == 0) {
            xx_buf_appendf(out, "; end record at 0x%llX\n", (unsigned long long)pos);
            break;
        }
        if (rec < 7 || rec > end - pos) return XXBYTE_STATUS_TRUNCATED;
        type = le16(data + pos + 4);
        nlen = data[pos + 6];
        if (nlen > rec - 7) return XXBYTE_STATUS_INVALID_INSTRUCTION;
        doff = pos + 7 + nlen;
        dsize = rec - 7 - nlen;
        if (++count > FAS_MAX_RECORDS) return XXBYTE_STATUS_LIMIT_REACHED;
        xx_buf_appendf(out, "\n; record %u at 0x%llX: type 0x%04X", (unsigned)(count - 1), (unsigned long long)pos, (unsigned)type);
        if (vlx_type_name(type)) xx_buf_appendf(out, " (%s)", vlx_type_name(type));
        xx_buf_append_str(out, ", name ");
        xxbyte_fas_put_string(out, data + pos + 7, nlen);
        xx_buf_appendf(out, ", %llu bytes at 0x%llX\n", (unsigned long long)dsize, (unsigned long long)doff);
        if (looks_like_fas(data + doff, dsize)) {
            xxbyte_status st = list_fas(data + doff, dsize, doff, flags, out);
            if (st == XXBYTE_STATUS_OUT_OF_MEMORY) return st;
            if (st != XXBYTE_STATUS_OK) {
                xx_buf_appendf(out, "; FAS module not listed: %s\n", xxbyte_status_string(st));
                if (result == XXBYTE_STATUS_OK) result = st;
            }
        } else {
            xx_buf_append_str(out, "; data ");
            put_preview(out, data + doff, dsize);
            xx_buf_append_char(out, '\n');
        }
        pos += rec;
        pos = (pos + 3u) & ~(size_t)3u;
    }
    return result;
}

xxbyte_status xxbyte_fas_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    (void)mode;
    if (size >= 8 && memcmp(data, "VRTLIB-1", 8) == 0) return list_vlx(data, size, listing_flags, out);
    return list_fas(data, size, 0, listing_flags, out);
}

#endif
