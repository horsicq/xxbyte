/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Glulx game files: the header, the function listing and the GLUL chunk of
 * a Blorb file (see xxbyte_glulx.h).
 */

#include "xxbyte_glulx_internal.h"
#include <xxfclib/memory/xx_memory.h>

#include <stdlib.h>
#include <string.h>

#if XXBYTE_USE_GLULX

#define GL_MAX_FUNCTIONS 100000u
#define GL_MAX_LOCAL_PAIRS 256u
#define GL_TEXT_LIMIT 400u

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

xxbyte_status xxbyte_glulx_parse_header(const uint8_t *data, size_t size, xxbyte_glulx_header *h)
{
    if (!data || !h) return XXBYTE_STATUS_INVALID_ARGUMENT;
    memset(h, 0, sizeof(*h));
    if (size < 36) return XXBYTE_STATUS_TRUNCATED;
    if (memcmp(data, "Glul", 4) != 0) return XXBYTE_STATUS_UNSUPPORTED_FORMAT;
    h->version = rd32(data + 4);
    h->ram_start = rd32(data + 8);
    h->ext_start = rd32(data + 12);
    h->end_mem = rd32(data + 16);
    h->stack_size = rd32(data + 20);
    h->start_func = rd32(data + 24);
    h->decoding_table = rd32(data + 28);
    h->checksum = rd32(data + 32);
    if (h->ram_start < 36 || h->ram_start > h->ext_start || h->ext_start > h->end_mem || (h->ram_start & 0xFFu) || (h->ext_start & 0xFFu) ||
        (h->end_mem & 0xFFu))
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    if (h->ext_start > size) return XXBYTE_STATUS_TRUNCATED;
    if (h->start_func < 36 || h->start_func >= h->ext_start) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    return XXBYTE_STATUS_OK;
}

typedef struct gl_file {
    const uint8_t *data;
    uint32_t size; /* EXTSTART: the bytes the file defines */
    xxbyte_glulx_header h;
    uint32_t *starts;
    uint32_t count, cap;
    uint8_t *known;
} gl_file;

static int gl_add(gl_file *f, uint32_t a)
{
    if (a >= f->size || f->known[a]) return 1;
    if (f->count >= GL_MAX_FUNCTIONS) return 1;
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

/* The locals format of the function at a: the address of its code, or 0
 * when it is not a function header. */
static uint32_t gl_header_end(const gl_file *f, uint32_t a)
{
    uint32_t p, pairs = 0;
    if (a >= f->size || (f->data[a] != 0xC0 && f->data[a] != 0xC1)) return 0;
    p = a + 1u;
    for (;;) {
        uint8_t t, n;
        if (p + 2u > f->size) return 0;
        t = f->data[p];
        n = f->data[p + 1u];
        p += 2u;
        if (t == 0 && n == 0) return p;
        if ((t != 1 && t != 2 && t != 4) || n == 0 || ++pairs > GL_MAX_LOCAL_PAIRS) return 0;
    }
}

static int gl_is_call(const xxbyte_instruction *insn)
{
    return (insn->group & XXBYTE_GROUP_CALL) && insn->operand_count && insn->operands[0].type == XXBYTE_OPERAND_IMMEDIATE;
}

/* The function at a: its code and end. 0 when it does not look like one;
 * with strict nonzero the body must also end in a stopping instruction.
 * With collect nonzero the constant call targets are added. */
static int gl_function(gl_file *f, uint32_t a, uint32_t *code, uint32_t *end, int strict, int collect)
{
    uint32_t pc = gl_header_end(f, a), max_target = 0;
    int first = 1;
    if (!pc) return 0;
    *code = pc;
    for (;;) {
        xxbyte_instruction insn;
        uint32_t i;
        if (pc >= f->size || xxbyte_decode(XXBYTE_FAMILY_GLULX, 0, f->data + pc, f->size - pc, pc, &insn) != XXBYTE_STATUS_OK) {
            if (first || strict) return 0;
            break;
        }
        first = 0;
        for (i = 0; i < insn.operand_count; ++i) {
            const xxbyte_operand *o = &insn.operands[i];
            if (o->type == XXBYTE_OPERAND_BRANCH && o->value > (int64_t)max_target && o->value < (int64_t)f->size) max_target = (uint32_t)o->value;
        }
        if (collect && gl_is_call(&insn) && insn.operands[0].value > 0 && !gl_add(f, (uint32_t)insn.operands[0].value)) return -1;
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

static void put_utf8(xx_buf_t *out, uint32_t u)
{
    if (u == '\n') xx_buf_append_str(out, "\\n");
    else if (u == '"' || u == '\\') {
        xx_buf_append_char(out, '\\');
        xx_buf_append_char(out, (char)u);
    } else if (u < 0x20 || u == 0x7F) xx_buf_appendf(out, "\\x%02X", (unsigned)u);
    else if (u < 0x80) xx_buf_append_char(out, (char)u);
    else if (u < 0x800) {
        xx_buf_append_char(out, (char)(0xC0 | (u >> 6)));
        xx_buf_append_char(out, (char)(0x80 | (u & 0x3F)));
    } else if (u < 0x10000 && (u < 0xD800 || u > 0xDFFF)) {
        xx_buf_append_char(out, (char)(0xE0 | (u >> 12)));
        xx_buf_append_char(out, (char)(0x80 | ((u >> 6) & 0x3F)));
        xx_buf_append_char(out, (char)(0x80 | (u & 0x3F)));
    } else if (u >= 0x10000 && u <= 0x10FFFF) {
        xx_buf_append_char(out, (char)(0xF0 | (u >> 18)));
        xx_buf_append_char(out, (char)(0x80 | ((u >> 12) & 0x3F)));
        xx_buf_append_char(out, (char)(0x80 | ((u >> 6) & 0x3F)));
        xx_buf_append_char(out, (char)(0x80 | (u & 0x3F)));
    } else {
        xx_buf_appendf(out, "\\u{%X}", (unsigned)u);
    }
}

/* A comment with the string object at a. */
static void gl_comment_string(const gl_file *f, xx_buf_t *out, uint32_t a)
{
    uint32_t p, n = 0;
    xx_buf_append_str(out, "          ; ");
    if (a >= f->size) {
        xx_buf_appendf(out, "0x%X: outside the file\n", (unsigned)a);
        return;
    }
    switch (f->data[a]) {
        case 0xE0:
            xx_buf_append_char(out, '"');
            for (p = a + 1u; p < f->size && f->data[p] && n < GL_TEXT_LIMIT; ++p, ++n) put_utf8(out, f->data[p]);
            xx_buf_append_char(out, '"');
            if (p >= f->size) xx_buf_append_str(out, " (truncated)");
            else if (f->data[p]) xx_buf_append_str(out, "...");
            break;
        case 0xE2:
            xx_buf_append_str(out, "u\"");
            for (p = a + 4u; p + 4u <= f->size && rd32(f->data + p) && n < GL_TEXT_LIMIT; p += 4u, ++n) put_utf8(out, rd32(f->data + p));
            xx_buf_append_char(out, '"');
            if (p + 4u > f->size) xx_buf_append_str(out, " (truncated)");
            else if (rd32(f->data + p)) xx_buf_append_str(out, "...");
            break;
        case 0xE1:
            xx_buf_appendf(out, "compressed string 0x%X", (unsigned)a);
            break;
        default:
            xx_buf_appendf(out, "0x%X: not a string (type 0x%02X)", (unsigned)a, (unsigned)f->data[a]);
            break;
    }
    xx_buf_append_char(out, '\n');
}

static xxbyte_status gl_list_function(gl_file *f, uint32_t a, uint32_t code, uint32_t end, uint32_t listing_flags, xx_buf_t *out)
{
    uint32_t pc = code, p, total = 0;
    xx_buf_appendf(out, "\n; function 0x%X, %s, locals", (unsigned)a, f->data[a] == 0xC0 ? "stack arguments" : "local arguments");
    for (p = a + 1u; p + 2u <= code - 2u; p += 2u) {
        xx_buf_appendf(out, "%s%u x %u", p == a + 1u ? " " : ", ", (unsigned)f->data[p + 1u], (unsigned)f->data[p]);
        total += f->data[p + 1u];
    }
    if (!total) xx_buf_append_str(out, " none");
    xx_buf_append_char(out, '\n');
    if (a == f->h.start_func) xx_buf_append_str(out, "; (start function)\n");
    while (pc < end) {
        xxbyte_instruction insn;
        xxbyte_status st = xxbyte_decode(XXBYTE_FAMILY_GLULX, 0, f->data + pc, end - pc, pc, &insn);
        uint32_t n = st == XXBYTE_STATUS_OK ? insn.size : 1u;
        st = xxbyte_disasm_buf(XXBYTE_FAMILY_GLULX, 0, f->data + pc, n, pc, listing_flags, NULL, NULL, out);
        if (st != XXBYTE_STATUS_OK) return st;
        if (n == insn.size && insn.id) {
            if (gl_is_call(&insn)) {
                xx_buf_appendf(out, "          ; function 0x%X\n", (unsigned)(uint32_t)insn.operands[0].value);
            } else if (strcmp(insn.mnemonic, "streamstr") == 0 && insn.operands[0].type == XXBYTE_OPERAND_IMMEDIATE) {
                gl_comment_string(f, out, (uint32_t)insn.operands[0].value);
            }
        }
        pc += n;
    }
    return xx_buf_ok(out) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
}

/* The GLUL chunk of a Blorb file, or the data itself. */
static int gl_unblorb(const uint8_t **data, size_t *size)
{
    const uint8_t *d = *data;
    size_t n = *size, pos = 12, form;
    if (n < 12 || memcmp(d, "FORM", 4) != 0) return 0;
    if (memcmp(d + 8, "IFRS", 4) != 0) return -1;
    form = rd32(d + 4);
    if (form + 8u < n) n = form + 8u;
    while (pos + 8u <= n) {
        size_t len = rd32(d + pos + 4);
        if (len > n - pos - 8u) return -1;
        if (memcmp(d + pos, "GLUL", 4) == 0) {
            *data = d + pos + 8u;
            *size = len;
            return 1;
        }
        pos += 8u + len + (len & 1u);
    }
    return -1;
}

xxbyte_status xxbyte_glulx_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    gl_file f;
    xxbyte_status st;
    uint32_t i;
    int blorb;
    if (mode != XXBYTE_MODE_AUTO && mode != XXBYTE_GLULX_MODE_DEFAULT) return XXBYTE_STATUS_UNSUPPORTED_MODE;
    blorb = gl_unblorb(&data, &size);
    if (blorb < 0) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    memset(&f, 0, sizeof(f));
    st = xxbyte_glulx_parse_header(data, size, &f.h);
    if (st != XXBYTE_STATUS_OK) return st;
    f.data = data;
    f.size = f.h.ext_start;

    xx_buf_appendf(out, "; Glulx game file%s, version %u.%u.%u\n", blorb ? " (Blorb GLUL chunk)" : "", (unsigned)(f.h.version >> 16),
                   (unsigned)((f.h.version >> 8) & 0xFFu), (unsigned)(f.h.version & 0xFFu));
    xx_buf_appendf(out, "; RAMSTART 0x%X, EXTSTART 0x%X, ENDMEM 0x%X, stack 0x%X, start function 0x%X, decoding table 0x%X, checksum 0x%08X\n",
                   (unsigned)f.h.ram_start, (unsigned)f.h.ext_start, (unsigned)f.h.end_mem, (unsigned)f.h.stack_size, (unsigned)f.h.start_func,
                   (unsigned)f.h.decoding_table, (unsigned)f.h.checksum);

    f.known = (uint8_t *)xx_mem_alloc(f.size);
    if (!f.known) return XXBYTE_STATUS_OUT_OF_MEMORY;
    memset(f.known, 0, f.size);
    if (!gl_add(&f, f.h.start_func)) goto oom;
    /* a worklist: each function adds its constant call targets and the
     * function after it (after zero padding) */
    for (i = 0; i < f.count; ++i) {
        uint32_t code = 0, end = 0, next;
        int r = gl_function(&f, f.starts[i], &code, &end, 0, 1);
        if (r < 0) goto oom;
        if (r == 0) continue;
        next = end;
        while (next < f.size && f.data[next] == 0) ++next;
        if (next < f.size && !f.known[next] && gl_function(&f, next, &code, &end, 1, 0) == 1 && !gl_add(&f, next)) goto oom;
    }
    if (f.count) qsort(f.starts, f.count, sizeof(uint32_t), cmp_u32);
    xx_buf_appendf(out, "\n; %u function%s\n", (unsigned)f.count, f.count == 1 ? "" : "s");
    for (i = 0; i < f.count; ++i) {
        uint32_t code = 0, end = 0;
        if (gl_function(&f, f.starts[i], &code, &end, 0, 0) != 1) {
            xx_buf_appendf(out, "\n; 0x%X: not a function\n", (unsigned)f.starts[i]);
            continue;
        }
        if (i + 1 < f.count && end > f.starts[i + 1]) end = f.starts[i + 1];
        st = gl_list_function(&f, f.starts[i], code, end, listing_flags, out);
        if (st != XXBYTE_STATUS_OK) goto done;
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
