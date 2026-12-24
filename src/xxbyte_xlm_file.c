/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Excel 4.0 macro listing of a BIFF8 workbook ([MS-XLS] 2.1, 2.4): the
 * "Workbook" stream of an OLE compound file, its sheets (BoundSheet8),
 * defined names (Lbl), the XTI table (ExternSheet), and the FORMULA cells of
 * every macro sheet.
 */

#include "xxbyte_xlm_internal.h"

#include "xxbyte/xxbyte_xxfc.h"

#include <xxfclib/memory/xx_memory.h>

#if XXBYTE_USE_XLM

#include "xxbyte_cfb.inc"

#define XLM_MAX_SHEETS 4096u
#define XLM_MAX_NAMES 65536u
#define XLM_MAX_XTI 65536u

enum {
    REC_FORMULA = 0x0006,
    REC_EOF = 0x000A,
    REC_EXTERNSHEET = 0x0017,
    REC_LBL = 0x0018,
    REC_FILEPASS = 0x002F,
    REC_CONTINUE = 0x003C,
    REC_BOUNDSHEET = 0x0085,
    REC_BOF = 0x0809
};

typedef struct xlm_sheet {
    char *name;
    uint32_t offset; /* lbPlyPos: stream offset of the sheet's BOF */
    uint8_t state;   /* 0 visible, 1 hidden, 2 very hidden */
    uint8_t type;    /* 0 worksheet or dialog, 1 macro sheet, 2 chart, 6 VB module */
} xlm_sheet;

typedef struct xlm_book {
    const uint8_t *s;
    size_t size;
    xlm_sheet *sheets;
    uint32_t sheet_count;
    char **names; /* by index - 1 */
    uint32_t name_count;
    const char **xti_sheet; /* sheet name of each XTI */
    uint32_t xti_count;
    xxbyte_xlm_names lookup;
} xlm_book;

static const char *const xlm_builtin_names[] = {"Consolidate_Area", "Auto_Open",  "Auto_Close",      "Extract",         "Database",
                                                "Criteria",         "Print_Area", "Print_Titles",    "Recorder",        "Data_Form",
                                                "Auto_Activate",    "Auto_Deactivate", "Sheet_Title", "_FilterDatabase"};

/* UTF-8 copy of count characters (8-bit Latin-1 or UTF-16LE). */
static char *xlm_text(const uint8_t *p, size_t avail, uint32_t count, int utf16, size_t *used)
{
    xx_buf_t b;
    uint32_t i, step = utf16 ? 2u : 1u;
    char *out;
    xx_buf_init(&b);
    for (i = 0; i < count && (size_t)(i + 1) * step <= avail; ++i) {
        uint32_t c = utf16 ? le16(p + i * 2u) : p[i];
        if (c < 0x20u) xx_buf_appendf(&b, "\\x%02X", (unsigned)c);
        else if (c < 0x80u) xx_buf_append_char(&b, (char)c);
        else if (c < 0x800u) {
            xx_buf_append_char(&b, (char)(0xC0u | (c >> 6)));
            xx_buf_append_char(&b, (char)(0x80u | (c & 0x3Fu)));
        } else {
            xx_buf_append_char(&b, (char)(0xE0u | (c >> 12)));
            xx_buf_append_char(&b, (char)(0x80u | ((c >> 6) & 0x3Fu)));
            xx_buf_append_char(&b, (char)(0x80u | (c & 0x3Fu)));
        }
    }
    if (used) *used = (size_t)i * step;
    xx_buf_append_char(&b, 0);
    if (!xx_buf_ok(&b)) {
        xx_buf_free(&b);
        return NULL;
    }
    out = xx_buf_detach(&b, NULL);
    return out;
}

/* Record at pos: type, data and its size (CONTINUE records appended into
 * *joined when the caller wants them). Returns 0 at the end. */
static int xlm_record(const xlm_book *bk, size_t pos, uint32_t *type, const uint8_t **data, uint32_t *len)
{
    if (pos + 4 > bk->size) return 0;
    *type = le16(bk->s + pos);
    *len = le16(bk->s + pos + 2);
    if (pos + 4 + *len > bk->size) return 0;
    *data = bk->s + pos + 4;
    return 1;
}

/* A record's data with the CONTINUE records that follow it. */
static uint8_t *xlm_joined(const xlm_book *bk, size_t pos, uint32_t *len, size_t *next)
{
    uint32_t type, n;
    const uint8_t *d;
    xx_buf_t b;
    xx_buf_init(&b);
    if (!xlm_record(bk, pos, &type, &d, &n)) return NULL;
    xx_buf_append(&b, d, n);
    pos += 4u + n;
    while (xlm_record(bk, pos, &type, &d, &n) && type == REC_CONTINUE && b.size < CFB_MAX_STREAM) {
        xx_buf_append(&b, d, n);
        pos += 4u + n;
    }
    *next = pos;
    *len = (uint32_t)b.size;
    xx_buf_append_char(&b, 0);
    if (!xx_buf_ok(&b)) {
        xx_buf_free(&b);
        return NULL;
    }
    return (uint8_t *)xx_buf_detach(&b, NULL);
}

static void xlm_book_free(xlm_book *bk)
{
    uint32_t i;
    for (i = 0; i < bk->sheet_count; ++i) xx_mem_free(bk->sheets[i].name);
    for (i = 0; i < bk->name_count; ++i) xx_mem_free(bk->names[i]);
    xx_mem_free(bk->sheets);
    xx_mem_free(bk->names);
    xx_mem_free((void *)bk->xti_sheet);
}

static size_t xlm_resolver(void *context, const xxbyte_instruction *insn, uint32_t index, char *buffer, size_t buffer_size)
{
    const xlm_book *bk = (const xlm_book *)context;
    const xxbyte_operand *op = &insn->operands[index];
    const char *text = NULL;
    size_t n;
    if (op->type != XXBYTE_OPERAND_INDEX) return 0;
    if (op->kind == XXBYTE_XLM_INDEX_NAME && op->value >= 1 && (uint64_t)op->value <= bk->name_count) text = bk->names[op->value - 1];
    else if (op->kind == XXBYTE_XLM_INDEX_EXTERN_SHEET && (uint64_t)op->value < bk->xti_count) text = bk->xti_sheet[op->value];
    if (!text) return 0;
    n = strlen(text);
    if (buffer_size) {
        size_t c = n < buffer_size - 1 ? n : buffer_size - 1;
        memcpy(buffer, text, c);
        buffer[c] = 0;
    }
    return n;
}

static void xlm_formula_line(const xlm_book *bk, const uint8_t *rgce, uint32_t cce, xx_buf_t *out)
{
    xx_buf_t f;
    xxbyte_status st;
    xx_buf_init(&f);
    st = xxbyte_xlm_formula_buf(rgce, cce, &bk->lookup, &f);
    xx_buf_append_char(out, '=');
    if (f.size) xx_buf_append(out, f.data, f.size);
    if (st != XXBYTE_STATUS_OK) xx_buf_appendf(out, "    ; %s", xxbyte_status_string(st));
    xx_buf_append_char(out, '\n');
    xx_buf_free(&f);
}

static xxbyte_status xlm_tokens(const xlm_book *bk, const uint8_t *rgce, uint32_t cce, uint32_t listing_flags, xx_buf_t *out)
{
    xxbyte_status st;
    if (!cce) return XXBYTE_STATUS_OK;
    st = xxbyte_disasm_buf(XXBYTE_FAMILY_XLM, XXBYTE_XLM_MODE_BIFF8, rgce, cce, 0, listing_flags, (listing_flags & XXBYTE_LISTING_EXACT) ? NULL : xlm_resolver,
                           (void *)bk, out);
    /* a token that does not decode ends the token list; the listing goes on */
    if (st == XXBYTE_STATUS_INVALID_INSTRUCTION || st == XXBYTE_STATUS_TRUNCATED) {
        xx_buf_appendf(out, "    ; %s\n", xxbyte_status_string(st));
        st = XXBYTE_STATUS_OK;
    }
    return st;
}

/* The globals substream: sheets, XTIs, names. Returns the status; *encrypted
 * when there is a FILEPASS record. */
static xxbyte_status xlm_globals(xlm_book *bk, int *encrypted, size_t *names_pos, size_t *names_end)
{
    size_t pos = 0, first_name = 0, end = 0;
    uint32_t type, len, cap = 0;
    const uint8_t *d;
    *encrypted = 0;
    if (!xlm_record(bk, 0, &type, &d, &len) || type != REC_BOF || len < 4 || le16(d) != 0x0600u || le16(d + 2) != 0x0005u)
        return XXBYTE_STATUS_UNSUPPORTED_FORMAT;
    while (xlm_record(bk, pos, &type, &d, &len)) {
        if (type == REC_FILEPASS) {
            *encrypted = 1;
            return XXBYTE_STATUS_OK;
        }
        if (type == REC_BOUNDSHEET && len >= 8 && bk->sheet_count < XLM_MAX_SHEETS) {
            uint32_t cch = d[6];
            if (bk->sheet_count == cap) {
                uint32_t ncap = cap ? cap * 2u : 16u;
                xlm_sheet *g = (xlm_sheet *)xx_mem_alloc(sizeof(xlm_sheet) * ncap);
                if (!g) return XXBYTE_STATUS_OUT_OF_MEMORY;
                if (cap) memcpy(g, bk->sheets, sizeof(xlm_sheet) * cap);
                xx_mem_free(bk->sheets);
                bk->sheets = g;
                cap = ncap;
            }
            bk->sheets[bk->sheet_count].offset = le32(d);
            bk->sheets[bk->sheet_count].state = d[4] & 3u;
            bk->sheets[bk->sheet_count].type = d[5];
            bk->sheets[bk->sheet_count].name = xlm_text(d + 8, len - 8u, cch, d[7] & 1u, NULL);
            if (!bk->sheets[bk->sheet_count].name) return XXBYTE_STATUS_OUT_OF_MEMORY;
            ++bk->sheet_count;
        } else if (type == REC_EXTERNSHEET && len >= 2 && !bk->xti_count) {
            uint32_t n = le16(d), i;
            if (n > XLM_MAX_XTI) n = XLM_MAX_XTI;
            if ((size_t)n * 6u + 2u > len) n = (len - 2u) / 6u;
            bk->xti_sheet = (const char **)xx_mem_alloc(sizeof(char *) * (n ? n : 1u));
            if (!bk->xti_sheet) return XXBYTE_STATUS_OUT_OF_MEMORY;
            for (i = 0; i < n; ++i) {
                uint32_t itab = le16(d + 2 + 6u * i + 2);
                /* itabFirst + 1 for now; resolved to the sheet name once all
                   sheets are known */
                bk->xti_sheet[i] = (const char *)(uintptr_t)(itab + 1u);
            }
            bk->xti_count = n;
        } else if (type == REC_LBL) {
            if (!first_name) first_name = pos + 1;
            end = pos;
        } else if (type == REC_EOF) {
            break;
        }
        pos += 4u + len;
    }
    /* XTI -> sheet name (itabFirst; 0xFFFE/0xFFFF are workbook-level) */
    {
        uint32_t i;
        for (i = 0; i < bk->xti_count; ++i) {
            uint32_t itab = (uint32_t)(uintptr_t)bk->xti_sheet[i] - 1u;
            bk->xti_sheet[i] = itab < bk->sheet_count ? bk->sheets[itab].name : NULL;
        }
    }
    *names_pos = first_name ? first_name - 1 : 0;
    *names_end = first_name ? end + 1 : 0;
    return XXBYTE_STATUS_OK;
}

static const char *sheet_type(uint8_t t)
{
    switch (t) {
        case 0: return "worksheet";
        case 1: return "macro sheet";
        case 2: return "chart";
        case 6: return "VB module";
        default: return "sheet";
    }
}

static const char *sheet_state(uint8_t s)
{
    return s == 0 ? "visible" : s == 1 ? "hidden" : s == 2 ? "very hidden" : "state 3";
}

/* Lbl records: collect the names first (formulas may name later ones), then list. */
static xxbyte_status xlm_names(xlm_book *bk, size_t pos, size_t end, uint32_t listing_flags, xx_buf_t *out, int list)
{
    uint32_t type, len, count = 0, cap = 0;
    const uint8_t *d;
    size_t next;
    while (pos <= end && xlm_record(bk, pos, &type, &d, &len)) {
        if (type == REC_LBL) {
            uint8_t *r = xlm_joined(bk, pos, &len, &next);
            if (!r) return XXBYTE_STATUS_OUT_OF_MEMORY;
            if (len >= 15) {
                uint32_t grbit = le16(r), cch = r[3], cce = le16(r + 4), itab = le16(r + 8);
                int builtin = (grbit & 0x20u) != 0;
                size_t used = 0;
                char *name;
                if (builtin && cch >= 1 && len >= 16 && r[15] < sizeof(xlm_builtin_names) / sizeof(xlm_builtin_names[0])) {
                    /* a built-in name is one character, its number */
                    const char *b = xlm_builtin_names[r[15]];
                    size_t n = strlen(b);
                    name = (char *)xx_mem_alloc(n + 1);
                    if (name) memcpy(name, b, n + 1);
                    used = (size_t)cch * ((r[14] & 1u) ? 2u : 1u);
                } else {
                    name = xlm_text(r + 15, len - 15u, cch, r[14] & 1u, &used);
                }
                if (!name) {
                    xx_mem_free(r);
                    return XXBYTE_STATUS_OUT_OF_MEMORY;
                }
                if (!list) {
                    if (count < XLM_MAX_NAMES) {
                        if (count == cap) {
                            char **g = (char **)xx_mem_alloc(sizeof(char *) * (cap ? cap * 2u : 16u));
                            if (!g) {
                                xx_mem_free(name);
                                xx_mem_free(r);
                                return XXBYTE_STATUS_OUT_OF_MEMORY;
                            }
                            if (count) memcpy(g, bk->names, sizeof(char *) * count);
                            xx_mem_free(bk->names);
                            bk->names = g;
                            cap = cap ? cap * 2u : 16u;
                        }
                        bk->names[count] = name;
                        bk->name_count = ++count;
                        name = NULL;
                    }
                } else {
                    size_t at = 15u + used;
                    xx_buf_appendf(out, "; name %u \"%s\"%s%s", (unsigned)(count + 1u), name, builtin ? " (built-in)" : "", (grbit & 1u) ? " hidden" : "");
                    if (grbit & 0x02u) xx_buf_append_str(out, " function");
                    if (grbit & 0x04u) xx_buf_append_str(out, " command");
                    if (itab && itab <= bk->sheet_count) xx_buf_appendf(out, ", sheet \"%s\"", bk->sheets[itab - 1u].name);
                    xx_buf_append_char(out, '\n');
                    if (cce && at <= len) {
                        uint32_t n = cce <= len - at ? cce : (uint32_t)(len - at);
                        xxbyte_status st;
                        xx_buf_append_str(out, "    ");
                        xlm_formula_line(bk, r + at, n, out);
                        st = xlm_tokens(bk, r + at, n, listing_flags, out);
                        if (st != XXBYTE_STATUS_OK) {
                            xx_mem_free(name);
                            xx_mem_free(r);
                            return st;
                        }
                    }
                    ++count;
                }
                xx_mem_free(name);
            }
            xx_mem_free(r);
            pos = next;
            continue;
        }
        pos += 4u + len;
    }
    return XXBYTE_STATUS_OK;
}

static xxbyte_status xlm_sheet_formulas(xlm_book *bk, const xlm_sheet *sh, uint32_t listing_flags, xx_buf_t *out)
{
    size_t pos = sh->offset, next;
    uint32_t type, len, cells = 0;
    const uint8_t *d;
    if (!xlm_record(bk, pos, &type, &d, &len) || type != REC_BOF) {
        xx_buf_append_str(out, "; the sheet's BOF record is missing\n");
        return XXBYTE_STATUS_OK;
    }
    pos += 4u + len;
    while (xlm_record(bk, pos, &type, &d, &len) && type != REC_EOF && type != REC_BOF) {
        if (type == REC_FORMULA) {
            uint8_t *r = xlm_joined(bk, pos, &len, &next);
            if (!r) return XXBYTE_STATUS_OUT_OF_MEMORY;
            if (len >= 22) {
                uint32_t row = le16(r), col = le16(r + 2), cce = le16(r + 20);
                uint32_t n = cce <= len - 22u ? cce : len - 22u;
                xxbyte_status st;
                xx_buf_appendf(out, "R%uC%u ", (unsigned)row + 1u, (unsigned)col + 1u);
                xlm_formula_line(bk, r + 22, n, out);
                st = xlm_tokens(bk, r + 22, n, listing_flags, out);
                if (st != XXBYTE_STATUS_OK) {
                    xx_mem_free(r);
                    return st;
                }
                ++cells;
            }
            xx_mem_free(r);
            pos = next;
            continue;
        }
        pos += 4u + len;
    }
    if (!cells) xx_buf_append_str(out, "; no formulas\n");
    return XXBYTE_STATUS_OK;
}

xxbyte_status xxbyte_xlm_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    cfb f;
    xlm_book bk;
    uint32_t entry, i, macro = 0;
    uint8_t *stream = NULL;
    size_t stream_size = 0, names_pos = 0, names_end = 0;
    int encrypted = 0;
    xxbyte_status status;
    if (mode != XXBYTE_MODE_AUTO && mode != XXBYTE_XLM_MODE_BIFF8) return XXBYTE_STATUS_UNSUPPORTED_MODE;
    status = cfb_open(&f, data, size);
    if (status != XXBYTE_STATUS_OK) return status;
    entry = cfb_find_child_ascii(&f, 0, "Workbook");
    if (entry == CFB_FREE) {
        /* no BIFF8 workbook (a BIFF5 "Book" stream is not supported) */
        cfb_free(&f);
        return XXBYTE_STATUS_UNSUPPORTED_FORMAT;
    }
    stream = cfb_read_entry(&f, entry, &stream_size);
    cfb_free(&f);
    if (!stream) return XXBYTE_STATUS_UNSUPPORTED_FORMAT;
    memset(&bk, 0, sizeof(bk));
    bk.s = stream;
    bk.size = stream_size;
    status = xlm_globals(&bk, &encrypted, &names_pos, &names_end);
    if (status == XXBYTE_STATUS_OK && encrypted) {
        xx_buf_append_str(out, "; the workbook is encrypted or obfuscated (FILEPASS record); not listed\n");
    } else if (status == XXBYTE_STATUS_OK) {
        if (names_end) status = xlm_names(&bk, names_pos, names_end, listing_flags, out, 0);
        bk.lookup.names = (const char *const *)bk.names;
        bk.lookup.name_count = bk.name_count;
        bk.lookup.sheets = bk.xti_sheet;
        bk.lookup.sheet_count = bk.xti_count;
        xx_buf_appendf(out, "; BIFF8 workbook, %u sheets\n", (unsigned)bk.sheet_count);
        for (i = 0; i < bk.sheet_count; ++i) {
            xx_buf_appendf(out, "; sheet %u \"%s\" %s, %s\n", (unsigned)i + 1u, bk.sheets[i].name, sheet_type(bk.sheets[i].type), sheet_state(bk.sheets[i].state));
            if (bk.sheets[i].type == 1) ++macro;
        }
        if (status == XXBYTE_STATUS_OK && names_end) status = xlm_names(&bk, names_pos, names_end, listing_flags, out, 1);
        for (i = 0; i < bk.sheet_count && status == XXBYTE_STATUS_OK; ++i) {
            if (bk.sheets[i].type != 1) continue;
            xx_buf_appendf(out, "\n; macro sheet \"%s\" (%s)\n", bk.sheets[i].name, sheet_state(bk.sheets[i].state));
            status = xlm_sheet_formulas(&bk, &bk.sheets[i], listing_flags, out);
        }
        if (status == XXBYTE_STATUS_OK && !macro) xx_buf_append_str(out, "; no macro sheets\n");
    }
    xlm_book_free(&bk);
    xx_mem_free(stream);
    if (status == XXBYTE_STATUS_OK && !xx_buf_ok(out)) status = XXBYTE_STATUS_OUT_OF_MEMORY;
    return status;
}

#endif
