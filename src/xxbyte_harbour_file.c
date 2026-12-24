/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Harbour container listings (see xxbyte_harbour.h): HRB files, and a scan
 * for p-code functions in any other file (executables, libraries, objects).
 * The HRB layout was taken from files the Harbour 3.2 compiler writes:
 *   "\xC0HRB", u16 version (2),
 *   u32 symbol count, per symbol: name NUL, u8 scope flags, u8 kind
 *     (0 no function, 1 function of the module, 2 external, 3 deferred),
 *   u32 function count, per function: name NUL, u32 length, the p-code.
 */

#include "xxbyte_harbour_internal.h"

#include "xxbyte/xxbyte_xxfc.h"

#include <xxfclib/memory/xx_memory.h>

#if XXBYTE_USE_HARBOUR

#define HB_MAX_SYMBOLS 0x1000000u
#define HB_MAX_DEPTH 256u
#define HB_SCAN_MIN 7u

typedef struct hrb_symbol {
    const char *name;
    uint8_t scope;
    uint8_t kind;
} hrb_symbol;

typedef struct hrb_module {
    hrb_symbol *symbols;
    uint32_t symbol_count;
} hrb_module;

/* ---- function validation ---- */

static void set_bit(uint8_t *bits, size_t i)
{
    bits[i >> 3] |= (uint8_t)(1u << (i & 7u));
}

static int get_bit(const uint8_t *bits, size_t i)
{
    return (bits[i >> 3] >> (i & 7u)) & 1u;
}

static int decode_at(const uint8_t *code, size_t size, size_t at, xxbyte_instruction *insn)
{
    memset(insn, 0, sizeof(*insn));
    insn->family = XXBYTE_FAMILY_HARBOUR;
    insn->mode = XXBYTE_HARBOUR_MODE_V3;
    insn->address = at;
    insn->code = code + at;
    return xxbyte_harbour_decode_one(code + at, size - at, at, insn) == XXBYTE_STATUS_OK && insn->size;
}

/* Walks code[0..size): returns the end of the function (just after the
 * endproc that closes it), or 0. With whole set, the function must be all
 * of code[0..size). */
static size_t walk(const uint8_t *code, size_t size, int whole)
{
    size_t stack[HB_MAX_DEPTH], at = 0, end = 0, i;
    uint32_t depth = 0;
    uint64_t far_target = 0;
    uint8_t *starts;
    xxbyte_instruction insn;
    int ok = 0;

    if (!size) return 0;
    starts = (uint8_t *)xx_mem_alloc(size / 8u + 1u);
    if (!starts) return 0;
    memset(starts, 0, size / 8u + 1u);
    while (at < size) {
        uint8_t op;
        if (depth && at == stack[depth - 1]) --depth;
        if (!decode_at(code, size, at, &insn)) break;
        op = code[at];
        set_bit(starts, at);
        if (op == HB_OP_PUSHBLOCK || op == HB_OP_PUSHBLOCKSHORT || op == HB_OP_PUSHBLOCKLARGE) {
            uint64_t bend = (uint64_t)insn.operands[0].value;
            if (depth == HB_MAX_DEPTH || bend > size || (depth && bend > stack[depth - 1])) break;
            stack[depth++] = (size_t)bend;
        }
        for (i = 0; i < insn.operand_count; ++i) {
            const xxbyte_operand *o = &insn.operands[i];
            if (o->type == XXBYTE_OPERAND_BRANCH && op != HB_OP_PUSHBLOCK && op != HB_OP_PUSHBLOCKSHORT && op != HB_OP_PUSHBLOCKLARGE) {
                if (o->value < 0 || (uint64_t)o->value >= size) goto done;
                if ((uint64_t)o->value > far_target) far_target = (uint64_t)o->value;
            }
        }
        if (op == HB_OP_SWITCH) {
            for (i = 0; i < insn.table_count; ++i) {
                xxbyte_harbour_case c;
                if (xxbyte_harbour_switch_case(&insn, (uint32_t)i, &c) != XXBYTE_STATUS_OK || c.target >= size) goto done;
                if (c.target > far_target) far_target = c.target;
            }
        }
        at += insn.size;
        if (depth && at > stack[depth - 1]) break;
        if (depth && at == stack[depth - 1] && op != HB_OP_ENDBLOCK) break;
        if (op == HB_OP_ENDPROC && !depth && far_target < at && (!whole || at == size)) {
            end = at;
            ok = 1;
            break;
        }
    }
done:
    if (ok) {
        /* every jump lands on an instruction */
        size_t p = 0;
        while (p < end && ok) {
            decode_at(code, end, p, &insn);
            for (i = 0; i < insn.operand_count && ok; ++i) {
                const xxbyte_operand *o = &insn.operands[i];
                uint8_t op = code[p];
                if (o->type == XXBYTE_OPERAND_BRANCH && op != HB_OP_PUSHBLOCK && op != HB_OP_PUSHBLOCKSHORT && op != HB_OP_PUSHBLOCKLARGE &&
                    !get_bit(starts, (size_t)o->value))
                    ok = 0;
            }
            if (code[p] == HB_OP_SWITCH)
                for (i = 0; i < insn.table_count && ok; ++i) {
                    xxbyte_harbour_case c;
                    if (xxbyte_harbour_switch_case(&insn, (uint32_t)i, &c) != XXBYTE_STATUS_OK || !get_bit(starts, (size_t)c.target)) ok = 0;
                }
            p += insn.size;
        }
    }
    xx_mem_free(starts);
    return ok ? end : 0;
}

int xxbyte_harbour_function_valid(const uint8_t *code, size_t size)
{
    return code && size && walk(code, size, 1) == size;
}

size_t xxbyte_harbour_function_length(const uint8_t *code, size_t size, size_t limit)
{
    if (!code || !size) return 0;
    return walk(code, size < limit ? size : limit, 0);
}

/* ---- HRB ---- */

static size_t hrb_resolver(void *context, const xxbyte_instruction *insn, uint32_t index, char *buffer, size_t buffer_size)
{
    const hrb_module *m = (const hrb_module *)context;
    const xxbyte_operand *op = &insn->operands[index];
    const char *text;
    size_t n;
    if (op->type != XXBYTE_OPERAND_INDEX || op->kind != XXBYTE_HARBOUR_INDEX_SYMBOL || op->value < 0 || (uint64_t)op->value >= m->symbol_count) return 0;
    text = m->symbols[op->value].name;
    n = strlen(text);
    if (buffer_size) {
        size_t c = n < buffer_size - 1 ? n : buffer_size - 1;
        memcpy(buffer, text, c);
        buffer[c] = 0;
    }
    return n;
}

static void put_scope(xx_buf_t *out, uint8_t scope)
{
    static const char *const names[8] = {"public", "static", "first", "init", "exit", "message", NULL, "memvar"};
    uint32_t i;
    int any = 0;
    for (i = 0; i < 8; ++i) {
        if (!(scope & (1u << i))) continue;
        if (any) xx_buf_append_char(out, ' ');
        if (names[i]) xx_buf_append_str(out, names[i]);
        else xx_buf_appendf(out, "0x%02X", 1u << i);
        any = 1;
    }
    if (!any) xx_buf_append_char(out, '-');
}

static const char *kind_name(uint8_t kind)
{
    switch (kind) {
        case 0: return "symbol";
        case 1: return "function";
        case 2: return "extern";
        case 3: return "deferred";
        default: return NULL;
    }
}

/* Name at data[*pos] (NUL-terminated inside data). */
static const char *hrb_name(const uint8_t *data, size_t size, size_t *pos)
{
    const uint8_t *z;
    const char *s;
    if (*pos >= size) return NULL;
    z = (const uint8_t *)memchr(data + *pos, 0, size - *pos);
    if (!z) return NULL;
    s = (const char *)(data + *pos);
    *pos = (size_t)(z - data) + 1u;
    return s;
}

static void put_name(xx_buf_t *out, const char *name)
{
    xxbyte_harbour_put_string(out, (const uint8_t *)name, strlen(name));
}

static xxbyte_status hrb_list(const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    hrb_module m;
    size_t pos = 6;
    uint32_t i, nsym, nfunc, version;
    xxbyte_status st = XXBYTE_STATUS_OK;

    memset(&m, 0, sizeof(m));
    if (size < 10) return XXBYTE_STATUS_TRUNCATED;
    version = xxbyte_u16le(data + 4);
    if (version != 2) return XXBYTE_STATUS_UNSUPPORTED_FORMAT;
    nsym = xxbyte_u32le(data + pos);
    pos += 4;
    /* every symbol takes at least 3 bytes */
    if (nsym > HB_MAX_SYMBOLS || nsym > (size - pos) / 3u) return XXBYTE_STATUS_TRUNCATED;
    m.symbols = (hrb_symbol *)xx_mem_alloc(sizeof(hrb_symbol) * (nsym ? nsym : 1u));
    if (!m.symbols) return XXBYTE_STATUS_OUT_OF_MEMORY;
    for (i = 0; i < nsym; ++i) {
        const char *name = hrb_name(data, size, &pos);
        if (!name || pos + 2u > size) {
            xx_mem_free(m.symbols);
            return XXBYTE_STATUS_TRUNCATED;
        }
        m.symbols[i].name = name;
        m.symbols[i].scope = data[pos];
        m.symbols[i].kind = data[pos + 1];
        pos += 2;
    }
    m.symbol_count = nsym;
    if (pos + 4u > size) {
        xx_mem_free(m.symbols);
        return XXBYTE_STATUS_TRUNCATED;
    }
    nfunc = xxbyte_u32le(data + pos);
    pos += 4;
    xx_buf_appendf(out, "; Harbour HRB version %u: %u symbols, %u functions\n", version, nsym, nfunc);
    for (i = 0; i < nsym; ++i) {
        const char *k = kind_name(m.symbols[i].kind);
        xx_buf_appendf(out, "; symbol %u ", i);
        put_name(out, m.symbols[i].name);
        xx_buf_append_str(out, " (");
        put_scope(out, m.symbols[i].scope);
        if (k) xx_buf_appendf(out, ") %s\n", k);
        else xx_buf_appendf(out, ") kind %u\n", (unsigned)m.symbols[i].kind);
    }
    for (i = 0; i < nfunc && st == XXBYTE_STATUS_OK; ++i) {
        const char *name = hrb_name(data, size, &pos);
        uint32_t len;
        if (!name || pos + 4u > size) {
            st = XXBYTE_STATUS_TRUNCATED;
            break;
        }
        len = xxbyte_u32le(data + pos);
        pos += 4;
        xx_buf_append_str(out, "\n; function ");
        put_name(out, name);
        xx_buf_appendf(out, " (offset 0x%llX, %u bytes)\n", (unsigned long long)pos, len);
        if (len > size - pos) {
            st = XXBYTE_STATUS_TRUNCATED;
            break;
        }
        st = xxbyte_disasm_buf(XXBYTE_FAMILY_HARBOUR, XXBYTE_HARBOUR_MODE_V3, data + pos, len, 0, listing_flags,
                               (listing_flags & XXBYTE_LISTING_EXACT) ? NULL : hrb_resolver, &m, out);
        pos += len;
    }
    xx_mem_free(m.symbols);
    if (st == XXBYTE_STATUS_OK && !xx_buf_ok(out)) st = XXBYTE_STATUS_OUT_OF_MEMORY;
    return st;
}

/* ---- scan ---- */

static int scan_frame(uint8_t op)
{
    return op == HB_OP_FRAME || op == HB_OP_VFRAME || op == HB_OP_LARGEFRAME || op == HB_OP_LARGEVFRAME;
}

/* Opcodes the compiler puts first in a function (functions starting with
 * a line number or another opcode are not looked for: too many false hits). */
static int scan_start(const uint8_t *data, size_t pos, size_t size)
{
    uint8_t op = data[pos];
    if (op == HB_OP_SFRAME || op == HB_OP_MODULENAME || op == HB_OP_STATICS) return 1;
    if (!scan_frame(op)) return 0;
    /* the compiler never puts two frames in a row: the first is other data */
    {
        size_t next = pos + (op == HB_OP_FRAME || op == HB_OP_VFRAME ? 3u : 4u);
        if (next < size && scan_frame(data[next])) return 0;
    }
    return 1;
}

/* What the compiler writes, as a filter for the scan:
 *  - frames, sframe and statics come only first in a function (a candidate
 *    with one further in is other data running into a real function);
 *  - a module name is "file:function" text;
 *  - in a function with line numbers the second p-code is a line number,
 *    a debug name, sframe or parameter after a frame, a line number or
 *    module name after sframe, sframe or endproc after statics; one
 *    without line numbers is at least 12 bytes; sframe symbols are small. */
static int scan_plausible(const uint8_t *code, size_t len)
{
    size_t at = 0, index = 0;
    int lines = 0;
    uint8_t first = code[0], second = 0;
    while (at < len) {
        xxbyte_instruction insn;
        uint8_t op = code[at];
        if (index >= 1 && (scan_frame(op) || op == HB_OP_STATICS)) return 0;
        if (index >= 3 && op == HB_OP_SFRAME) return 0;
        if (!decode_at(code, len, at, &insn)) return 0;
        if (op == HB_OP_LINE) lines = 1;
        if (op == HB_OP_MODULENAME) {
            size_t i, colon = 0;
            for (i = at + 1; i + 1 < at + insn.size; ++i) {
                if (code[i] < 0x20 || code[i] == 0x7F) return 0;
                if (code[i] == ':') colon = 1;
            }
            if (!colon) return 0;
        }
        if (op == HB_OP_SFRAME && (code[at + 1] | (code[at + 2] << 8)) >= 0x1000) return 0;
        if (index == 1) second = op;
        at += insn.size;
        ++index;
    }
    if (first == HB_OP_STATICS) return second == HB_OP_SFRAME || second == HB_OP_ENDPROC;
    if (!lines) return len >= 12;
    if (first == HB_OP_SFRAME) return second == HB_OP_LINE || second == HB_OP_MODULENAME;
    if (scan_frame(first))
        return second == HB_OP_LINE || second == HB_OP_MODULENAME || second == HB_OP_SFRAME || second == HB_OP_PARAMETER || second == HB_OP_LOCALNAME ||
               second == HB_OP_STATICNAME;
    return 1;
}

static xxbyte_status scan_list(const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    size_t pos = 0, found = 0;
    xxbyte_status st = XXBYTE_STATUS_OK;
    xx_buf_append_str(out, "; Harbour p-code scan\n");
    while (pos < size && st == XXBYTE_STATUS_OK) {
        size_t len;
        if (!scan_start(data, pos, size)) {
            ++pos;
            continue;
        }
        len = xxbyte_harbour_function_length(data + pos, size - pos, (size_t)16u * 1024u * 1024u);
        if (len < HB_SCAN_MIN) {
            ++pos;
            continue;
        }
        /* a start inside the first instruction that ends at the same
           endproc is the real one: the earlier bytes are other data */
        {
            size_t q, first = data[pos] == HB_OP_FRAME || data[pos] == HB_OP_VFRAME || data[pos] == HB_OP_SFRAME ? 3u : data[pos] == HB_OP_MODULENAME ? 1u : 4u;
            if (data[pos] == HB_OP_STATICS) first = 5u;
            for (q = pos + 1; q < pos + first && q < size; ++q) {
                if (scan_start(data, q, size) &&
                    xxbyte_harbour_function_length(data + q, size - q, (size_t)16u * 1024u * 1024u) == pos + len - q) {
                    len = pos + len - q;
                    pos = q;
                    break;
                }
            }
        }
        if (!scan_plausible(data + pos, len)) {
            ++pos;
            continue;
        }
        xx_buf_appendf(out, "\n; function at 0x%llX (%llu bytes)\n", (unsigned long long)pos, (unsigned long long)len);
        st = xxbyte_disasm_buf(XXBYTE_FAMILY_HARBOUR, XXBYTE_HARBOUR_MODE_V3, data + pos, len, pos, listing_flags, NULL, NULL, out);
        ++found;
        pos += len;
    }
    if (st == XXBYTE_STATUS_OK) xx_buf_appendf(out, "\n; %llu functions\n", (unsigned long long)found);
    if (st == XXBYTE_STATUS_OK && !xx_buf_ok(out)) st = XXBYTE_STATUS_OUT_OF_MEMORY;
    if (st == XXBYTE_STATUS_OK && !found) st = XXBYTE_STATUS_INVALID_INSTRUCTION;
    return st;
}

xxbyte_status xxbyte_harbour_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    if (mode != XXBYTE_MODE_AUTO && mode != XXBYTE_HARBOUR_MODE_V3) return XXBYTE_STATUS_UNSUPPORTED_MODE;
    if (size >= 4 && data[0] == 0xC0 && data[1] == 'H' && data[2] == 'R' && data[3] == 'B') return hrb_list(data, size, listing_flags, out);
    return scan_list(data, size, listing_flags, out);
}

#endif
