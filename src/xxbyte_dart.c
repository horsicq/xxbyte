/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Dart bytecode (dart2bytecode, format 3): one instruction per decode, and
 * its text. See include/xxbyte/xxbyte_dart.h.
 */

#include "xxbyte_dart_internal.h"

#if XXBYTE_USE_DART

static uint32_t rd_u(const uint8_t *p, uint32_t n)
{
    uint32_t v = 0, i;
    for (i = 0; i < n; ++i) v |= (uint32_t)p[i] << (8u * i);
    return v;
}

static int64_t rd_s(const uint8_t *p, uint32_t n)
{
    uint32_t v = rd_u(p, n);
    if (n < 4 && (v & (UINT32_C(1) << (8u * n - 1u))) != 0) v |= ~((UINT32_C(1) << (8u * n)) - 1u);
    return (int64_t)(int32_t)v;
}

static void add_operand(xxbyte_instruction *insn, uint8_t kind, uint32_t size, int64_t raw, uint16_t extra_flags)
{
    xxbyte_operand *o = &insn->operands[insn->operand_count++];
    o->size = size;
    o->extra = (uint64_t)raw;
    o->value = raw;
    o->flags = extra_flags;
    switch (kind) {
        case XXBYTE_DART_ARG_LIT:
            o->type = XXBYTE_OPERAND_INDEX;
            o->kind = XXBYTE_INDEX_CONSTANT;
            break;
        case XXBYTE_DART_ARG_REG:
            o->type = XXBYTE_OPERAND_REGISTER;
            o->flags |= XXBYTE_OPERAND_FLAG_SIGNED;
            break;
        case XXBYTE_DART_ARG_TGT:
            o->type = XXBYTE_OPERAND_BRANCH;
            o->value = (int64_t)(insn->address + (uint64_t)raw);
            o->flags |= XXBYTE_OPERAND_FLAG_SIGNED;
            break;
        case XXBYTE_DART_ARG_IMM:
            o->type = XXBYTE_OPERAND_IMMEDIATE;
            o->flags |= XXBYTE_OPERAND_FLAG_SIGNED;
            break;
        case XXBYTE_DART_ARG_SPE:
            o->type = XXBYTE_OPERAND_IMMEDIATE;
            o->flags |= XXBYTE_DART_OPERAND_FLAG_SPECIAL;
            break;
        default:
            o->type = XXBYTE_OPERAND_IMMEDIATE;
            break;
    }
}

xxbyte_status xxbyte_dart_decode_insn(const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    const xxbyte_dart_opcode_info *op = &xxbyte_dart_opcodes[code[0]];
    uint32_t w;

    if (op->name == NULL) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    if (code_size < op->size) return XXBYTE_STATUS_TRUNCATED;
    w = op->wide ? 4u : 1u;
    insn->address = address;
    insn->size = op->size;
    insn->opcode = op->opcode;
    insn->id = (uint32_t)op->opcode + 1u;
    insn->group = op->group;
    insn->mnemonic = op->name;
    switch (op->format) {
        case XXBYTE_DART_FORMAT_A: add_operand(insn, op->kinds[0], 1, code[1], 0); break;
        case XXBYTE_DART_FORMAT_D: add_operand(insn, op->kinds[0], w, rd_u(code + 1, w), 0); break;
        case XXBYTE_DART_FORMAT_X: add_operand(insn, op->kinds[0], w, rd_s(code + 1, w), 0); break;
        case XXBYTE_DART_FORMAT_T:
            add_operand(insn, op->kinds[0], op->wide ? 3u : 1u, rd_s(code + 1, op->wide ? 3u : 1u), 0);
            break;
        case XXBYTE_DART_FORMAT_A_E:
            add_operand(insn, op->kinds[0], 1, code[1], 0);
            add_operand(insn, op->kinds[1], w, rd_u(code + 2, w), 0);
            break;
        case XXBYTE_DART_FORMAT_A_Y:
            add_operand(insn, op->kinds[0], 1, code[1], 0);
            add_operand(insn, op->kinds[1], w, rd_s(code + 2, w), 0);
            break;
        case XXBYTE_DART_FORMAT_D_F:
            add_operand(insn, op->kinds[0], w, rd_u(code + 1, w), 0);
            add_operand(insn, op->kinds[1], 1, code[1 + w], XXBYTE_DART_OPERAND_FLAG_ARGC);
            break;
        case XXBYTE_DART_FORMAT_A_B_C:
            add_operand(insn, op->kinds[0], 1, code[1], 0);
            add_operand(insn, op->kinds[1], 1, code[2], 0);
            add_operand(insn, op->kinds[2], 1, code[3], 0);
            break;
        default: break;
    }
    return XXBYTE_STATUS_OK;
}

static xxbyte_status dart_check_mode(uint32_t mode)
{
    return mode == XXBYTE_DART_MODE_DBC3 ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static xxbyte_status dart_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    (void)mode;
    (void)context;
    return xxbyte_dart_decode_insn(code, code_size, address, insn);
}

int xxbyte_dart_format_text(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    uint32_t i;

    for (i = 0; i < insn->operand_count; ++i) {
        const xxbyte_operand *o = &insn->operands[i];
        if (!xxbyte_fmt_str(fmt, i ? ", " : " ")) return 0;
        if (o->type == XXBYTE_OPERAND_INDEX || o->type == XXBYTE_OPERAND_BRANCH) {
            int r = xxbyte_fmt_resolve(fmt, insn, i);
            if (r < 0) return 0;
            if (r > 0) continue;
        }
        switch (o->type) {
            case XXBYTE_OPERAND_INDEX:
                if (!xxbyte_fmt_printf(fmt, "CP#%llu", (unsigned long long)o->value)) return 0;
                break;
            case XXBYTE_OPERAND_REGISTER:
                if (o->value < 0) {
                    if (!xxbyte_fmt_printf(fmt, "FP[%lld]", (long long)o->value)) return 0;
                } else if (!xxbyte_fmt_printf(fmt, "r%lld", (long long)o->value)) {
                    return 0;
                }
                break;
            case XXBYTE_OPERAND_BRANCH:
                if (o->value < 0) {
                    if (!xxbyte_fmt_printf(fmt, "-0x%llx", (unsigned long long)(-(uint64_t)o->value))) return 0;
                } else if (!xxbyte_fmt_printf(fmt, "0x%llx", (unsigned long long)o->value)) {
                    return 0;
                }
                break;
            default:
                if ((o->flags & XXBYTE_OPERAND_FLAG_SIGNED) != 0) {
                    if (!xxbyte_fmt_printf(fmt, "%lld", (long long)o->value)) return 0;
                } else if (!xxbyte_fmt_printf(fmt, "%llu", (unsigned long long)(uint64_t)o->value)) {
                    return 0;
                }
                break;
        }
    }
    return 1;
}

static int dart_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    return xxbyte_dart_format_text(insn, fmt);
}

const xxbyte_dart_opcode_info *xxbyte_dart_opcode(uint32_t mode, uint32_t opcode)
{
    if (mode != XXBYTE_DART_MODE_DBC3 || opcode > 0xFFu || xxbyte_dart_opcodes[opcode].name == NULL) return NULL;
    return &xxbyte_dart_opcodes[opcode];
}

const xxbyte_dart_opcode_info *xxbyte_dart_opcode_from_name(uint32_t mode, const char *name)
{
    uint32_t i;
    if (mode != XXBYTE_DART_MODE_DBC3 || name == NULL) return NULL;
    for (i = 0; i < 256u; ++i)
        if (xxbyte_dart_opcodes[i].name != NULL && strcmp(xxbyte_dart_opcodes[i].name, name) == 0) return &xxbyte_dart_opcodes[i];
    return NULL;
}

const char *xxbyte_dart_mode_name(uint32_t mode)
{
    return mode == XXBYTE_DART_MODE_DBC3 ? "dbc3" : NULL;
}

xxbyte_status xxbyte_dart_mode_from_name(const char *name, uint32_t *mode)
{
    if (name == NULL || mode == NULL) return XXBYTE_STATUS_INVALID_ARGUMENT;
    if (strcmp(name, "dbc3") == 0 || strcmp(name, "3") == 0) {
        *mode = XXBYTE_DART_MODE_DBC3;
        return XXBYTE_STATUS_OK;
    }
    return XXBYTE_STATUS_UNSUPPORTED_MODE;
}

const xxbyte_family_ops xxbyte_dart_ops = {
    XXBYTE_FAMILY_DART, XXBYTE_DART_MODE_DEFAULT, dart_check_mode, dart_decode, NULL, dart_format_operands, NULL, xxbyte_dart_list_file,
};

#endif
