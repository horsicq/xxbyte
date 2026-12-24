/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Z-machine story files: the header, packed addresses, story text (with
 * abbreviations, the version 5+ alphabet table and the Unicode table), the
 * Blorb (IFRS) container, and the whole-file listing.
 */

#include "xxbyte_zmachine_internal.h"

#include <xxfclib/memory/xx_memory.h>

#include <stdlib.h>

#if XXBYTE_USE_ZMACHINE

#define ZM_MAX_ROUTINES (1u << 18)
#define ZM_TEXT_LIMIT 4096u

static uint32_t rd16(const uint8_t *p)
{
    return (uint32_t)p[0] << 8 | p[1];
}

static uint32_t rd32be(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

xxbyte_status xxbyte_zmachine_parse_header(const uint8_t *data, size_t size, xxbyte_zmachine_header *h)
{
    uint32_t mul;
    if (!data || !h) return XXBYTE_STATUS_INVALID_ARGUMENT;
    memset(h, 0, sizeof(*h));
    if (size < 64) return XXBYTE_STATUS_TRUNCATED;
    h->version = data[0];
    if (h->version < 1 || h->version > 8) return XXBYTE_STATUS_UNSUPPORTED_FORMAT;
    h->flags1 = data[1];
    h->release = rd16(data + 2);
    h->high_memory = rd16(data + 4);
    h->initial_pc = rd16(data + 6);
    h->dictionary = rd16(data + 8);
    h->object_table = rd16(data + 0x0A);
    h->globals = rd16(data + 0x0C);
    h->static_memory = rd16(data + 0x0E);
    h->flags2 = rd16(data + 0x10);
    memcpy(h->serial, data + 0x12, 6);
    h->abbreviations = h->version >= 2 ? rd16(data + 0x18) : 0u;
    mul = h->version <= 3 ? 2u : h->version <= 5 ? 4u : 8u;
    h->file_length = rd16(data + 0x1A) * mul;
    h->checksum = rd16(data + 0x1C);
    if (h->version == 6 || h->version == 7) {
        h->routines_offset = rd16(data + 0x28);
        h->strings_offset = rd16(data + 0x2A);
    }
    if (h->version >= 5) {
        h->terminating_table = rd16(data + 0x2E);
        h->alphabet_table = rd16(data + 0x34);
        h->header_extension = rd16(data + 0x36);
        if (h->header_extension && (size_t)h->header_extension + 8u <= size && rd16(data + h->header_extension) >= 3)
            h->unicode_table = rd16(data + h->header_extension + 6u);
    }
    if (data[0x3C] >= '0' && data[0x3C] <= '9' && data[0x3D] == '.' && data[0x3E] >= '0' && data[0x3E] <= '9' && data[0x3F] >= '0' && data[0x3F] <= '9')
        h->inform_version = (uint32_t)(data[0x3C] - '0') * 100u + (uint32_t)(data[0x3E] - '0') * 10u + (uint32_t)(data[0x3F] - '0');
    if (h->static_memory < 64 || h->static_memory > size) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    if (h->version != 6 && h->initial_pc >= size) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    return XXBYTE_STATUS_OK;
}

uint32_t xxbyte_zmachine_unpack(const xxbyte_zmachine_header *h, uint32_t packed, int string)
{
    if (!h) return 0;
    if (h->version <= 3) return 2u * packed;
    if (h->version <= 5) return 4u * packed;
    if (h->version <= 7) return 4u * packed + 8u * (string ? h->strings_offset : h->routines_offset);
    return 8u * packed;
}

/* ---- story text ---- */

static const uint16_t zm_default_unicode[69] = {
    0xE4, 0xF6, 0xFC, 0xC4, 0xD6, 0xDC, 0xDF, 0xBB, 0xAB, 0xEB, 0xEF, 0xFF, 0xCB, 0xCF, 0xE1, 0xE9, 0xED, 0xF3, 0xFA, 0xFD, 0xC1, 0xC9, 0xCD,
    0xD3, 0xDA, 0xDD, 0xE0, 0xE8, 0xEC, 0xF2, 0xF9, 0xC0, 0xC8, 0xCC, 0xD2, 0xD9, 0xE2, 0xEA, 0xEE, 0xF4, 0xFB, 0xC2, 0xCA, 0xCE, 0xD4, 0xDB,
    0xE5, 0xC5, 0xF8, 0xD8, 0xE3, 0xF1, 0xF5, 0xC3, 0xD1, 0xD5, 0xE6, 0xC6, 0xE7, 0xC7, 0xFE, 0xF0, 0xDE, 0xD0, 0xA3, 0x153, 0x152, 0xA1, 0xBF,
};

typedef struct zm_text {
    const uint8_t *data;
    size_t size;
    const xxbyte_zmachine_header *h;
    char *out;
    size_t out_size, n;
} zm_text;

static void zm_utf8(zm_text *t, uint32_t u)
{
    char b[4];
    size_t k, len;
    if (u < 0x80) {
        b[0] = (char)u;
        len = 1;
    } else if (u < 0x800) {
        b[0] = (char)(0xC0 | (u >> 6));
        b[1] = (char)(0x80 | (u & 0x3F));
        len = 2;
    } else {
        b[0] = (char)(0xE0 | (u >> 12));
        b[1] = (char)(0x80 | ((u >> 6) & 0x3F));
        b[2] = (char)(0x80 | (u & 0x3F));
        len = 3;
    }
    for (k = 0; k < len; ++k) {
        if (t->n + 1 < t->out_size) t->out[t->n] = b[k];
        ++t->n;
    }
}

static void zm_zscii(zm_text *t, uint32_t c)
{
    if (c == 13) {
        zm_utf8(t, '\n');
    } else if (c >= 32 && c <= 126) {
        zm_utf8(t, c);
    } else if (c >= 155 && c <= 251) {
        const xxbyte_zmachine_header *h = t->h;
        if (h->unicode_table && (size_t)h->unicode_table < t->size) {
            uint32_t n = t->data[h->unicode_table];
            if (c - 155u < n && (size_t)h->unicode_table + 1u + 2u * (c - 155u) + 2u <= t->size) {
                zm_utf8(t, rd16(t->data + h->unicode_table + 1u + 2u * (c - 155u)));
                return;
            }
            zm_utf8(t, '?');
        } else if (c - 155u < 69u) {
            zm_utf8(t, zm_default_unicode[c - 155u]);
        } else {
            zm_utf8(t, '?');
        }
    } else if (c != 0) {
        zm_utf8(t, '?');
    }
}

static uint32_t zm_alpha(const zm_text *t, uint32_t a, uint32_t z)
{
    const xxbyte_zmachine_header *h = t->h;
    if (a == 2 && z == 7 && h->version >= 2) return 13;
    if (h->version >= 5 && h->alphabet_table && (size_t)h->alphabet_table + 78u <= t->size) return t->data[h->alphabet_table + 26u * a + (z - 6u)];
    {
        char ch = (h->version == 1 ? xxbyte_zm_alphabet_v1 : xxbyte_zm_alphabet)[a][z - 6u];
        return ch == '\n' ? 13u : (uint32_t)(unsigned char)ch;
    }
}

static xxbyte_status zm_text_at(zm_text *t, uint32_t address, uint32_t *end, int depth)
{
    uint32_t lock = 0, temp = 3, pending = 0, abbr = 0, esc = 0, esc_hi = 0, words = 0;
    const xxbyte_zmachine_header *h = t->h;
    for (;;) {
        uint32_t w, k;
        if ((size_t)address + 2u > t->size) return XXBYTE_STATUS_TRUNCATED;
        if (++words > ZM_TEXT_LIMIT) return XXBYTE_STATUS_INVALID_INSTRUCTION;
        w = rd16(t->data + address);
        address += 2;
        for (k = 0; k < 3; ++k) {
            uint32_t z = (w >> (10u - 5u * k)) & 31u, a;
            if (pending) {
                uint32_t idx = 32u * (abbr - 1u) + z, at;
                pending = 0;
                if (depth) return XXBYTE_STATUS_INVALID_INSTRUCTION;
                if (!h->abbreviations || (size_t)h->abbreviations + 2u * idx + 2u > t->size) return XXBYTE_STATUS_TRUNCATED;
                at = 2u * rd16(t->data + h->abbreviations + 2u * idx);
                {
                    xxbyte_status st = zm_text_at(t, at, NULL, 1);
                    if (st != XXBYTE_STATUS_OK) return st;
                }
                continue;
            }
            if (esc == 1) {
                esc_hi = z;
                esc = 2;
                continue;
            }
            if (esc == 2) {
                zm_zscii(t, esc_hi << 5 | z);
                esc = 0;
                continue;
            }
            a = temp != 3 ? temp : lock;
            if (z == 0) {
                zm_zscii(t, 32);
                temp = 3;
                continue;
            }
            if (h->version >= 3) {
                if (z <= 3) {
                    pending = 1;
                    abbr = z;
                    temp = 3;
                    continue;
                }
                if (z == 4 || z == 5) {
                    temp = z - 3u;
                    continue;
                }
            } else {
                if (z == 1) {
                    if (h->version == 1) zm_zscii(t, 13);
                    else {
                        pending = 1;
                        abbr = 1;
                    }
                    temp = 3;
                    continue;
                }
                if (z == 2 || z == 3) {
                    temp = (lock + (z == 2 ? 1u : 2u)) % 3u;
                    continue;
                }
                if (z == 4 || z == 5) {
                    lock = (lock + (z == 4 ? 1u : 2u)) % 3u;
                    temp = 3;
                    continue;
                }
            }
            temp = 3;
            if (a == 2 && z == 6) {
                esc = 1;
                continue;
            }
            zm_zscii(t, zm_alpha(t, a, z));
        }
        if (w & 0x8000u) break;
    }
    if (end) *end = address;
    return XXBYTE_STATUS_OK;
}

xxbyte_status xxbyte_zmachine_decode_text(const uint8_t *data, size_t size, const xxbyte_zmachine_header *header, uint32_t address, char *out, size_t out_size,
                                          uint32_t *end)
{
    zm_text t;
    xxbyte_status st;
    if (!data || !header || (!out && out_size)) return XXBYTE_STATUS_INVALID_ARGUMENT;
    t.data = data;
    t.size = size;
    t.h = header;
    t.out = out;
    t.out_size = out_size;
    t.n = 0;
    st = zm_text_at(&t, address, end, 0);
    if (out_size) out[t.n < out_size ? t.n : out_size - 1] = 0;
    return st;
}

/* ---- listing ---- */

typedef struct zm_file {
    const uint8_t *data;
    size_t size;
    xxbyte_zmachine_header h;
    uint32_t mode;
    uint32_t *starts;
    uint32_t count, cap;
    uint8_t *known; /* one byte per address: a routine start */
} zm_file;

static int zm_add(zm_file *f, uint32_t a)
{
    if (a >= f->size || f->known[a]) return 1;
    if (f->count >= ZM_MAX_ROUTINES) return 1;
    if (f->count == f->cap) {
        uint32_t cap = f->cap ? f->cap * 2u : 64u;
        uint32_t *q = (uint32_t *)xx_mem_realloc(f->starts, sizeof(uint32_t) * cap);
        if (!q) return 0;
        f->starts = q;
        f->cap = cap;
    }
    f->starts[f->count++] = a;
    f->known[a] = 1;
    return 1;
}

static uint32_t zm_align(const zm_file *f)
{
    return f->h.version <= 3 ? 2u : f->h.version <= 7 ? 4u : 8u;
}

/* The routine at a: its first instruction and end. Returns 0 when it does
 * not look like a routine (the locals count, the first instruction). With
 * strict nonzero the body must also end in a stopping instruction. */
static int zm_routine(zm_file *f, uint32_t a, uint32_t *code, uint32_t *end, int strict, int collect)
{
    uint32_t n, pc, max_target = 0;
    int first = 1;
    if (a >= f->size) return 0;
    n = f->data[a];
    if (n > 15) return 0;
    pc = a + 1u + (f->mode <= 4 ? 2u * n : 0u);
    if (pc > f->size) return 0;
    *code = pc;
    for (;;) {
        xxbyte_instruction insn;
        uint32_t i;
        if (pc >= f->size || xxbyte_decode(XXBYTE_FAMILY_ZMACHINE, f->mode, f->data + pc, f->size - pc, pc, &insn) != XXBYTE_STATUS_OK) {
            if (first || strict) return 0;
            break;
        }
        first = 0;
        for (i = 0; i < insn.operand_count; ++i) {
            const xxbyte_operand *o = &insn.operands[i];
            if (o->type == XXBYTE_OPERAND_BRANCH && o->value > (int64_t)max_target && o->value < (int64_t)f->size) max_target = (uint32_t)o->value;
        }
        if (collect && (insn.group & XXBYTE_GROUP_CALL) && insn.operand_count && insn.operands[0].type == XXBYTE_OPERAND_IMMEDIATE && insn.operands[0].value != 0) {
            if (!zm_add(f, xxbyte_zmachine_unpack(&f->h, (uint32_t)insn.operands[0].value, 0))) return -1;
        }
        pc += insn.size;
        if ((insn.group & XXBYTE_GROUP_STOP) && pc > max_target) break;
    }
    *end = pc;
    return 1;
}

static int cmp_u32(const void *a, const void *b)
{
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

static void zm_comment_text(zm_file *f, xx_buf_t *out, uint32_t address)
{
    char text[512];
    uint32_t end = 0;
    xxbyte_status st = xxbyte_zmachine_decode_text(f->data, f->size, &f->h, address, text, sizeof(text), &end);
    xx_buf_append_str(out, "          ; \"");
    if (st == XXBYTE_STATUS_OK || st == XXBYTE_STATUS_TRUNCATED) {
        const char *p;
        for (p = text; *p; ++p) {
            if (*p == '\n') xx_buf_append_str(out, "\\n");
            else if (*p == '"' || *p == '\\') {
                xx_buf_append_char(out, '\\');
                xx_buf_append_char(out, *p);
            } else xx_buf_append_char(out, *p);
        }
    }
    xx_buf_append_char(out, '"');
    if (st != XXBYTE_STATUS_OK) xx_buf_appendf(out, " (%s)", xxbyte_status_string(st));
    xx_buf_append_char(out, '\n');
}

static xxbyte_status zm_list_routine(zm_file *f, uint32_t a, uint32_t code, uint32_t end, int header, uint32_t listing_flags, xx_buf_t *out)
{
    uint32_t pc = code;
    if (header) {
        uint32_t n = f->data[a], i;
        xx_buf_appendf(out, "\n; routine 0x%X, %u local%s", (unsigned)a, (unsigned)n, n == 1 ? "" : "s");
        if (f->mode <= 4 && n) {
            xx_buf_append_str(out, " (");
            for (i = 0; i < n; ++i) xx_buf_appendf(out, "%s%u", i ? ", " : "", (unsigned)rd16(f->data + a + 1u + 2u * i));
            xx_buf_append_char(out, ')');
        }
        xx_buf_append_char(out, '\n');
    } else {
        xx_buf_appendf(out, "\n; code at 0x%X (no routine header)\n", (unsigned)code);
    }
    while (pc < end) {
        xxbyte_instruction insn;
        xxbyte_status st = xxbyte_decode(XXBYTE_FAMILY_ZMACHINE, f->mode, f->data + pc, end - pc, pc, &insn);
        uint32_t n = st == XXBYTE_STATUS_OK ? insn.size : 1u;
        st = xxbyte_disasm_buf(XXBYTE_FAMILY_ZMACHINE, f->mode, f->data + pc, n, pc, listing_flags, NULL, NULL, out);
        if (st != XXBYTE_STATUS_OK) return st;
        if (n == insn.size && insn.id) {
            if (insn.table_count) {
                /* the text as the story prints it */
                zm_comment_text(f, out, pc + insn.table_offset);
            } else if (insn.mnemonic && strcmp(insn.mnemonic, "print_paddr") == 0 && insn.operands[0].type == XXBYTE_OPERAND_IMMEDIATE) {
                zm_comment_text(f, out, xxbyte_zmachine_unpack(&f->h, (uint32_t)insn.operands[0].value, 1));
            } else if ((insn.group & XXBYTE_GROUP_CALL) && insn.operand_count && insn.operands[0].type == XXBYTE_OPERAND_IMMEDIATE) {
                xx_buf_appendf(out, "          ; routine 0x%X\n", (unsigned)xxbyte_zmachine_unpack(&f->h, (uint32_t)insn.operands[0].value, 0));
            }
        }
        pc += n;
    }
    return xx_buf_ok(out) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
}

/* The ZCOD chunk of a Blorb file, or the data itself. */
static int zm_unblorb(const uint8_t **data, size_t *size)
{
    const uint8_t *d = *data;
    size_t n = *size, pos = 12, form;
    if (n < 12 || memcmp(d, "FORM", 4) != 0) return 0;
    if (memcmp(d + 8, "IFRS", 4) != 0) return -1;
    form = rd32be(d + 4);
    if (form + 8u < n) n = form + 8u;
    while (pos + 8u <= n) {
        size_t len = rd32be(d + pos + 4);
        if (len > n - pos - 8u) return -1;
        if (memcmp(d + pos, "ZCOD", 4) == 0) {
            *data = d + pos + 8u;
            *size = len;
            return 1;
        }
        pos += 8u + len + (len & 1u);
    }
    return -1;
}

xxbyte_status xxbyte_zmachine_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    zm_file f;
    xxbyte_status st;
    uint32_t i, main_code = 0;
    int blorb = zm_unblorb(&data, &size), main_header = 0;
    if (blorb < 0) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    memset(&f, 0, sizeof(f));
    f.data = data;
    f.size = size;
    st = xxbyte_zmachine_parse_header(data, size, &f.h);
    if (st != XXBYTE_STATUS_OK) return st;
    f.mode = mode == XXBYTE_MODE_AUTO ? f.h.version : mode;
    if (f.mode < 1 || f.mode > 8) return XXBYTE_STATUS_UNSUPPORTED_MODE;
    if (f.h.file_length && f.h.file_length < f.size && f.h.file_length >= 64) f.size = f.h.file_length;

    xx_buf_appendf(out, "; Z-machine story file%s, version %u (mode %u), release %u, serial %.6s\n", blorb ? " (Blorb ZCOD chunk)" : "", (unsigned)f.h.version,
                   (unsigned)f.mode, (unsigned)f.h.release, (const char *)f.h.serial);
    xx_buf_appendf(out, "; high memory 0x%X, initial PC 0x%X, dictionary 0x%X, objects 0x%X, globals 0x%X, static memory 0x%X\n", (unsigned)f.h.high_memory,
                   (unsigned)f.h.initial_pc, (unsigned)f.h.dictionary, (unsigned)f.h.object_table, (unsigned)f.h.globals, (unsigned)f.h.static_memory);
    xx_buf_appendf(out, "; abbreviations 0x%X, length 0x%X, checksum 0x%04X, flags 0x%02X/0x%04X\n", (unsigned)f.h.abbreviations, (unsigned)f.h.file_length,
                   (unsigned)f.h.checksum, (unsigned)f.h.flags1, (unsigned)f.h.flags2);
    if (f.h.version == 6 || f.h.version == 7)
        xx_buf_appendf(out, "; routines offset 0x%X, strings offset 0x%X\n", (unsigned)(8u * f.h.routines_offset), (unsigned)(8u * f.h.strings_offset));
    if (f.h.version >= 5)
        xx_buf_appendf(out, "; alphabet table 0x%X, terminating characters 0x%X, header extension 0x%X, Unicode table 0x%X\n", (unsigned)f.h.alphabet_table,
                       (unsigned)f.h.terminating_table, (unsigned)f.h.header_extension, (unsigned)f.h.unicode_table);
    if (f.h.inform_version) xx_buf_appendf(out, "; Inform %u.%02u\n", (unsigned)(f.h.inform_version / 100u), (unsigned)(f.h.inform_version % 100u));

    f.known = (uint8_t *)xx_mem_alloc(f.size ? f.size : 1u);
    if (!f.known) return XXBYTE_STATUS_OUT_OF_MEMORY;
    memset(f.known, 0, f.size ? f.size : 1u);
    /* the main routine */
    if (f.h.version == 6) {
        if (!zm_add(&f, xxbyte_zmachine_unpack(&f.h, f.h.initial_pc, 0))) goto oom;
    } else if (f.h.initial_pc >= 1 && f.data[f.h.initial_pc - 1u] == 0) {
        if (!zm_add(&f, f.h.initial_pc - 1u)) goto oom;
        main_header = 1;
    } else {
        main_code = f.h.initial_pc;
    }
    /* a worklist: each routine adds its constant call targets and the next
     * routine after it (at the routine alignment, after zero padding) */
    for (i = 0; i < f.count; ++i) {
        uint32_t code = 0, end = 0, al = zm_align(&f), next;
        int r = zm_routine(&f, f.starts[i], &code, &end, 0, 1);
        if (r < 0) goto oom;
        if (r == 0) continue;
        next = (end + al - 1u) / al * al;
        while (next + al < f.size && !f.known[next] && f.data[next] == 0 && f.data[next + 1] == 0 && zm_routine(&f, next, &code, &end, 1, 0) != 1) next += al;
        if (next < f.size && !f.known[next] && zm_routine(&f, next, &code, &end, 1, 0) == 1 && !zm_add(&f, next)) goto oom;
    }
    if (f.count) qsort(f.starts, f.count, sizeof(uint32_t), cmp_u32);
    if (main_code) {
        /* a version 1-5 main routine without a header byte: list from the PC */
        uint32_t pc = main_code, max_target = 0;
        for (;;) {
            xxbyte_instruction insn;
            uint32_t k;
            if (pc >= f.size || xxbyte_decode(XXBYTE_FAMILY_ZMACHINE, f.mode, f.data + pc, f.size - pc, pc, &insn) != XXBYTE_STATUS_OK) break;
            for (k = 0; k < insn.operand_count; ++k)
                if (insn.operands[k].type == XXBYTE_OPERAND_BRANCH && insn.operands[k].value > (int64_t)max_target) max_target = (uint32_t)insn.operands[k].value;
            pc += insn.size;
            if ((insn.group & XXBYTE_GROUP_STOP) && pc > max_target) break;
        }
        st = zm_list_routine(&f, main_code, main_code, pc, 0, listing_flags, out);
        if (st != XXBYTE_STATUS_OK) goto done;
    }
    xx_buf_appendf(out, "\n; %u routine%s\n", (unsigned)f.count, f.count == 1 ? "" : "s");
    for (i = 0; i < f.count; ++i) {
        uint32_t code = 0, end = 0;
        int r = zm_routine(&f, f.starts[i], &code, &end, 0, 0);
        if (r != 1) {
            xx_buf_appendf(out, "\n; 0x%X: not a routine\n", (unsigned)f.starts[i]);
            continue;
        }
        if (i + 1 < f.count && end > f.starts[i + 1]) end = f.starts[i + 1];
        st = zm_list_routine(&f, f.starts[i], code, end, 1, listing_flags, out);
        if (st != XXBYTE_STATUS_OK) goto done;
        if (main_header && f.starts[i] == f.h.initial_pc - 1u) xx_buf_append_str(out, "          ; (main routine)\n");
    }
    st = xx_buf_ok(out) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
    goto done;
oom:
    st = XXBYTE_STATUS_OUT_OF_MEMORY;
done:
    xx_mem_free(f.starts);
    xx_mem_free(f.known);
    return st;
}

#endif
