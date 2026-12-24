/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Java Card bytecode (JCVMS Classic Edition 3.1, chapter 7; opcode values
 * from Table 8-1). One instruction per decode.
 */

#include "xxbyte_javacard_internal.h"

#if XXBYTE_USE_JAVACARD

#define G_NONE XXBYTE_GROUP_NONE
#define G_COND XXBYTE_GROUP_CONDITIONAL
#define G_GOTO (XXBYTE_GROUP_JUMP | XXBYTE_GROUP_STOP)
#define G_CALL XXBYTE_GROUP_CALL
#define G_RET (XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP)
#define G_THROW (XXBYTE_GROUP_THROW | XXBYTE_GROUP_STOP)
#define G_SWITCH (XXBYTE_GROUP_SWITCH | XXBYTE_GROUP_STOP)

/* Operand layouts after the opcode byte. */
enum {
    F_INVALID = 0,
    F_NONE,
    F_CONST,     /* implicit short/int constant */
    F_PUSH1,     /* s1 */
    F_PUSH2,     /* s2 */
    F_PUSH4,     /* s4 */
    F_LOCAL,     /* u1 local */
    F_LOCAL_N,   /* implicit local */
    F_INC,       /* u1 local, s1 */
    F_INC_W,     /* u1 local, s2 */
    F_MN,        /* u1 mn: two nibbles */
    F_BR1,       /* s1 offset */
    F_BR2,       /* s2 offset */
    F_CP1,       /* u1 constant-pool index */
    F_CP2,       /* u2 constant-pool index */
    F_IFACE,     /* u1 nargs, u2 index, u1 method token */
    F_NEWARRAY,  /* u1 atype */
    F_TYPE,      /* u1 atype, u2 index */
    F_STABLE,    /* s2 default, s2 low, s2 high, s2 offsets */
    F_ITABLE,    /* s2 default, s4 low, s4 high, s2 offsets */
    F_SLOOKUP,   /* s2 default, u2 npairs, (s2 match, s2 offset) pairs */
    F_ILOOKUP,   /* s2 default, u2 npairs, (s4 match, s2 offset) pairs */
    F_COUNT
};

static const uint8_t form_sizes[F_COUNT] = {
    [F_NONE] = 1,  [F_CONST] = 1, [F_PUSH1] = 2,    [F_PUSH2] = 3, [F_PUSH4] = 5,  [F_LOCAL] = 2,  [F_LOCAL_N] = 1, [F_INC] = 3,
    [F_INC_W] = 4, [F_MN] = 2,    [F_BR1] = 2,      [F_BR2] = 3,   [F_CP1] = 2,    [F_CP2] = 3,    [F_IFACE] = 5,   [F_NEWARRAY] = 2,
    [F_TYPE] = 4,  [F_STABLE] = 7, [F_ITABLE] = 11, [F_SLOOKUP] = 5, [F_ILOOKUP] = 5,
};

typedef struct jc_opcode {
    const char *name;
    uint8_t form;
    int8_t value;
    uint16_t group;
} jc_opcode;

static const jc_opcode opcodes[256] = {
    [0x00] = {"nop", F_NONE, 0, G_NONE},
    [0x01] = {"aconst_null", F_NONE, 0, G_NONE},
    [0x02] = {"sconst_m1", F_CONST, -1, G_NONE},
    [0x03] = {"sconst_0", F_CONST, 0, G_NONE},
    [0x04] = {"sconst_1", F_CONST, 1, G_NONE},
    [0x05] = {"sconst_2", F_CONST, 2, G_NONE},
    [0x06] = {"sconst_3", F_CONST, 3, G_NONE},
    [0x07] = {"sconst_4", F_CONST, 4, G_NONE},
    [0x08] = {"sconst_5", F_CONST, 5, G_NONE},
    [0x09] = {"iconst_m1", F_CONST, -1, G_NONE},
    [0x0A] = {"iconst_0", F_CONST, 0, G_NONE},
    [0x0B] = {"iconst_1", F_CONST, 1, G_NONE},
    [0x0C] = {"iconst_2", F_CONST, 2, G_NONE},
    [0x0D] = {"iconst_3", F_CONST, 3, G_NONE},
    [0x0E] = {"iconst_4", F_CONST, 4, G_NONE},
    [0x0F] = {"iconst_5", F_CONST, 5, G_NONE},
    [0x10] = {"bspush", F_PUSH1, 0, G_NONE},
    [0x11] = {"sspush", F_PUSH2, 0, G_NONE},
    [0x12] = {"bipush", F_PUSH1, 0, G_NONE},
    [0x13] = {"sipush", F_PUSH2, 0, G_NONE},
    [0x14] = {"iipush", F_PUSH4, 0, G_NONE},
    [0x15] = {"aload", F_LOCAL, 0, G_NONE},
    [0x16] = {"sload", F_LOCAL, 0, G_NONE},
    [0x17] = {"iload", F_LOCAL, 0, G_NONE},
    [0x18] = {"aload_0", F_LOCAL_N, 0, G_NONE},
    [0x19] = {"aload_1", F_LOCAL_N, 1, G_NONE},
    [0x1A] = {"aload_2", F_LOCAL_N, 2, G_NONE},
    [0x1B] = {"aload_3", F_LOCAL_N, 3, G_NONE},
    [0x1C] = {"sload_0", F_LOCAL_N, 0, G_NONE},
    [0x1D] = {"sload_1", F_LOCAL_N, 1, G_NONE},
    [0x1E] = {"sload_2", F_LOCAL_N, 2, G_NONE},
    [0x1F] = {"sload_3", F_LOCAL_N, 3, G_NONE},
    [0x20] = {"iload_0", F_LOCAL_N, 0, G_NONE},
    [0x21] = {"iload_1", F_LOCAL_N, 1, G_NONE},
    [0x22] = {"iload_2", F_LOCAL_N, 2, G_NONE},
    [0x23] = {"iload_3", F_LOCAL_N, 3, G_NONE},
    [0x24] = {"aaload", F_NONE, 0, G_NONE},
    [0x25] = {"baload", F_NONE, 0, G_NONE},
    [0x26] = {"saload", F_NONE, 0, G_NONE},
    [0x27] = {"iaload", F_NONE, 0, G_NONE},
    [0x28] = {"astore", F_LOCAL, 0, G_NONE},
    [0x29] = {"sstore", F_LOCAL, 0, G_NONE},
    [0x2A] = {"istore", F_LOCAL, 0, G_NONE},
    [0x2B] = {"astore_0", F_LOCAL_N, 0, G_NONE},
    [0x2C] = {"astore_1", F_LOCAL_N, 1, G_NONE},
    [0x2D] = {"astore_2", F_LOCAL_N, 2, G_NONE},
    [0x2E] = {"astore_3", F_LOCAL_N, 3, G_NONE},
    [0x2F] = {"sstore_0", F_LOCAL_N, 0, G_NONE},
    [0x30] = {"sstore_1", F_LOCAL_N, 1, G_NONE},
    [0x31] = {"sstore_2", F_LOCAL_N, 2, G_NONE},
    [0x32] = {"sstore_3", F_LOCAL_N, 3, G_NONE},
    [0x33] = {"istore_0", F_LOCAL_N, 0, G_NONE},
    [0x34] = {"istore_1", F_LOCAL_N, 1, G_NONE},
    [0x35] = {"istore_2", F_LOCAL_N, 2, G_NONE},
    [0x36] = {"istore_3", F_LOCAL_N, 3, G_NONE},
    [0x37] = {"aastore", F_NONE, 0, G_NONE},
    [0x38] = {"bastore", F_NONE, 0, G_NONE},
    [0x39] = {"sastore", F_NONE, 0, G_NONE},
    [0x3A] = {"iastore", F_NONE, 0, G_NONE},
    [0x3B] = {"pop", F_NONE, 0, G_NONE},
    [0x3C] = {"pop2", F_NONE, 0, G_NONE},
    [0x3D] = {"dup", F_NONE, 0, G_NONE},
    [0x3E] = {"dup2", F_NONE, 0, G_NONE},
    [0x3F] = {"dup_x", F_MN, 0, G_NONE},
    [0x40] = {"swap_x", F_MN, 0, G_NONE},
    [0x41] = {"sadd", F_NONE, 0, G_NONE},
    [0x42] = {"iadd", F_NONE, 0, G_NONE},
    [0x43] = {"ssub", F_NONE, 0, G_NONE},
    [0x44] = {"isub", F_NONE, 0, G_NONE},
    [0x45] = {"smul", F_NONE, 0, G_NONE},
    [0x46] = {"imul", F_NONE, 0, G_NONE},
    [0x47] = {"sdiv", F_NONE, 0, G_NONE},
    [0x48] = {"idiv", F_NONE, 0, G_NONE},
    [0x49] = {"srem", F_NONE, 0, G_NONE},
    [0x4A] = {"irem", F_NONE, 0, G_NONE},
    [0x4B] = {"sneg", F_NONE, 0, G_NONE},
    [0x4C] = {"ineg", F_NONE, 0, G_NONE},
    [0x4D] = {"sshl", F_NONE, 0, G_NONE},
    [0x4E] = {"ishl", F_NONE, 0, G_NONE},
    [0x4F] = {"sshr", F_NONE, 0, G_NONE},
    [0x50] = {"ishr", F_NONE, 0, G_NONE},
    [0x51] = {"sushr", F_NONE, 0, G_NONE},
    [0x52] = {"iushr", F_NONE, 0, G_NONE},
    [0x53] = {"sand", F_NONE, 0, G_NONE},
    [0x54] = {"iand", F_NONE, 0, G_NONE},
    [0x55] = {"sor", F_NONE, 0, G_NONE},
    [0x56] = {"ior", F_NONE, 0, G_NONE},
    [0x57] = {"sxor", F_NONE, 0, G_NONE},
    [0x58] = {"ixor", F_NONE, 0, G_NONE},
    [0x59] = {"sinc", F_INC, 0, G_NONE},
    [0x5A] = {"iinc", F_INC, 0, G_NONE},
    [0x5B] = {"s2b", F_NONE, 0, G_NONE},
    [0x5C] = {"s2i", F_NONE, 0, G_NONE},
    [0x5D] = {"i2b", F_NONE, 0, G_NONE},
    [0x5E] = {"i2s", F_NONE, 0, G_NONE},
    [0x5F] = {"icmp", F_NONE, 0, G_NONE},
    [0x60] = {"ifeq", F_BR1, 0, G_COND},
    [0x61] = {"ifne", F_BR1, 0, G_COND},
    [0x62] = {"iflt", F_BR1, 0, G_COND},
    [0x63] = {"ifge", F_BR1, 0, G_COND},
    [0x64] = {"ifgt", F_BR1, 0, G_COND},
    [0x65] = {"ifle", F_BR1, 0, G_COND},
    [0x66] = {"ifnull", F_BR1, 0, G_COND},
    [0x67] = {"ifnonnull", F_BR1, 0, G_COND},
    [0x68] = {"if_acmpeq", F_BR1, 0, G_COND},
    [0x69] = {"if_acmpne", F_BR1, 0, G_COND},
    [0x6A] = {"if_scmpeq", F_BR1, 0, G_COND},
    [0x6B] = {"if_scmpne", F_BR1, 0, G_COND},
    [0x6C] = {"if_scmplt", F_BR1, 0, G_COND},
    [0x6D] = {"if_scmpge", F_BR1, 0, G_COND},
    [0x6E] = {"if_scmpgt", F_BR1, 0, G_COND},
    [0x6F] = {"if_scmple", F_BR1, 0, G_COND},
    [0x70] = {"goto", F_BR1, 0, G_GOTO},
    [0x71] = {"jsr", F_BR2, 0, G_CALL},
    [0x72] = {"ret", F_LOCAL, 0, G_RET},
    [0x73] = {"stableswitch", F_STABLE, 0, G_SWITCH},
    [0x74] = {"itableswitch", F_ITABLE, 0, G_SWITCH},
    [0x75] = {"slookupswitch", F_SLOOKUP, 0, G_SWITCH},
    [0x76] = {"ilookupswitch", F_ILOOKUP, 0, G_SWITCH},
    [0x77] = {"areturn", F_NONE, 0, G_RET},
    [0x78] = {"sreturn", F_NONE, 0, G_RET},
    [0x79] = {"ireturn", F_NONE, 0, G_RET},
    [0x7A] = {"return", F_NONE, 0, G_RET},
    [0x7B] = {"getstatic_a", F_CP2, 0, G_NONE},
    [0x7C] = {"getstatic_b", F_CP2, 0, G_NONE},
    [0x7D] = {"getstatic_s", F_CP2, 0, G_NONE},
    [0x7E] = {"getstatic_i", F_CP2, 0, G_NONE},
    [0x7F] = {"putstatic_a", F_CP2, 0, G_NONE},
    [0x80] = {"putstatic_b", F_CP2, 0, G_NONE},
    [0x81] = {"putstatic_s", F_CP2, 0, G_NONE},
    [0x82] = {"putstatic_i", F_CP2, 0, G_NONE},
    [0x83] = {"getfield_a", F_CP1, 0, G_NONE},
    [0x84] = {"getfield_b", F_CP1, 0, G_NONE},
    [0x85] = {"getfield_s", F_CP1, 0, G_NONE},
    [0x86] = {"getfield_i", F_CP1, 0, G_NONE},
    [0x87] = {"putfield_a", F_CP1, 0, G_NONE},
    [0x88] = {"putfield_b", F_CP1, 0, G_NONE},
    [0x89] = {"putfield_s", F_CP1, 0, G_NONE},
    [0x8A] = {"putfield_i", F_CP1, 0, G_NONE},
    [0x8B] = {"invokevirtual", F_CP2, 0, G_CALL},
    [0x8C] = {"invokespecial", F_CP2, 0, G_CALL},
    [0x8D] = {"invokestatic", F_CP2, 0, G_CALL},
    [0x8E] = {"invokeinterface", F_IFACE, 0, G_CALL},
    [0x8F] = {"new", F_CP2, 0, G_NONE},
    [0x90] = {"newarray", F_NEWARRAY, 0, G_NONE},
    [0x91] = {"anewarray", F_CP2, 0, G_NONE},
    [0x92] = {"arraylength", F_NONE, 0, G_NONE},
    [0x93] = {"athrow", F_NONE, 0, G_THROW},
    [0x94] = {"checkcast", F_TYPE, 0, G_NONE},
    [0x95] = {"instanceof", F_TYPE, 0, G_NONE},
    [0x96] = {"sinc_w", F_INC_W, 0, G_NONE},
    [0x97] = {"iinc_w", F_INC_W, 0, G_NONE},
    [0x98] = {"ifeq_w", F_BR2, 0, G_COND},
    [0x99] = {"ifne_w", F_BR2, 0, G_COND},
    [0x9A] = {"iflt_w", F_BR2, 0, G_COND},
    [0x9B] = {"ifge_w", F_BR2, 0, G_COND},
    [0x9C] = {"ifgt_w", F_BR2, 0, G_COND},
    [0x9D] = {"ifle_w", F_BR2, 0, G_COND},
    [0x9E] = {"ifnull_w", F_BR2, 0, G_COND},
    [0x9F] = {"ifnonnull_w", F_BR2, 0, G_COND},
    [0xA0] = {"if_acmpeq_w", F_BR2, 0, G_COND},
    [0xA1] = {"if_acmpne_w", F_BR2, 0, G_COND},
    [0xA2] = {"if_scmpeq_w", F_BR2, 0, G_COND},
    [0xA3] = {"if_scmpne_w", F_BR2, 0, G_COND},
    [0xA4] = {"if_scmplt_w", F_BR2, 0, G_COND},
    [0xA5] = {"if_scmpge_w", F_BR2, 0, G_COND},
    [0xA6] = {"if_scmpgt_w", F_BR2, 0, G_COND},
    [0xA7] = {"if_scmple_w", F_BR2, 0, G_COND},
    [0xA8] = {"goto_w", F_BR2, 0, G_GOTO},
    [0xA9] = {"getfield_a_w", F_CP2, 0, G_NONE},
    [0xAA] = {"getfield_b_w", F_CP2, 0, G_NONE},
    [0xAB] = {"getfield_s_w", F_CP2, 0, G_NONE},
    [0xAC] = {"getfield_i_w", F_CP2, 0, G_NONE},
    [0xAD] = {"getfield_a_this", F_CP1, 0, G_NONE},
    [0xAE] = {"getfield_b_this", F_CP1, 0, G_NONE},
    [0xAF] = {"getfield_s_this", F_CP1, 0, G_NONE},
    [0xB0] = {"getfield_i_this", F_CP1, 0, G_NONE},
    [0xB1] = {"putfield_a_w", F_CP2, 0, G_NONE},
    [0xB2] = {"putfield_b_w", F_CP2, 0, G_NONE},
    [0xB3] = {"putfield_s_w", F_CP2, 0, G_NONE},
    [0xB4] = {"putfield_i_w", F_CP2, 0, G_NONE},
    [0xB5] = {"putfield_a_this", F_CP1, 0, G_NONE},
    [0xB6] = {"putfield_b_this", F_CP1, 0, G_NONE},
    [0xB7] = {"putfield_s_this", F_CP1, 0, G_NONE},
    [0xB8] = {"putfield_i_this", F_CP1, 0, G_NONE},
    [0xFE] = {"impdep1", F_NONE, 0, G_NONE},
    [0xFF] = {"impdep2", F_NONE, 0, G_NONE},
};

static uint32_t id_of(uint32_t opcode)
{
    if (opcode <= 0xB8u) return opcode + 1u;
    if (opcode == 0xFEu) return XXBYTE_JAVACARD_ID_IMPDEP1;
    if (opcode == 0xFFu) return XXBYTE_JAVACARD_ID_IMPDEP2;
    return 0;
}

int xxbyte_javacard_opcode(uint32_t id)
{
    if (id >= 1u && id <= XXBYTE_JAVACARD_ID_PUTFIELD_I_THIS) return (int)(id - 1u);
    if (id == XXBYTE_JAVACARD_ID_IMPDEP1) return 0xFE;
    if (id == XXBYTE_JAVACARD_ID_IMPDEP2) return 0xFF;
    return -1;
}

const char *xxbyte_javacard_mnemonic(uint32_t id)
{
    int op = xxbyte_javacard_opcode(id);
    return op < 0 ? NULL : opcodes[op].name;
}

const char *xxbyte_javacard_type_name(uint32_t atype)
{
    switch (atype) {
        case 0: return "class";
        case XXBYTE_JAVACARD_T_BOOLEAN: return "boolean";
        case XXBYTE_JAVACARD_T_BYTE: return "byte";
        case XXBYTE_JAVACARD_T_SHORT: return "short";
        case XXBYTE_JAVACARD_T_INT: return "int";
        case XXBYTE_JAVACARD_T_REFERENCE: return "reference";
        default: return NULL;
    }
}

xxbyte_status xxbyte_javacard_parse_method_header(const uint8_t *data, size_t size, xxbyte_javacard_method_header *header)
{
    if (data == NULL || header == NULL) return XXBYTE_STATUS_INVALID_ARGUMENT;
    memset(header, 0, sizeof(*header));
    if (size < 2) return XXBYTE_STATUS_TRUNCATED;
    header->flags = (uint8_t)(data[0] >> 4);
    if (header->flags & XXBYTE_JAVACARD_METHOD_ACC_EXTENDED) {
        if (size < 4) return XXBYTE_STATUS_TRUNCATED;
        header->max_stack = data[1];
        header->nargs = data[2];
        header->max_locals = data[3];
        header->size = 4;
    } else {
        header->max_stack = (uint8_t)(data[0] & 0x0Fu);
        header->nargs = (uint8_t)(data[1] >> 4);
        header->max_locals = (uint8_t)(data[1] & 0x0Fu);
        header->size = 2;
    }
    return XXBYTE_STATUS_OK;
}

static int32_t s16(const uint8_t *p)
{
    return (int32_t)(int16_t)xxbyte_u16be(p);
}

static int32_t s32(const uint8_t *p)
{
    return (int32_t)xxbyte_u32be(p);
}

static void add(xxbyte_instruction *insn, uint8_t type, uint8_t kind, uint16_t flags, uint32_t size, int64_t value)
{
    xxbyte_operand *op = &insn->operands[insn->operand_count++];
    memset(op, 0, sizeof(*op));
    op->type = type;
    op->kind = kind;
    op->flags = flags;
    op->size = size;
    op->value = value;
}

#define IMM XXBYTE_OPERAND_IMMEDIATE
#define IDX XXBYTE_OPERAND_INDEX
#define SGN XXBYTE_OPERAND_FLAG_SIGNED

static xxbyte_status decode_switch(const jc_opcode *op, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    uint64_t header = form_sizes[op->form], count, entry, total;
    int64_t low = 0, high = 0;

    if (code_size < header) return XXBYTE_STATUS_TRUNCATED;
    if (op->form == F_STABLE) {
        low = s16(code + 3);
        high = s16(code + 5);
        entry = 2;
    } else if (op->form == F_ITABLE) {
        low = s32(code + 3);
        high = s32(code + 7);
        entry = 2;
    } else {
        count = xxbyte_u16be(code + 3);
        entry = op->form == F_SLOOKUP ? 4u : 6u;
    }
    if (op->form == F_STABLE || op->form == F_ITABLE) {
        if (high < low) return XXBYTE_STATUS_INVALID_INSTRUCTION;
        count = (uint64_t)(high - low) + 1u;
    }
    total = header + count * entry;
    if (total > code_size) return XXBYTE_STATUS_TRUNCATED;
    if (total > UINT32_MAX) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    insn->size = (uint32_t)total;
    insn->table_count = (uint32_t)count;
    insn->table_offset = (uint32_t)header;
    add(insn, XXBYTE_OPERAND_BRANCH, 0, 0, 2, (int64_t)address + s16(code + 1));
    if (op->form == F_STABLE || op->form == F_ITABLE) {
        uint32_t w = op->form == F_STABLE ? 2u : 4u;
        add(insn, IMM, 0, SGN, w, low);
        add(insn, IMM, 0, SGN, w, high);
    } else {
        add(insn, IMM, 0, 0, 2, (int64_t)count);
    }
    return XXBYTE_STATUS_OK;
}

static xxbyte_status jc_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    const jc_opcode *op = &opcodes[code[0]];
    const uint8_t *p = code + 1;
    const uint16_t implicit = XXBYTE_OPERAND_FLAG_IMPLICIT;

    (void)mode;
    (void)context;
    if (op->form == F_INVALID) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    insn->opcode = code[0];
    insn->id = id_of(code[0]);
    insn->group = op->group;
    insn->mnemonic = op->name;
    if (op->form >= F_STABLE) return decode_switch(op, code, code_size, address, insn);
    if (code_size < form_sizes[op->form]) return XXBYTE_STATUS_TRUNCATED;
    insn->size = form_sizes[op->form];
    switch (op->form) {
        case F_CONST: add(insn, IMM, 0, implicit | SGN, 0, op->value); break;
        case F_PUSH1: add(insn, IMM, 0, SGN, 1, (int8_t)p[0]); break;
        case F_PUSH2: add(insn, IMM, 0, SGN, 2, s16(p)); break;
        case F_PUSH4: add(insn, IMM, 0, SGN, 4, s32(p)); break;
        case F_LOCAL: add(insn, IDX, XXBYTE_INDEX_LOCAL, 0, 1, p[0]); break;
        case F_LOCAL_N: add(insn, IDX, XXBYTE_INDEX_LOCAL, implicit, 0, op->value); break;
        case F_INC:
            add(insn, IDX, XXBYTE_INDEX_LOCAL, 0, 1, p[0]);
            add(insn, IMM, 0, SGN, 1, (int8_t)p[1]);
            break;
        case F_INC_W:
            add(insn, IDX, XXBYTE_INDEX_LOCAL, 0, 1, p[0]);
            add(insn, IMM, 0, SGN, 2, s16(p + 1));
            break;
        case F_MN:
            add(insn, IMM, 0, 0, 1, p[0] >> 4);
            add(insn, IMM, 0, 0, 0, p[0] & 0x0Fu);
            break;
        case F_BR1: add(insn, XXBYTE_OPERAND_BRANCH, 0, 0, 1, (int64_t)address + (int8_t)p[0]); break;
        case F_BR2: add(insn, XXBYTE_OPERAND_BRANCH, 0, 0, 2, (int64_t)address + s16(p)); break;
        case F_CP1: add(insn, IDX, XXBYTE_INDEX_CONSTANT, 0, 1, p[0]); break;
        case F_CP2: add(insn, IDX, XXBYTE_INDEX_CONSTANT, 0, 2, xxbyte_u16be(p)); break;
        case F_IFACE:
            add(insn, IMM, 0, 0, 1, p[0]);
            add(insn, IDX, XXBYTE_INDEX_CONSTANT, 0, 2, xxbyte_u16be(p + 1));
            add(insn, IDX, XXBYTE_JAVACARD_INDEX_METHOD_TOKEN, 0, 1, p[3]);
            break;
        case F_NEWARRAY: add(insn, IMM, 0, 0, 1, p[0]); break;
        case F_TYPE:
            add(insn, IMM, 0, 0, 1, p[0]);
            add(insn, IDX, XXBYTE_INDEX_CONSTANT, 0, 2, xxbyte_u16be(p + 1));
            break;
        default: break;
    }
    return XXBYTE_STATUS_OK;
}

static xxbyte_status jc_check_mode(uint32_t mode)
{
    return mode == XXBYTE_JAVACARD_MODE_DEFAULT ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static xxbyte_status jc_switch_entry(const xxbyte_instruction *insn, uint32_t index, int64_t *key, int64_t *target)
{
    const uint8_t *t;
    uint32_t entry;

    switch (insn->opcode) {
        case XXBYTE_JAVACARD_OP_STABLESWITCH:
        case XXBYTE_JAVACARD_OP_ITABLESWITCH: entry = 2; break;
        case XXBYTE_JAVACARD_OP_SLOOKUPSWITCH: entry = 4; break;
        case XXBYTE_JAVACARD_OP_ILOOKUPSWITCH: entry = 6; break;
        default: return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    if (insn->operand_count < 2 || index >= insn->table_count ||
        (uint64_t)insn->table_offset + ((uint64_t)index + 1u) * entry > insn->size)
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    t = insn->code + insn->table_offset + (size_t)index * entry;
    if (entry == 2) {
        *key = insn->operands[1].value + (int64_t)index;
        *target = (int64_t)insn->address + s16(t);
    } else if (entry == 4) {
        *key = s16(t);
        *target = (int64_t)insn->address + s16(t + 2);
    } else {
        *key = s32(t);
        *target = (int64_t)insn->address + s16(t + 4);
    }
    return XXBYTE_STATUS_OK;
}

static int format_operand(const xxbyte_instruction *insn, uint32_t index, xxbyte_fmt *fmt)
{
    const xxbyte_operand *op = &insn->operands[index];

    if (op->type == IDX || op->type == XXBYTE_OPERAND_BRANCH) {
        int resolved = xxbyte_fmt_resolve(fmt, insn, index);
        if (resolved != 0) return resolved > 0;
    }
    if (op->type == IDX) return xxbyte_fmt_printf(fmt, op->kind == XXBYTE_INDEX_CONSTANT ? "#%llu" : "%llu", (unsigned long long)op->value);
    if (op->type == IMM && index == 0 && (insn->opcode == 0x90u || insn->opcode == 0x94u || insn->opcode == 0x95u)) {
        const char *name = xxbyte_javacard_type_name((uint32_t)op->value);
        if (name != NULL && (insn->opcode != 0x90u || (op->value >= 10 && op->value <= 13))) return xxbyte_fmt_str(fmt, name);
    }
    if (op->type == IMM && (op->flags & SGN) == 0) return xxbyte_fmt_printf(fmt, "%llu", (unsigned long long)op->value);
    return xxbyte_fmt_printf(fmt, "%lld", (long long)op->value);
}

static int format_switch(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    xxbyte_operand entry;
    uint32_t i;

    if (!xxbyte_fmt_str(fmt, " {")) return 0;
    memset(&entry, 0, sizeof(entry));
    entry.type = XXBYTE_OPERAND_BRANCH;
    entry.size = 2;
    for (i = 0; i < insn->table_count; ++i) {
        int64_t key;
        int resolved;
        if (jc_switch_entry(insn, i, &key, &entry.value) != XXBYTE_STATUS_OK || !xxbyte_fmt_printf(fmt, "%lld: ", (long long)key)) return 0;
        resolved = xxbyte_fmt_resolve_entry(fmt, insn, &entry);
        if (resolved < 0 || (resolved == 0 && !xxbyte_fmt_printf(fmt, "%lld", (long long)entry.value)) || !xxbyte_fmt_str(fmt, ", ")) return 0;
    }
    return insn->operand_count != 0 && xxbyte_fmt_str(fmt, "default: ") && format_operand(insn, 0, fmt) && xxbyte_fmt_char(fmt, '}');
}

static int jc_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    uint32_t i;
    int first = 1;

    if (insn->opcode >= XXBYTE_JAVACARD_OP_STABLESWITCH && insn->opcode <= XXBYTE_JAVACARD_OP_ILOOKUPSWITCH) return format_switch(insn, fmt);
    for (i = 0; i < insn->operand_count; ++i) {
        if (insn->operands[i].flags & XXBYTE_OPERAND_FLAG_IMPLICIT) continue;
        if (!xxbyte_fmt_str(fmt, first ? " " : ", ") || !format_operand(insn, i, fmt)) return 0;
        first = 0;
    }
    return 1;
}

const xxbyte_family_ops xxbyte_javacard_ops = {
    XXBYTE_FAMILY_JAVACARD, XXBYTE_JAVACARD_MODE_DEFAULT, jc_check_mode, jc_decode, jc_switch_entry, jc_format_operands, NULL, xxbyte_javacard_list_file,
};

#endif
