/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * SpiderMonkey bytecode (JSOp) decoder and formatter. The opcode table
 * (xxbyte_spidermonkey_tables.c) is generated from what the reference js
 * shell holds and does (tools/spidermonkey/README.md); the operand layouts
 * were found by compiling probe scripts with that shell.
 */

#include "xxbyte_spidermonkey_internal.h"

#if XXBYTE_USE_SPIDERMONKEY

#include <ctype.h>

static uint32_t rd16(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

static uint32_t rd24(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

const xxbyte_sm_opinfo *xxbyte_sm_ops(uint32_t mode, uint32_t *count)
{
    if (mode == XXBYTE_SPIDERMONKEY_MODE_162) {
        if (count) *count = XXBYTE_SM162_OP_COUNT;
        return xxbyte_sm162_ops;
    }
    if (count) *count = 0;
    return NULL;
}

static xxbyte_status sm_check_mode(uint32_t mode)
{
    return mode == XXBYTE_SPIDERMONKEY_MODE_162 ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static void add(xxbyte_instruction *insn, uint8_t type, uint8_t kind, uint16_t flags, uint32_t size, int64_t value, uint64_t extra)
{
    xxbyte_operand *o = &insn->operands[insn->operand_count++];
    o->type = type;
    o->kind = kind;
    o->flags = flags;
    o->size = size;
    o->value = value;
    o->extra = extra;
}

static void add_index(xxbyte_instruction *insn, uint8_t kind, uint32_t size, uint32_t value)
{
    add(insn, XXBYTE_OPERAND_INDEX, kind, 0, size, value, 0);
}

static void add_imm(xxbyte_instruction *insn, uint32_t size, int64_t value, uint16_t flags)
{
    add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, flags, size, value, 0);
}

static void add_jump(xxbyte_instruction *insn, uint64_t address, const uint8_t *p)
{
    int32_t offset = (int32_t)rd32(p);
    add(insn, XXBYTE_OPERAND_BRANCH, 0, XXBYTE_OPERAND_FLAG_SIGNED, 4, (int64_t)(address + (uint64_t)(int64_t)offset), (uint64_t)(int64_t)offset);
}

xxbyte_status xxbyte_sm_decode(uint32_t mode, const uint8_t *code, size_t size, uint64_t address, xxbyte_instruction *insn)
{
    uint32_t count;
    const xxbyte_sm_opinfo *ops = xxbyte_sm_ops(mode, &count);
    const xxbyte_sm_opinfo *op;
    const uint8_t *p = code + 1;
    uint64_t bits;
    if (!ops) return XXBYTE_STATUS_UNSUPPORTED_MODE;
    if (!size) return XXBYTE_STATUS_END_OF_INPUT;
    if (code[0] >= count) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    op = &ops[code[0]];
    if (size < op->length) return XXBYTE_STATUS_TRUNCATED;
    insn->size = op->length;
    insn->opcode = code[0];
    insn->id = (uint32_t)code[0] + 1u;
    insn->group = op->group;
    insn->mnemonic = op->name;
    switch (op->kind) {
        case SM_K_NONE: break;
        case SM_K_U8: add_imm(insn, 1, p[0], 0); break;
        case SM_K_U16:
        case SM_K_ARGC: add_imm(insn, 2, rd16(p), 0); break;
        case SM_K_U24: add_imm(insn, 3, rd24(p), 0); break;
        case SM_K_U32: add_imm(insn, 4, rd32(p), 0); break;
        case SM_K_I8: add_imm(insn, 1, (int8_t)p[0], XXBYTE_OPERAND_FLAG_SIGNED); break;
        case SM_K_I32: add_imm(insn, 4, (int32_t)rd32(p), XXBYTE_OPERAND_FLAG_SIGNED); break;
        case SM_K_JUMP: add_jump(insn, address, p); break;
        case SM_K_TABLESWITCH:
            add_jump(insn, address, p);
            add_imm(insn, 4, (int32_t)rd32(p + 4), XXBYTE_OPERAND_FLAG_SIGNED);
            add_imm(insn, 4, (int32_t)rd32(p + 8), XXBYTE_OPERAND_FLAG_SIGNED);
            add_index(insn, XXBYTE_SPIDERMONKEY_INDEX_RESUME, 3, rd24(p + 12));
            break;
        case SM_K_ENVCOORD:
        case SM_K_DEBUGCOORD:
            add_imm(insn, 2, rd16(p), 0);
            add_imm(insn, 3, rd24(p + 2), 0);
            break;
        case SM_K_ARG: add_index(insn, XXBYTE_INDEX_ARGUMENT, 2, rd16(p)); break;
        case SM_K_LOCAL: add_index(insn, XXBYTE_INDEX_LOCAL, 3, rd24(p)); break;
        case SM_K_RESUME: add_index(insn, XXBYTE_SPIDERMONKEY_INDEX_RESUME, 3, rd24(p)); break;
        case SM_K_DOUBLE:
            bits = (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32);
            add(insn, XXBYTE_OPERAND_FLOAT, 0, 0, 8, (int64_t)bits, 0);
            break;
        case SM_K_GCTHING: add_index(insn, XXBYTE_SPIDERMONKEY_INDEX_GCTHING, 4, rd32(p)); break;
        case SM_K_ATOM: add_index(insn, XXBYTE_SPIDERMONKEY_INDEX_ATOM, 4, rd32(p)); break;
        case SM_K_OBJECT: add_index(insn, XXBYTE_SPIDERMONKEY_INDEX_OBJECT, 4, rd32(p)); break;
        case SM_K_REGEXP: add_index(insn, XXBYTE_SPIDERMONKEY_INDEX_REGEXP, 4, rd32(p)); break;
        case SM_K_SCOPE: add_index(insn, XXBYTE_SPIDERMONKEY_INDEX_SCOPE, 4, rd32(p)); break;
        case SM_K_BIGINT: add_index(insn, XXBYTE_SPIDERMONKEY_INDEX_BIGINT, 4, rd32(p)); break;
        case SM_K_SHAPE: add_index(insn, XXBYTE_SPIDERMONKEY_INDEX_SHAPE, 4, rd32(p)); break;
        case SM_K_STRING: add_index(insn, XXBYTE_SPIDERMONKEY_INDEX_STRING, 4, rd32(p)); break;
        case SM_K_IC: add_imm(insn, 4, rd32(p), XXBYTE_SPIDERMONKEY_OPERAND_FLAG_IC); break;
        case SM_K_LOOPHEAD:
            add_imm(insn, 4, rd32(p), XXBYTE_SPIDERMONKEY_OPERAND_FLAG_IC);
            add_imm(insn, 1, p[4], 0);
            break;
        case SM_K_U8U8:
            add_imm(insn, 1, p[0], 0);
            add_imm(insn, 1, p[1], 0);
            break;
        default: return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    return XXBYTE_STATUS_OK;
}

static xxbyte_status sm_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    (void)context;
    return xxbyte_sm_decode(mode, code, code_size, address, insn);
}

int xxbyte_sm_fmt_double(xxbyte_fmt *fmt, uint64_t bits)
{
    double d;
    if (((bits >> 52) & 0x7FFu) == 0x7FFu && (bits & ((UINT64_C(1) << 52) - 1u))) {
        if (bits == UINT64_C(0x7FF8000000000000)) return xxbyte_fmt_str(fmt, "nan");
        return xxbyte_fmt_printf(fmt, "nan(0x%016llX)", (unsigned long long)bits);
    }
    memcpy(&d, &bits, sizeof(d));
    return xxbyte_fmt_double(fmt, d);
}

static int fmt_branch(xxbyte_fmt *fmt, int64_t target)
{
    if (target < 0) return xxbyte_fmt_printf(fmt, "-0x%04llx", (unsigned long long)(0 - (uint64_t)target));
    return xxbyte_fmt_printf(fmt, "0x%04llx", (unsigned long long)target);
}

static int sm_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    uint32_t i;
    for (i = 0; i < insn->operand_count; ++i) {
        const xxbyte_operand *o = &insn->operands[i];
        int r = 0;
        if (!xxbyte_fmt_str(fmt, i ? ", " : " ")) return 0;
        if (o->type == XXBYTE_OPERAND_INDEX || o->type == XXBYTE_OPERAND_BRANCH) {
            r = xxbyte_fmt_resolve(fmt, insn, i);
            if (r < 0) return 0;
            if (r) continue;
        }
        switch (o->type) {
            case XXBYTE_OPERAND_BRANCH: r = fmt_branch(fmt, o->value); break;
            case XXBYTE_OPERAND_FLOAT: r = xxbyte_sm_fmt_double(fmt, (uint64_t)o->value); break;
            case XXBYTE_OPERAND_IMMEDIATE:
                if (o->flags & XXBYTE_OPERAND_FLAG_SIGNED) r = xxbyte_fmt_printf(fmt, "%lld", (long long)o->value);
                else r = xxbyte_fmt_printf(fmt, "%llu", (unsigned long long)o->value);
                break;
            default: r = xxbyte_fmt_printf(fmt, "%llu", (unsigned long long)o->value); break;
        }
        if (!r) return 0;
    }
    return 1;
}

const char *xxbyte_spidermonkey_mode_name(uint32_t mode)
{
    return mode == XXBYTE_SPIDERMONKEY_MODE_162 ? "SpiderMonkey 162" : NULL;
}

uint32_t xxbyte_spidermonkey_opcode_count(uint32_t mode)
{
    uint32_t n;
    return xxbyte_sm_ops(mode, &n) ? n : 0;
}

const char *xxbyte_spidermonkey_opname(uint32_t mode, uint32_t opcode)
{
    uint32_t n;
    const xxbyte_sm_opinfo *ops = xxbyte_sm_ops(mode, &n);
    return ops && opcode < n ? ops[opcode].name : NULL;
}

uint32_t xxbyte_spidermonkey_oplength(uint32_t mode, uint32_t opcode)
{
    uint32_t n;
    const xxbyte_sm_opinfo *ops = xxbyte_sm_ops(mode, &n);
    return ops && opcode < n ? ops[opcode].length : 0;
}

static int ieq(const char *a, const char *b)
{
    for (; *a && *b; ++a, ++b)
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    return *a == *b;
}

int32_t xxbyte_spidermonkey_opcode_from_name(uint32_t mode, const char *name)
{
    uint32_t n, i;
    const xxbyte_sm_opinfo *ops = xxbyte_sm_ops(mode, &n);
    if (!ops || !name) return -1;
    for (i = 0; i < n; ++i)
        if (ieq(ops[i].name, name)) return (int32_t)i;
    return -1;
}

const char *xxbyte_spidermonkey_well_known_atom(uint32_t mode, uint32_t index)
{
    if (mode != XXBYTE_SPIDERMONKEY_MODE_162 || index >= XXBYTE_SM162_ATOM_COUNT) return NULL;
    return xxbyte_sm162_atoms[index];
}

xxbyte_status xxbyte_spidermonkey_switch_entry(const xxbyte_instruction *instruction, const uint32_t *resume_offsets, uint32_t resume_count,
                                               uint64_t base, uint32_t index, int64_t *key, int64_t *target)
{
    int64_t low, high;
    uint64_t first;
    if (!instruction || instruction->family != XXBYTE_FAMILY_SPIDERMONKEY || instruction->operand_count != 4 ||
        instruction->operands[3].kind != XXBYTE_SPIDERMONKEY_INDEX_RESUME || !(instruction->group & XXBYTE_GROUP_SWITCH))
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    low = instruction->operands[1].value;
    high = instruction->operands[2].value;
    if (high < low || (uint64_t)(high - low) < index) return XXBYTE_STATUS_INVALID_ARGUMENT;
    first = (uint64_t)instruction->operands[3].value + index;
    if (!resume_offsets || first >= resume_count) return XXBYTE_STATUS_INVALID_ARGUMENT;
    if (key) *key = low + (int64_t)index;
    if (target) *target = (int64_t)(base + resume_offsets[first]);
    return XXBYTE_STATUS_OK;
}

const xxbyte_family_ops xxbyte_spidermonkey_ops = {
    XXBYTE_FAMILY_SPIDERMONKEY, XXBYTE_SPIDERMONKEY_MODE_DEFAULT, sm_check_mode, sm_decode, NULL, sm_format_operands, NULL, xxbyte_sm_list_file,
};

#endif
