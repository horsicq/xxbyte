/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Neko VM opcodes (see xxbyte_neko.h). Written from the published
 * description of the Neko bytecode format (opcode names and numbers, which
 * take a parameter, the opcode byte forms); no Neko source is used.
 */

#include "xxbyte_neko_internal.h"

#if XXBYTE_USE_NEKO

/* Parameter kinds: 0 none, 'k' constant, 'l' local (stack), 'g' global,
 * 'e' environment, 'f' field hash, 'b' builtin hash, 'j' jump, 't' table. */
typedef struct neko_opinfo {
    const char *name;
    char param;
    uint16_t group;
} neko_opinfo;

static const neko_opinfo neko_ops[XXBYTE_NEKO_OPCODE_COUNT] = {
    {"AccNull", 0, 0},
    {"AccTrue", 0, 0},
    {"AccFalse", 0, 0},
    {"AccThis", 0, 0},
    {"AccInt", 'k', 0},
    {"AccStack", 'l', 0},
    {"AccGlobal", 'g', 0},
    {"AccEnv", 'e', 0},
    {"AccField", 'f', 0},
    {"AccArray", 0, 0},
    {"AccIndex", 'k', 0},
    {"AccBuiltin", 'b', 0},
    {"SetStack", 'l', 0},
    {"SetGlobal", 'g', 0},
    {"SetEnv", 'e', 0},
    {"SetField", 'f', 0},
    {"SetArray", 0, 0},
    {"SetIndex", 'k', 0},
    {"SetThis", 0, 0},
    {"Push", 0, 0},
    {"Pop", 'k', 0},
    {"Call", 'k', XXBYTE_GROUP_CALL},
    {"ObjCall", 'k', XXBYTE_GROUP_CALL},
    {"Jump", 'j', XXBYTE_GROUP_JUMP | XXBYTE_GROUP_STOP},
    {"JumpIf", 'j', XXBYTE_GROUP_CONDITIONAL},
    {"JumpIfNot", 'j', XXBYTE_GROUP_CONDITIONAL},
    {"Trap", 'j', 0},
    {"EndTrap", 0, 0},
    {"Ret", 'k', XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP},
    {"MakeEnv", 'k', 0},
    {"MakeArray", 'k', 0},
    {"Bool", 0, 0},
    {"IsNull", 0, 0},
    {"IsNotNull", 0, 0},
    {"Add", 0, 0},
    {"Sub", 0, 0},
    {"Mult", 0, 0},
    {"Div", 0, 0},
    {"Mod", 0, 0},
    {"Shl", 0, 0},
    {"Shr", 0, 0},
    {"UShr", 0, 0},
    {"Or", 0, 0},
    {"And", 0, 0},
    {"Xor", 0, 0},
    {"Eq", 0, 0},
    {"Neq", 0, 0},
    {"Gt", 0, 0},
    {"Gte", 0, 0},
    {"Lt", 0, 0},
    {"Lte", 0, 0},
    {"Not", 0, 0},
    {"TypeOf", 0, 0},
    {"Compare", 0, 0},
    {"Hash", 0, 0},
    {"New", 0, 0},
    {"JumpTable", 't', 0},
    {"Apply", 'k', XXBYTE_GROUP_CALL},
    {"AccStack0", 0, 0},
    {"AccStack1", 0, 0},
    {"AccIndex0", 0, 0},
    {"AccIndex1", 0, 0},
    {"PhysCompare", 0, 0},
    {"TailCall", 'k', XXBYTE_GROUP_CALL | XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP},
};

#define NEKO_OP_JUMP 23u
#define NEKO_OP_JUMPTABLE 56u

/* One opcode at code[0..size): opcode, parameter presence, value and width. */
xxbyte_status xxbyte_neko_read_op(const uint8_t *code, size_t size, uint32_t *opcode, int *has_param, int32_t *param, uint32_t *width)
{
    uint32_t t;
    if (!size) return XXBYTE_STATUS_TRUNCATED;
    t = code[0];
    *param = 0;
    switch (t & 3u) {
        case 0:
            *opcode = t >> 2;
            *has_param = 0;
            *width = 0;
            return XXBYTE_STATUS_OK;
        case 1:
            *opcode = t >> 3;
            *has_param = 1;
            *param = (int32_t)((t >> 2) & 1u);
            *width = 0;
            return XXBYTE_STATUS_OK;
        case 2:
            if (size < 2) return XXBYTE_STATUS_TRUNCATED;
            *opcode = t >> 2;
            *has_param = 1;
            *param = code[1];
            *width = 1;
            return XXBYTE_STATUS_OK;
        default:
            if (size < 5) return XXBYTE_STATUS_TRUNCATED;
            *opcode = t >> 2;
            *has_param = 1;
            *param = (int32_t)((uint32_t)code[1] | (uint32_t)code[2] << 8 | (uint32_t)code[3] << 16 | (uint32_t)code[4] << 24);
            *width = 4;
            return XXBYTE_STATUS_OK;
    }
}

uint32_t xxbyte_neko_canonical_width(uint32_t opcode, int32_t param)
{
    if (opcode < 32u && (param == 0 || param == 1)) return 0;
    return param >= 0 && param <= 255 ? 1u : 4u;
}

static uint8_t kind_of(char c, uint8_t *type)
{
    *type = XXBYTE_OPERAND_INDEX;
    switch (c) {
        case 'l': return XXBYTE_INDEX_LOCAL;
        case 'g': return XXBYTE_INDEX_GLOBAL;
        case 'e': return XXBYTE_INDEX_UPVALUE;
        case 'f': return XXBYTE_NEKO_INDEX_FIELD;
        case 'b': return XXBYTE_NEKO_INDEX_BUILTIN;
        default: *type = XXBYTE_OPERAND_IMMEDIATE; return 0;
    }
}

static xxbyte_status neko_check_mode(uint32_t mode)
{
    return mode == XXBYTE_NEKO_MODE_NEKO2 ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static xxbyte_status neko_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    uint32_t op, width;
    int has;
    int32_t param;
    const neko_opinfo *info;
    xxbyte_operand *o;
    xxbyte_status st;
    (void)mode;
    (void)context;
    (void)address;
    st = xxbyte_neko_read_op(code, code_size, &op, &has, &param, &width);
    if (st != XXBYTE_STATUS_OK) return st;
    if (op >= XXBYTE_NEKO_OPCODE_COUNT) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    info = &neko_ops[op];
    /* the loader rejects a parameter where the opcode takes none, and the reverse */
    if (has != (info->param != 0)) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    insn->opcode = op;
    insn->id = op + 1u;
    insn->mnemonic = info->name;
    insn->group = info->group;
    insn->size = 1u + width;
    if (!has) return XXBYTE_STATUS_OK;
    o = &insn->operands[insn->operand_count++];
    o->kind = kind_of(info->param, &o->type);
    o->size = width;
    o->value = param;
    if (o->type == XXBYTE_OPERAND_IMMEDIATE) o->flags = XXBYTE_OPERAND_FLAG_SIGNED;
    if (info->param == 'j') o->flags |= XXBYTE_NEKO_OPERAND_FLAG_JUMP;
    if (op == NEKO_OP_JUMPTABLE && param > 0 && (size_t)param <= code_size - insn->size) {
        /* the table: count Jump opcodes */
        size_t pos = insn->size;
        int32_t i;
        for (i = 0; i < param; ++i) {
            uint32_t jop, jw;
            int jhas;
            int32_t jp;
            if (xxbyte_neko_read_op(code + pos, code_size - pos, &jop, &jhas, &jp, &jw) != XXBYTE_STATUS_OK || jop != NEKO_OP_JUMP || !jhas) break;
            pos += 1u + jw;
        }
        if (i == param) {
            insn->table_count = (uint32_t)param;
            insn->table_offset = insn->size;
            insn->size = (uint32_t)pos;
            insn->group = XXBYTE_GROUP_SWITCH;
        }
    }
    return XXBYTE_STATUS_OK;
}

xxbyte_status xxbyte_neko_table_entry(const xxbyte_instruction *instruction, uint32_t index, int32_t *offset, uint32_t *width)
{
    size_t pos;
    uint32_t i;
    if (!instruction || instruction->family != XXBYTE_FAMILY_NEKO || !instruction->code || index >= instruction->table_count) return XXBYTE_STATUS_INVALID_ARGUMENT;
    pos = instruction->table_offset;
    for (i = 0;; ++i) {
        uint32_t op, w;
        int has;
        int32_t p;
        xxbyte_status st = xxbyte_neko_read_op(instruction->code + pos, instruction->size - pos, &op, &has, &p, &w);
        if (st != XXBYTE_STATUS_OK) return st;
        if (i == index) {
            if (offset) *offset = p;
            if (width) *width = w;
            return XXBYTE_STATUS_OK;
        }
        pos += 1u + w;
    }
}

static xxbyte_status neko_switch_entry(const xxbyte_instruction *instruction, uint32_t index, int64_t *key, int64_t *target)
{
    int32_t off;
    xxbyte_status st;
    if (!(instruction->group & XXBYTE_GROUP_SWITCH)) return XXBYTE_STATUS_INVALID_ARGUMENT;
    st = xxbyte_neko_table_entry(instruction, index, &off, NULL);
    if (st != XXBYTE_STATUS_OK) return st;
    /* each table Jump is two code words, after the JumpTable's two */
    if (key) *key = index;
    if (target) *target = (int64_t)off + 2 + 2 * (int64_t)index;
    return XXBYTE_STATUS_OK;
}

/* ---- text ---- */

static int put_param(xxbyte_fmt *fmt, uint32_t opcode, int32_t value, uint32_t width, int jump)
{
    if (jump && value >= 0) {
        if (!xxbyte_fmt_printf(fmt, "+%d", (int)value)) return 0;
    } else if (!xxbyte_fmt_printf(fmt, "%d", (int)value)) {
        return 0;
    }
    if (width != xxbyte_neko_canonical_width(opcode, value) && !xxbyte_fmt_printf(fmt, ":%u", (unsigned)width)) return 0;
    return 1;
}

static int neko_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    const xxbyte_operand *op;
    uint32_t i;
    size_t pos;
    if (!insn->operand_count) return 1;
    op = &insn->operands[0];
    if (!xxbyte_fmt_char(fmt, ' ')) return 0;
    if (op->type == XXBYTE_OPERAND_INDEX) {
        int r = xxbyte_fmt_resolve(fmt, insn, 0);
        if (r < 0) return 0;
        if (r > 0) return 1;
    }
    if (!put_param(fmt, insn->opcode, (int32_t)op->value, op->size, (op->flags & XXBYTE_NEKO_OPERAND_FLAG_JUMP) != 0)) return 0;
    if (!insn->table_count) return 1;
    if (!xxbyte_fmt_str(fmt, " [")) return 0;
    /* one pass over the table (xxbyte_neko_table_entry per entry would be quadratic) */
    pos = insn->table_offset;
    for (i = 0; i < insn->table_count; ++i) {
        uint32_t jop, w;
        int jhas;
        int32_t off;
        if (!insn->code || pos > insn->size || xxbyte_neko_read_op(insn->code + pos, insn->size - pos, &jop, &jhas, &off, &w) != XXBYTE_STATUS_OK) return 0;
        pos += 1u + w;
        if ((i && !xxbyte_fmt_str(fmt, ", ")) || !put_param(fmt, NEKO_OP_JUMP, off, w, 1)) return 0;
    }
    return xxbyte_fmt_char(fmt, ']');
}

/* ---- public API ---- */

static int ieq(const char *a, const char *b)
{
    for (; *a && *b; ++a, ++b) {
        char x = *a >= 'A' && *a <= 'Z' ? (char)(*a + 32) : *a;
        char y = *b >= 'A' && *b <= 'Z' ? (char)(*b + 32) : *b;
        if (x != y) return 0;
    }
    return *a == *b;
}

const char *xxbyte_neko_opcode_name(uint32_t opcode)
{
    return opcode < XXBYTE_NEKO_OPCODE_COUNT ? neko_ops[opcode].name : NULL;
}

int xxbyte_neko_opcode_has_param(uint32_t opcode)
{
    return opcode < XXBYTE_NEKO_OPCODE_COUNT && neko_ops[opcode].param != 0;
}

int32_t xxbyte_neko_opcode_from_name(const char *name)
{
    uint32_t i;
    if (!name) return -1;
    for (i = 0; i < XXBYTE_NEKO_OPCODE_COUNT; ++i)
        if (ieq(neko_ops[i].name, name)) return (int32_t)i;
    return -1;
}

int32_t xxbyte_neko_hash(const char *name)
{
    /* Neko ints are 31 bits: acc = 223 * acc + c, kept to 31 bits signed */
    uint32_t acc = 0;
    if (!name) return 0;
    for (; *name; ++name) {
        acc = acc * 223u + (unsigned char)*name;
        acc = (uint32_t)((int32_t)(acc << 1) >> 1);
    }
    return (int32_t)acc;
}

const char *xxbyte_neko_mode_name(uint32_t mode)
{
    return mode == XXBYTE_NEKO_MODE_NEKO2 ? "neko2" : NULL;
}

xxbyte_status xxbyte_neko_mode_from_name(const char *name, uint32_t *mode)
{
    if (!name || !mode) return XXBYTE_STATUS_INVALID_ARGUMENT;
    if (ieq(name, "neko2") || ieq(name, "neko")) {
        *mode = XXBYTE_NEKO_MODE_NEKO2;
        return XXBYTE_STATUS_OK;
    }
    return XXBYTE_STATUS_UNSUPPORTED_MODE;
}

const xxbyte_family_ops xxbyte_neko_ops = {
    XXBYTE_FAMILY_NEKO, XXBYTE_NEKO_MODE_DEFAULT, neko_check_mode, neko_decode, neko_switch_entry, neko_format_operands, NULL, xxbyte_neko_list_file,
};

#endif
