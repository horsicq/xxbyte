/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * TrueType hinting instructions: one instruction per decode, text as the
 * fontTools disassembler prints it (one line per instruction).
 */

#include "xxbyte_truetype_internal.h"

#include <string.h>

#if XXBYTE_USE_TRUETYPE

static xxbyte_status tt_check_mode(uint32_t mode)
{
    return mode == XXBYTE_TRUETYPE_MODE_DEFAULT ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

/* Push geometry of opcode: value count (0 when the count is in the
 * stream), value width, offset of the first value. */
static int push_shape(const uint8_t *code, size_t size, uint32_t *count, uint32_t *width, uint32_t *offset)
{
    uint8_t op = code[0];
    if (op == 0x40 || op == 0x41) {
        if (size < 2) {
            return 0;
        }
        *count = code[1];
        *width = op == 0x40 ? 1u : 2u;
        *offset = 2;
        return 1;
    }
    *count = (uint32_t)(op & 7u) + 1u;
    *width = op < 0xB8 ? 1u : 2u;
    *offset = 1;
    return 1;
}

static int32_t push_value_at(const uint8_t *p, uint32_t width)
{
    if (width == 1) {
        return (int32_t)p[0];
    }
    return (int32_t)(int16_t)(uint16_t)(((uint32_t)p[0] << 8) | p[1]);
}

static xxbyte_status tt_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    const tt_op *op = &xxbyte_truetype_table[code[0]];

    (void)mode;
    (void)context;
    (void)address;
    insn->opcode = code[0];
    insn->id = op->id;
    insn->mnemonic = op->mnemonic;
    insn->group = op->group;
    if (op->kind == XXBYTE_TRUETYPE_KIND_PUSH) {
        uint32_t count = 0, width = 0, offset = 0, i;
        if (!push_shape(code, code_size, &count, &width, &offset)) {
            return XXBYTE_STATUS_TRUNCATED;
        }
        if ((uint64_t)offset + (uint64_t)count * width > code_size) {
            return XXBYTE_STATUS_TRUNCATED;
        }
        insn->size = offset + count * width;
        insn->table_count = count;
        insn->table_offset = offset;
        for (i = 0; i < count && i < XXBYTE_MAX_OPERANDS; ++i) {
            xxbyte_operand *o = &insn->operands[insn->operand_count++];
            o->type = XXBYTE_OPERAND_IMMEDIATE;
            o->flags = width == 2 ? XXBYTE_OPERAND_FLAG_SIGNED : 0;
            o->size = width;
            o->value = push_value_at(code + offset + i * width, width);
        }
        return XXBYTE_STATUS_OK;
    }
    insn->size = 1;
    if (op->bits != 0) {
        xxbyte_operand *o = &insn->operands[insn->operand_count++];
        o->type = XXBYTE_OPERAND_IMMEDIATE;
        o->flags = XXBYTE_OPERAND_FLAG_IMPLICIT;
        o->size = 0;
        o->value = (int64_t)(code[0] - op->base);
    }
    return XXBYTE_STATUS_OK;
}

xxbyte_status xxbyte_truetype_push_value(const xxbyte_instruction *instruction, uint32_t index, int32_t *value)
{
    uint32_t width;

    if (instruction == NULL || value == NULL || instruction->family != XXBYTE_FAMILY_TRUETYPE || instruction->code == NULL ||
        instruction->opcode > 0xFF || xxbyte_truetype_table[instruction->opcode].kind != XXBYTE_TRUETYPE_KIND_PUSH ||
        index >= instruction->table_count) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    width = (instruction->opcode == 0x40 || (instruction->opcode >= 0xB0 && instruction->opcode < 0xB8)) ? 1u : 2u;
    *value = push_value_at(instruction->code + instruction->table_offset + index * width, width);
    return XXBYTE_STATUS_OK;
}

static int tt_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    uint32_t i;

    for (i = 0; i < insn->table_count; ++i) {
        int32_t value = 0;
        if (xxbyte_truetype_push_value(insn, i, &value) != XXBYTE_STATUS_OK || !xxbyte_fmt_printf(fmt, " %d", (int)value)) {
            return 0;
        }
    }
    return 1;
}

const xxbyte_family_ops xxbyte_truetype_ops = {
    XXBYTE_FAMILY_TRUETYPE, XXBYTE_TRUETYPE_MODE_DEFAULT, tt_check_mode, tt_decode, NULL, tt_format_operands, NULL, xxbyte_truetype_list_file,
};

xxbyte_status xxbyte_truetype_opcode_info_get(uint32_t opcode, xxbyte_truetype_opcode_info *info)
{
    const tt_op *op;

    if (info == NULL) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    memset(info, 0, sizeof(*info));
    if (opcode > 0xFF) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    op = &xxbyte_truetype_table[opcode];
    info->mnemonic = op->mnemonic;
    info->name = xxbyte_truetype_name(op->id);
    info->description = xxbyte_truetype_description(op->id);
    info->id = op->id;
    info->kind = op->kind;
    info->base = op->base;
    info->arg_bits = op->bits;
    info->pops = op->pops;
    info->pushes = op->pushes;
    info->group = op->group;
    return XXBYTE_STATUS_OK;
}

static int name_eq(const char *a, const char *b)
{
    for (; *a && *b; ++a, ++b) {
        char x = *a, y = *b;
        if (x >= 'a' && x <= 'z') {
            x = (char)(x - 'a' + 'A');
        }
        if (y >= 'a' && y <= 'z') {
            y = (char)(y - 'a' + 'A');
        }
        if (x != y) {
            return 0;
        }
    }
    return *a == 0 && *b == 0;
}

int32_t xxbyte_truetype_opcode_from_name(const char *name, uint32_t *arg_bits)
{
    uint32_t op;

    if (name == NULL) {
        return -1;
    }
    for (op = 0; op < 256; ++op) {
        const tt_op *t = &xxbyte_truetype_table[op];
        if (t->kind != XXBYTE_TRUETYPE_KIND_UNDEFINED && t->base == op && name_eq(xxbyte_truetype_name(t->id), name)) {
            if (arg_bits != NULL) {
                *arg_bits = t->bits;
            }
            return (int32_t)op;
        }
    }
    return -1;
}

const char *xxbyte_truetype_mac_glyph_name(uint32_t index)
{
    return index < 258 ? xxbyte_truetype_mac_names[index] : NULL;
}

#else
typedef int xxbyte_truetype_disabled;
#endif
