/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Z-machine code (story file versions 1-8). One instruction per decode:
 * the long, short, variable and extended forms, the operand types, the
 * operands, the store byte, the branch and the inline text of print and
 * print_ret. The text syntax is described in xxbyte_zmachine.h.
 */

#include "xxbyte_zmachine_internal.h"

#include <stdlib.h>

#if XXBYTE_USE_ZMACHINE

#define ZM_MAX_TEXT_WORDS 65536u

static xxbyte_status zm_check_mode(uint32_t mode)
{
    return mode >= XXBYTE_ZMACHINE_VERSION_MIN && mode <= XXBYTE_ZMACHINE_VERSION_MAX ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static void add_op(xxbyte_instruction *insn, uint8_t type, uint16_t flags, uint32_t size, int64_t value)
{
    xxbyte_operand *op = &insn->operands[insn->operand_count++];
    op->type = type;
    op->kind = 0;
    op->flags = flags;
    op->size = size;
    op->value = value;
}

static int zm_form_of(uint32_t version, const uint8_t *code)
{
    uint8_t b = code[0];
    if (b == 0xBE && version >= 5) return XXBYTE_ZMACHINE_FORM_EXTENDED;
    if (b >= 0xC0) return XXBYTE_ZMACHINE_FORM_VARIABLE;
    if (b >= 0x80) return XXBYTE_ZMACHINE_FORM_SHORT;
    return XXBYTE_ZMACHINE_FORM_LONG;
}

static xxbyte_status zm_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    uint8_t types[8];
    uint32_t ntypes = 0, op_class, number, id, i, pos = 1, nops = 0;
    int form = zm_form_of(mode, code);
    const xxbyte_zm_op *op;
    uint8_t b = code[0];
    (void)context;
    switch (form) {
        case XXBYTE_ZMACHINE_FORM_EXTENDED:
            if (code_size < 2) return XXBYTE_STATUS_TRUNCATED;
            op_class = XXBYTE_ZMACHINE_CLASS_EXT;
            number = code[1];
            pos = 2;
            break;
        case XXBYTE_ZMACHINE_FORM_VARIABLE:
            op_class = (b & 0x20) ? XXBYTE_ZMACHINE_CLASS_VAR : XXBYTE_ZMACHINE_CLASS_2OP;
            number = b & 0x1Fu;
            break;
        case XXBYTE_ZMACHINE_FORM_SHORT:
            number = b & 0x0Fu;
            if (((b >> 4) & 3u) == 3u) {
                op_class = XXBYTE_ZMACHINE_CLASS_0OP;
            } else {
                op_class = XXBYTE_ZMACHINE_CLASS_1OP;
                types[0] = (uint8_t)((b >> 4) & 3u);
                nops = 1;
            }
            break;
        default:
            op_class = XXBYTE_ZMACHINE_CLASS_2OP;
            number = b & 0x1Fu;
            types[0] = (b & 0x40) ? 2u : 1u;
            types[1] = (b & 0x20) ? 2u : 1u;
            nops = 2;
            break;
    }
    id = xxbyte_zm_lookup(mode, op_class, number);
    if (!id) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    op = &xxbyte_zm_ops[id];
    if (form == XXBYTE_ZMACHINE_FORM_VARIABLE || form == XXBYTE_ZMACHINE_FORM_EXTENDED) {
        uint32_t nbytes = (op_class == XXBYTE_ZMACHINE_CLASS_VAR && (number == 12 || number == 26)) ? 2u : 1u, k;
        int omitted = 0;
        if (code_size < pos + nbytes) return XXBYTE_STATUS_TRUNCATED;
        for (k = 0; k < nbytes; ++k) {
            uint8_t t = code[pos + k];
            int sh;
            for (sh = 6; sh >= 0; sh -= 2) {
                uint8_t f = (uint8_t)((t >> sh) & 3u);
                if (f == 3) omitted = 1;
                else if (omitted) return XXBYTE_STATUS_INVALID_INSTRUCTION;
                else types[ntypes++] = f;
            }
        }
        pos += nbytes;
        nops = ntypes;
    }
    insn->opcode = form == XXBYTE_ZMACHINE_FORM_EXTENDED ? (0xBE00u | number) : b;
    insn->id = id;
    insn->mnemonic = op->name;
    insn->group = op->group;
    for (i = 0; i < nops; ++i) {
        uint16_t flags = (i == 0 && op->varref) ? (uint16_t)XXBYTE_ZMACHINE_OPERAND_FLAG_VARREF : 0u;
        if (types[i] == 0) {
            if (code_size < pos + 2u) return XXBYTE_STATUS_TRUNCATED;
            add_op(insn, XXBYTE_OPERAND_IMMEDIATE, flags, 2, (int64_t)((uint32_t)code[pos] << 8 | code[pos + 1]));
            pos += 2;
        } else {
            if (code_size < pos + 1u) return XXBYTE_STATUS_TRUNCATED;
            add_op(insn, types[i] == 2 ? XXBYTE_OPERAND_REGISTER : XXBYTE_OPERAND_IMMEDIATE, flags, 1, code[pos]);
            pos += 1;
        }
    }
    if (op->role == XXBYTE_ZMACHINE_ROLE_JUMP && insn->operand_count == 1 && insn->operands[0].type == XXBYTE_OPERAND_IMMEDIATE) {
        xxbyte_operand *j = &insn->operands[0];
        int64_t off = j->size == 2 ? (int64_t)(int16_t)(uint16_t)j->value : j->value;
        j->type = XXBYTE_OPERAND_BRANCH;
        j->value = (int64_t)(address + pos) + off - 2;
    }
    if (op->store) {
        if (code_size < pos + 1u) return XXBYTE_STATUS_TRUNCATED;
        if (insn->operand_count < XXBYTE_MAX_OPERANDS) add_op(insn, XXBYTE_OPERAND_REGISTER, XXBYTE_ZMACHINE_OPERAND_FLAG_STORE, 1, code[pos]);
        pos += 1;
    }
    if (op->branch) {
        uint8_t b1;
        int64_t off;
        uint32_t len;
        uint16_t flags;
        if (code_size < pos + 1u) return XXBYTE_STATUS_TRUNCATED;
        b1 = code[pos];
        if (b1 & 0x40) {
            off = b1 & 0x3F;
            len = 1;
        } else {
            uint32_t raw;
            if (code_size < pos + 2u) return XXBYTE_STATUS_TRUNCATED;
            raw = ((uint32_t)(b1 & 0x3Fu) << 8) | code[pos + 1];
            off = (raw & 0x2000u) ? (int64_t)raw - 0x4000 : (int64_t)raw;
            len = 2;
        }
        pos += len;
        flags = (b1 & 0x80) ? 0u : (uint16_t)XXBYTE_ZMACHINE_OPERAND_FLAG_BRANCH_FALSE;
        if (off == 0 || off == 1) add_op(insn, XXBYTE_OPERAND_IMMEDIATE, (uint16_t)(flags | XXBYTE_ZMACHINE_OPERAND_FLAG_RETURN), len, off);
        else add_op(insn, XXBYTE_OPERAND_BRANCH, flags, len, (int64_t)(address + pos) + off - 2);
    }
    if (op->text) {
        uint32_t words = 0;
        insn->table_offset = pos;
        for (;;) {
            if (code_size < pos + 2u) return XXBYTE_STATUS_TRUNCATED;
            ++words;
            pos += 2;
            if (code[pos - 2] & 0x80) break;
            if (words >= ZM_MAX_TEXT_WORDS) return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
        insn->table_count = words;
    }
    insn->size = pos;
    return XXBYTE_STATUS_OK;
}

/* ---- text ---- */

static int zm_in_alphabet(uint32_t version, uint32_t a, uint16_t c, uint32_t *z)
{
    const char *t = version == 1 ? xxbyte_zm_alphabet_v1[a] : xxbyte_zm_alphabet[a];
    uint32_t i;
    for (i = (a == 2 ? 1u : 0u); i < 26; ++i) {
        char ch = t[i];
        if (ch == '\n' ? c == 13 : (uint16_t)(unsigned char)ch == c) {
            *z = i + 6u;
            return 1;
        }
    }
    return 0;
}

xxbyte_status xxbyte_zmachine_encode_text(uint32_t mode, const uint16_t *zscii, size_t count, uint16_t *words, size_t capacity, size_t *word_count)
{
    size_t i, n = 0, need, w;
    uint8_t zc[3];
    uint32_t nz = 0;
    uint32_t s1 = mode <= 2 ? 2u : 4u, s2 = mode <= 2 ? 3u : 5u;
    if ((!zscii && count) || !word_count || (!words && capacity)) return XXBYTE_STATUS_INVALID_ARGUMENT;
    if (zm_check_mode(mode) != XXBYTE_STATUS_OK) return XXBYTE_STATUS_UNSUPPORTED_MODE;
    /* first pass: count Z-characters */
    for (i = 0; i < count; ++i) {
        uint16_t c = zscii[i];
        uint32_t z;
        if (c > 1023) return XXBYTE_STATUS_INVALID_ARGUMENT;
        if (c == 32 || (mode == 1 && c == 13) || zm_in_alphabet(mode, 0, c, &z)) n += 1;
        else if (zm_in_alphabet(mode, 1, c, &z) || zm_in_alphabet(mode, 2, c, &z)) n += 2;
        else n += 4;
    }
    need = n ? (n + 2) / 3 : 1;
    *word_count = need;
    if (capacity < need) return XXBYTE_STATUS_OUT_OF_MEMORY;
    w = 0;
#define ZM_PUT(v)                                                                                               \
    do {                                                                                                        \
        zc[nz++] = (uint8_t)(v);                                                                                \
        if (nz == 3) {                                                                                          \
            words[w++] = (uint16_t)((uint32_t)zc[0] << 10 | (uint32_t)zc[1] << 5 | zc[2]);                       \
            nz = 0;                                                                                             \
        }                                                                                                       \
    } while (0)
    for (i = 0; i < count; ++i) {
        uint16_t c = zscii[i];
        uint32_t z;
        if (c == 32) ZM_PUT(0);
        else if (mode == 1 && c == 13) ZM_PUT(1);
        else if (zm_in_alphabet(mode, 0, c, &z)) ZM_PUT(z);
        else if (zm_in_alphabet(mode, 1, c, &z)) {
            ZM_PUT(s1);
            ZM_PUT(z);
        } else if (zm_in_alphabet(mode, 2, c, &z)) {
            ZM_PUT(s2);
            ZM_PUT(z);
        } else {
            ZM_PUT(s2);
            ZM_PUT(6);
            ZM_PUT((c >> 5) & 31u);
            ZM_PUT(c & 31u);
        }
    }
    if (n == 0) {
        ZM_PUT(5);
        ZM_PUT(5);
        ZM_PUT(5);
    }
    while (nz > 0 && nz < 3) ZM_PUT(5); /* pad the last word with 5 */
#undef ZM_PUT
    words[need - 1] |= 0x8000u;
    return XXBYTE_STATUS_OK;
}

int xxbyte_zm_text_plain(uint32_t version, const uint8_t *text, uint32_t count, uint16_t *out, size_t capacity, size_t *out_count)
{
    uint32_t j, total = 3u * count, lock = 0, temp = 3;
    int plain = 1;
    size_t n = 0;
#define ZM_Z(j) ((((uint32_t)text[2u * ((j) / 3u)] << 8 | text[2u * ((j) / 3u) + 1u]) >> (10u - 5u * ((j) % 3u))) & 31u)
#define ZM_OUT(c)                     \
    do {                              \
        if (n < capacity) out[n] = (c); \
        ++n;                          \
    } while (0)
    for (j = 0; j < total; ++j) {
        uint32_t z = ZM_Z(j), a = temp != 3 ? temp : lock;
        if (z == 0) {
            ZM_OUT(32);
            temp = 3;
            continue;
        }
        if (version >= 3 && z <= 3) {
            plain = 0;
            temp = 3;
            ++j; /* the abbreviation index */
            continue;
        }
        if (version >= 3 && (z == 4 || z == 5)) {
            if (temp != 3) plain = 0;
            temp = z - 3u;
            continue;
        }
        if (version <= 2 && z == 1) {
            if (version == 1) ZM_OUT(13);
            else {
                plain = 0;
                ++j;
            }
            temp = 3;
            continue;
        }
        if (version <= 2 && (z == 2 || z == 3)) {
            if (temp != 3) plain = 0;
            temp = (lock + (z == 2 ? 1u : 2u)) % 3u;
            continue;
        }
        if (version <= 2 && (z == 4 || z == 5)) {
            lock = (lock + (z == 4 ? 1u : 2u)) % 3u;
            temp = 3;
            continue;
        }
        temp = 3;
        if (a == 2 && z == 6) {
            if (j + 2 >= total) {
                plain = 0;
                break;
            }
            ZM_OUT((uint16_t)(ZM_Z(j + 1) << 5 | ZM_Z(j + 2)));
            j += 2;
            continue;
        }
        {
            const char *t = version == 1 ? xxbyte_zm_alphabet_v1[a] : xxbyte_zm_alphabet[a];
            char ch = t[z - 6];
            ZM_OUT(ch == '\n' ? 13 : (uint16_t)(unsigned char)ch);
        }
    }
#undef ZM_Z
#undef ZM_OUT
    if (j > total) plain = 0; /* an abbreviation index past the end */
    *out_count = n;
    return plain;
}

/* ---- text output ---- */

static int put_var(xxbyte_fmt *fmt, uint32_t v)
{
    if (v == 0) return xxbyte_fmt_str(fmt, "sp");
    if (v < 16) return xxbyte_fmt_printf(fmt, "local%u", (unsigned)(v - 1u));
    return xxbyte_fmt_printf(fmt, "g%02x", (unsigned)(v - 16u));
}

static int put_hex(xxbyte_fmt *fmt, int64_t v)
{
    if (v < 0) return xxbyte_fmt_printf(fmt, "-0x%llX", (unsigned long long)(0 - (uint64_t)v));
    return xxbyte_fmt_printf(fmt, "0x%llX", (unsigned long long)v);
}

static int put_text(xxbyte_fmt *fmt, const xxbyte_instruction *insn)
{
    const uint8_t *t = insn->code + insn->table_offset;
    uint32_t n = insn->table_count, i;
    uint16_t *z, *w;
    size_t zc = 0, wc = 0, cap = (size_t)n * 3u;
    int ok = 1, canonical = 0;
    z = (uint16_t *)malloc((cap + 1u) * sizeof(uint16_t));
    w = (uint16_t *)malloc(((size_t)n + 1u) * sizeof(uint16_t));
    if (!z || !w) {
        free(z);
        free(w);
        return 0;
    }
    if (xxbyte_zm_text_plain(insn->mode, t, n, z, cap, &zc) && zc <= cap &&
        xxbyte_zmachine_encode_text(insn->mode, z, zc, w, n, &wc) == XXBYTE_STATUS_OK && wc == n) {
        canonical = 1;
        for (i = 0; i < n; ++i)
            if (w[i] != (uint16_t)((uint32_t)t[2 * i] << 8 | t[2 * i + 1])) canonical = 0;
    }
    if (canonical) {
        ok = xxbyte_fmt_str(fmt, " \"");
        for (i = 0; ok && i < zc; ++i) {
            uint16_t c = z[i];
            if (c == 13) ok = xxbyte_fmt_str(fmt, "\\n");
            else if (c == '"' || c == '\\') ok = xxbyte_fmt_char(fmt, '\\') && xxbyte_fmt_char(fmt, (char)c);
            else if (c >= 32 && c <= 126) ok = xxbyte_fmt_char(fmt, (char)c);
            else ok = xxbyte_fmt_printf(fmt, "\\{%u}", (unsigned)c);
        }
        if (ok) ok = xxbyte_fmt_char(fmt, '"');
    } else {
        ok = xxbyte_fmt_str(fmt, " [");
        for (i = 0; ok && i < n; ++i) ok = xxbyte_fmt_printf(fmt, "%s0x%04X", i ? ", " : "", (unsigned)((uint32_t)t[2 * i] << 8 | t[2 * i + 1]));
        if (ok) ok = xxbyte_fmt_char(fmt, ']');
    }
    free(z);
    free(w);
    return ok;
}

static int zm_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    const xxbyte_zm_op *op = &xxbyte_zm_ops[insn->id];
    uint32_t i, shown = 0, large = 0, nvalues = 0;
    int form = zm_form_of(insn->mode, insn->code);
    for (i = 0; i < insn->operand_count; ++i) {
        const xxbyte_operand *o = &insn->operands[i];
        if (o->flags & XXBYTE_ZMACHINE_OPERAND_FLAG_STORE) break;
        if (o->type == XXBYTE_OPERAND_BRANCH && op->role != XXBYTE_ZMACHINE_ROLE_JUMP) break;
        if ((o->flags & XXBYTE_ZMACHINE_OPERAND_FLAG_RETURN)) break;
        ++nvalues;
        if (o->size == 2) ++large;
    }
    if (form == XXBYTE_ZMACHINE_FORM_VARIABLE && op->op_class == XXBYTE_ZMACHINE_CLASS_2OP && nvalues == 2 && large == 0 && !xxbyte_fmt_str(fmt, ".v")) return 0;
    for (i = 0; i < nvalues; ++i) {
        const xxbyte_operand *o = &insn->operands[i];
        int r;
        if (!xxbyte_fmt_str(fmt, shown++ ? ", " : " ")) return 0;
        if (o->type == XXBYTE_OPERAND_REGISTER) {
            if ((o->flags & XXBYTE_ZMACHINE_OPERAND_FLAG_VARREF) && !xxbyte_fmt_char(fmt, '[')) return 0;
            if (!put_var(fmt, (uint32_t)o->value)) return 0;
            if ((o->flags & XXBYTE_ZMACHINE_OPERAND_FLAG_VARREF) && !xxbyte_fmt_char(fmt, ']')) return 0;
            continue;
        }
        if (o->type == XXBYTE_OPERAND_BRANCH) {
            r = xxbyte_fmt_resolve(fmt, insn, i);
            if (r < 0) return 0;
            if (r == 0 && !put_hex(fmt, o->value)) return 0;
            if (o->size == 1 && !xxbyte_fmt_str(fmt, ":1")) return 0;
            continue;
        }
        if (o->flags & XXBYTE_ZMACHINE_OPERAND_FLAG_VARREF) {
            if (o->value < 256) {
                if (!put_var(fmt, (uint32_t)o->value)) return 0;
                if (o->size == 2 && !xxbyte_fmt_str(fmt, ":2")) return 0;
            } else if (!xxbyte_fmt_printf(fmt, "%lld", (long long)o->value)) {
                return 0;
            }
            continue;
        }
        if (i == 0 && (op->role == XXBYTE_ZMACHINE_ROLE_CALL || op->role == XXBYTE_ZMACHINE_ROLE_PSTRING)) {
            r = xxbyte_fmt_resolve(fmt, insn, i);
            if (r < 0) return 0;
            if (r == 0 && !xxbyte_fmt_printf(fmt, "0x%llX", (unsigned long long)o->value)) return 0;
        } else {
            int64_t v = o->value;
            if (o->size == 2 && v >= 0x8000) v -= 0x10000;
            if (!xxbyte_fmt_printf(fmt, "%lld", (long long)v)) return 0;
        }
        if (o->size == 2 && o->value < 256 && !xxbyte_fmt_str(fmt, ":2")) return 0;
    }
    if (op->store) {
        uint32_t v = 0;
        if (xxbyte_zmachine_store_variable(insn, &v) != XXBYTE_STATUS_OK) return 0;
        if (!xxbyte_fmt_str(fmt, " -> ") || !put_var(fmt, v)) return 0;
    }
    if (op->branch) {
        const xxbyte_operand *o = &insn->operands[insn->operand_count - 1];
        if (!xxbyte_fmt_str(fmt, (o->flags & XXBYTE_ZMACHINE_OPERAND_FLAG_BRANCH_FALSE) ? " ?~" : " ?")) return 0;
        if (o->flags & XXBYTE_ZMACHINE_OPERAND_FLAG_RETURN) {
            if (!xxbyte_fmt_str(fmt, o->value ? "rtrue" : "rfalse")) return 0;
            if (o->size == 2 && !xxbyte_fmt_str(fmt, ":2")) return 0;
        } else {
            int64_t off = o->value - (int64_t)(insn->address + insn->size) + 2;
            int r = xxbyte_fmt_resolve(fmt, insn, insn->operand_count - 1);
            if (r < 0) return 0;
            if (r == 0 && !put_hex(fmt, o->value)) return 0;
            if (o->size == 2 && off >= 0 && off <= 63 && !xxbyte_fmt_str(fmt, ":2")) return 0;
        }
    }
    if (op->text) return put_text(fmt, insn);
    return 1;
}

/* ---- public API ---- */

static void fill_info(uint32_t id, xxbyte_zmachine_opcode_info *info)
{
    const xxbyte_zm_op *o = &xxbyte_zm_ops[id];
    info->mnemonic = o->name;
    info->id = id;
    info->group = o->group;
    info->op_class = o->op_class;
    info->number = o->number;
    info->store = o->store;
    info->branch = o->branch;
    info->text = o->text;
    info->varref = o->varref;
    info->role = o->role;
    info->max_operands = (o->op_class == XXBYTE_ZMACHINE_CLASS_VAR && (o->number == 12 || o->number == 26)) ? 8u
                         : o->op_class == XXBYTE_ZMACHINE_CLASS_1OP                                         ? 1u
                         : o->op_class == XXBYTE_ZMACHINE_CLASS_0OP                                         ? 0u
                                                                                                            : 4u;
}

xxbyte_status xxbyte_zmachine_opcode_info_get(uint32_t mode, uint32_t op_class, uint32_t number, xxbyte_zmachine_opcode_info *info)
{
    uint32_t id;
    if (!info) return XXBYTE_STATUS_INVALID_ARGUMENT;
    memset(info, 0, sizeof(*info));
    if (zm_check_mode(mode) != XXBYTE_STATUS_OK) return XXBYTE_STATUS_UNSUPPORTED_MODE;
    id = xxbyte_zm_lookup(mode, op_class, number);
    if (!id) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    fill_info(id, info);
    return XXBYTE_STATUS_OK;
}

static int ieq(const char *a, const char *b)
{
    for (; *a && *b; ++a, ++b) {
        char x = *a >= 'A' && *a <= 'Z' ? (char)(*a + 32) : *a;
        char y = *b >= 'A' && *b <= 'Z' ? (char)(*b + 32) : *b;
        if (x != y) return 0;
    }
    return *a == *b;
}

xxbyte_status xxbyte_zmachine_find_opcode(uint32_t mode, const char *mnemonic, xxbyte_zmachine_opcode_info *info)
{
    uint32_t i;
    if (!mnemonic || !info) return XXBYTE_STATUS_INVALID_ARGUMENT;
    memset(info, 0, sizeof(*info));
    if (zm_check_mode(mode) != XXBYTE_STATUS_OK) return XXBYTE_STATUS_UNSUPPORTED_MODE;
    /* "save" and "restore" are 0OP before version 5 and EXT from 5 on;
     * "not" is 1OP before 5 and VAR from 5 on: the version selects one. */
    for (i = 1; i < xxbyte_zm_op_count; ++i) {
        const xxbyte_zm_op *o = &xxbyte_zm_ops[i];
        if (mode >= o->min_version && mode <= o->max_version && ieq(o->name, mnemonic)) {
            fill_info(i, info);
            return XXBYTE_STATUS_OK;
        }
    }
    return XXBYTE_STATUS_INVALID_INSTRUCTION;
}

static int zm_is(const xxbyte_instruction *insn)
{
    return insn && insn->family == XXBYTE_FAMILY_ZMACHINE && insn->code && insn->id != 0 && insn->id < xxbyte_zm_op_count &&
           zm_check_mode(insn->mode) == XXBYTE_STATUS_OK;
}

int xxbyte_zmachine_form(const xxbyte_instruction *instruction)
{
    if (!zm_is(instruction)) return -1;
    return zm_form_of(instruction->mode, instruction->code);
}

xxbyte_status xxbyte_zmachine_instruction_info(const xxbyte_instruction *instruction, xxbyte_zmachine_opcode_info *info)
{
    if (!info) return XXBYTE_STATUS_INVALID_ARGUMENT;
    memset(info, 0, sizeof(*info));
    if (!zm_is(instruction)) return XXBYTE_STATUS_INVALID_ARGUMENT;
    fill_info(instruction->id, info);
    return XXBYTE_STATUS_OK;
}

xxbyte_status xxbyte_zmachine_store_variable(const xxbyte_instruction *instruction, uint32_t *variable)
{
    const xxbyte_zm_op *op;
    uint32_t at;
    if (!variable || !zm_is(instruction)) return XXBYTE_STATUS_INVALID_ARGUMENT;
    op = &xxbyte_zm_ops[instruction->id];
    if (!op->store) return XXBYTE_STATUS_INVALID_ARGUMENT;
    at = instruction->size - 1u;
    if (op->branch) at -= instruction->operands[instruction->operand_count - 1].size;
    *variable = instruction->code[at];
    return XXBYTE_STATUS_OK;
}

const xxbyte_family_ops xxbyte_zmachine_ops = {
    XXBYTE_FAMILY_ZMACHINE, XXBYTE_ZMACHINE_MODE_DEFAULT, zm_check_mode, zm_decode, NULL, zm_format_operands, NULL, xxbyte_zmachine_list_file,
};

#endif
