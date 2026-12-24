/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Glulx code (Glulx VM specification 3.1.3). One instruction per decode:
 * the opcode number, the addressing-mode nibbles and the operand data. The
 * text syntax is described in xxbyte_glulx.h.
 */

#include "xxbyte_glulx_internal.h"

#include <string.h>

#if XXBYTE_USE_GLULX

static xxbyte_status gl_check_mode(uint32_t mode)
{
    return mode == XXBYTE_GLULX_MODE_DEFAULT ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static uint32_t rd(const uint8_t *p, uint32_t n)
{
    uint32_t v = 0, i;
    for (i = 0; i < n; ++i) v = (v << 8) | p[i];
    return v;
}

/* data bytes of an addressing mode; -1 for the unused modes */
static int gl_mode_size(uint32_t m)
{
    static const signed char sizes[16] = {0, 1, 2, 4, -1, 1, 2, 4, 0, 1, 2, 4, -1, 1, 2, 4};
    return sizes[m & 15u];
}

/* The opcode number at code and its encoded length (0 when truncated). */
static uint32_t gl_opcode(const uint8_t *code, size_t size, uint32_t *len)
{
    uint8_t b = code[0];
    if (b < 0x80) {
        *len = 1;
        return b;
    }
    if (b < 0xC0) {
        if (size < 2) {
            *len = 0;
            return 0;
        }
        *len = 2;
        return rd(code, 2) - 0x8000u;
    }
    if (size < 4) {
        *len = 0;
        return 0;
    }
    *len = 4;
    return rd(code, 4) - 0xC0000000u;
}

static uint32_t gl_opcode_len(uint32_t number)
{
    return number < 0x80 ? 1u : number < 0x4000 ? 2u : 4u;
}

/* Canonical (smallest) branch data width for a constant branch to target
 * from an instruction at address whose size is base + width: the first of
 * 1, 2, 4 whose offset fits and is not 0 or 1. */
static uint32_t gl_branch_width(uint64_t address, uint32_t base, uint32_t target)
{
    static const uint32_t widths[3] = {1, 2, 4};
    uint32_t k;
    for (k = 0; k < 3; ++k) {
        uint32_t w = widths[k];
        int64_t off = (int64_t)(int32_t)(target - (uint32_t)(address + base + w) + 2u);
        if (off == 0 || off == 1) continue;
        if (w == 1 && off >= -128 && off <= 127) return 1;
        if (w == 2 && off >= -32768 && off <= 32767) return 2;
        if (w == 4) return 4;
    }
    return 4;
}

static xxbyte_status gl_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    uint32_t len = 0, number, id, n, i, pos, data_pos;
    uint8_t modes[8];
    const xxbyte_gl_op *op;
    (void)mode;
    (void)context;
    number = gl_opcode(code, code_size, &len);
    if (!len) return XXBYTE_STATUS_TRUNCATED;
    id = xxbyte_gl_lookup(number);
    if (!id) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    op = &xxbyte_gl_ops[id];
    n = (uint32_t)strlen(op->signature);
    pos = len;
    if ((size_t)pos + (n + 1u) / 2u > code_size) return XXBYTE_STATUS_TRUNCATED;
    for (i = 0; i < n; ++i) {
        uint8_t b = code[pos + i / 2u];
        modes[i] = (uint8_t)((i & 1u) ? b >> 4 : b & 15u);
        if (gl_mode_size(modes[i]) < 0) return XXBYTE_STATUS_INVALID_INSTRUCTION;
        if (op->signature[i] == 'S' && modes[i] >= 1 && modes[i] <= 3) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    /* the unused high nibble of an odd count is not checked by the spec;
     * xxbyte requires 0 so that every decoded instruction re-encodes */
    if ((n & 1u) && (code[pos + n / 2u] >> 4) != 0) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    data_pos = pos + (n + 1u) / 2u;
    pos = data_pos;
    for (i = 0; i < n; ++i) pos += (uint32_t)gl_mode_size(modes[i]);
    if (pos > code_size) return XXBYTE_STATUS_TRUNCATED;

    insn->size = pos;
    insn->opcode = number;
    insn->id = id;
    insn->group = op->group;
    insn->mnemonic = op->name;
    insn->operand_count = n;
    pos = data_pos;
    for (i = 0; i < n; ++i) {
        xxbyte_operand *o = &insn->operands[i];
        uint32_t m = modes[i], w = (uint32_t)gl_mode_size(m), raw = rd(code + pos, w);
        char role = op->signature[i];
        memset(o, 0, sizeof(*o));
        o->size = w;
        o->extra = m;
        if (role == 'S') o->flags |= XXBYTE_GLULX_OPERAND_FLAG_STORE;
        if (m <= 3) {
            int32_t v = w == 1 ? (int32_t)(int8_t)raw : w == 2 ? (int32_t)(int16_t)raw : (int32_t)raw;
            if (role == 'S') {
                o->type = XXBYTE_OPERAND_NONE; /* mode 0: discard */
            } else if (role == 'B' && (v == 0 || v == 1)) {
                o->type = XXBYTE_OPERAND_IMMEDIATE;
                o->flags |= XXBYTE_OPERAND_FLAG_SIGNED | XXBYTE_GLULX_OPERAND_FLAG_RETURN;
                o->value = v;
            } else if (role == 'B') {
                o->type = XXBYTE_OPERAND_BRANCH;
                o->value = (int64_t)(uint32_t)((uint32_t)address + insn->size + (uint32_t)v - 2u);
            } else {
                o->type = XXBYTE_OPERAND_IMMEDIATE;
                o->flags |= XXBYTE_OPERAND_FLAG_SIGNED;
                o->value = v;
            }
        } else if (m == 8) {
            o->type = XXBYTE_OPERAND_REGISTER;
            o->flags |= XXBYTE_GLULX_OPERAND_FLAG_STACK;
        } else if (m >= 9 && m <= 11) {
            o->type = XXBYTE_OPERAND_REGISTER;
            o->flags |= XXBYTE_GLULX_OPERAND_FLAG_LOCAL;
            o->value = raw;
        } else {
            o->type = XXBYTE_OPERAND_MEMORY;
            o->kind = m >= 13 ? XXBYTE_GLULX_MEMORY_RAM : XXBYTE_GLULX_MEMORY_ABSOLUTE;
            o->value = raw;
        }
        pos += w;
    }
    return XXBYTE_STATUS_OK;
}

/* ---- text output ---- */

static int put_num(xxbyte_fmt *fmt, int64_t v)
{
    if (v >= -255 && v <= 255) return xxbyte_fmt_printf(fmt, "%lld", (long long)v);
    if (v < 0) return xxbyte_fmt_printf(fmt, "-0x%llX", (unsigned long long)(0 - (uint64_t)v));
    return xxbyte_fmt_printf(fmt, "0x%llX", (unsigned long long)v);
}

/* the canonical data width of an unsigned address/offset */
static uint32_t width_unsigned(uint32_t v)
{
    return v <= 0xFFu ? 1u : v <= 0xFFFFu ? 2u : 4u;
}

static uint32_t width_signed(int64_t v)
{
    return v == 0 ? 0u : (v >= -128 && v <= 127) ? 1u : (v >= -32768 && v <= 32767) ? 2u : 4u;
}

static int put_width(xxbyte_fmt *fmt, uint32_t actual, uint32_t canonical)
{
    if (actual == canonical) return 1;
    return xxbyte_fmt_printf(fmt, ":%u", (unsigned)actual);
}

static int gl_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    uint32_t i, len = 0, number = gl_opcode(insn->code, insn->size, &len);
    if (len != gl_opcode_len(number) && !xxbyte_fmt_printf(fmt, ".%u", (unsigned)len)) return 0;
    for (i = 0; i < insn->operand_count; ++i) {
        const xxbyte_operand *o = &insn->operands[i];
        int r;
        if (!xxbyte_fmt_str(fmt, i ? ", " : " ")) return 0;
        switch (o->type) {
            case XXBYTE_OPERAND_NONE:
                if (!xxbyte_fmt_str(fmt, "discard")) return 0;
                break;
            case XXBYTE_OPERAND_REGISTER:
                if (o->flags & XXBYTE_GLULX_OPERAND_FLAG_STACK) {
                    if (!xxbyte_fmt_str(fmt, "sp")) return 0;
                } else if (!xxbyte_fmt_printf(fmt, "local%u", (unsigned)o->value) || !put_width(fmt, o->size, width_unsigned((uint32_t)o->value))) {
                    return 0;
                }
                break;
            case XXBYTE_OPERAND_MEMORY:
                if (!xxbyte_fmt_printf(fmt, o->kind == XXBYTE_GLULX_MEMORY_RAM ? "[ram+0x%X]" : "[0x%X]", (unsigned)o->value) ||
                    !put_width(fmt, o->size, width_unsigned((uint32_t)o->value)))
                    return 0;
                break;
            case XXBYTE_OPERAND_BRANCH:
                r = xxbyte_fmt_resolve(fmt, insn, i);
                if (r < 0) return 0;
                if (r == 0 && !xxbyte_fmt_printf(fmt, "0x%X", (unsigned)o->value)) return 0;
                /* the branch data is the last data of the instruction */
                if (!put_width(fmt, o->size, gl_branch_width(insn->address, insn->size - o->size, (uint32_t)o->value))) return 0;
                break;
            default:
                if (o->flags & XXBYTE_GLULX_OPERAND_FLAG_RETURN) {
                    if (!xxbyte_fmt_str(fmt, o->value ? "rtrue" : "rfalse") || !put_width(fmt, o->size, o->value ? 1u : 0u)) return 0;
                } else if (!put_num(fmt, o->value) || !put_width(fmt, o->size, width_signed(o->value))) {
                    return 0;
                }
                break;
        }
    }
    return 1;
}

/* ---- public API ---- */

static void fill_info(uint32_t id, xxbyte_glulx_opcode_info *info)
{
    const xxbyte_gl_op *op = &xxbyte_gl_ops[id];
    info->mnemonic = op->name;
    info->id = id;
    info->number = op->number;
    info->group = op->group;
    info->signature = op->signature;
    info->operand_count = (uint32_t)strlen(op->signature);
}

xxbyte_status xxbyte_glulx_opcode_info_get(uint32_t number, xxbyte_glulx_opcode_info *info)
{
    uint32_t id;
    if (!info) return XXBYTE_STATUS_INVALID_ARGUMENT;
    memset(info, 0, sizeof(*info));
    id = xxbyte_gl_lookup(number);
    if (!id) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    fill_info(id, info);
    return XXBYTE_STATUS_OK;
}

static int ieq(const char *a, const char *b)
{
    for (; *a && *b; ++a, ++b) {
        char x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
        if (x != y) return 0;
    }
    return *a == *b;
}

xxbyte_status xxbyte_glulx_find_opcode(const char *mnemonic, xxbyte_glulx_opcode_info *info)
{
    uint32_t id;
    if (!mnemonic || !info) return XXBYTE_STATUS_INVALID_ARGUMENT;
    memset(info, 0, sizeof(*info));
    for (id = 1; id <= xxbyte_gl_op_count; ++id) {
        if (ieq(xxbyte_gl_ops[id].name, mnemonic)) {
            fill_info(id, info);
            return XXBYTE_STATUS_OK;
        }
    }
    return XXBYTE_STATUS_INVALID_INSTRUCTION;
}

xxbyte_status xxbyte_glulx_instruction_info(const xxbyte_instruction *instruction, xxbyte_glulx_opcode_info *info)
{
    if (!instruction || !info) return XXBYTE_STATUS_INVALID_ARGUMENT;
    memset(info, 0, sizeof(*info));
    if (instruction->family != XXBYTE_FAMILY_GLULX || !instruction->id || instruction->id > xxbyte_gl_op_count) return XXBYTE_STATUS_INVALID_ARGUMENT;
    fill_info(instruction->id, info);
    return XXBYTE_STATUS_OK;
}

uint32_t xxbyte_glulx_opcode_count(void)
{
    return xxbyte_gl_op_count;
}

const xxbyte_family_ops xxbyte_glulx_ops = {
    XXBYTE_FAMILY_GLULX, XXBYTE_GLULX_MODE_DEFAULT, gl_check_mode, gl_decode, NULL, gl_format_operands, NULL, xxbyte_glulx_list_file,
};

#endif
