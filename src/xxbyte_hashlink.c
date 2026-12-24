/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * HashLink bytecode opcodes (see xxbyte_hashlink.h). The opcode numbers,
 * argument counts and the index encoding follow HashLink's src/opcodes.h
 * and src/code.c (MIT, Haxe Foundation), read for the facts.
 */

#include "xxbyte_hashlink_internal.h"

#if XXBYTE_USE_HASHLINK

/*
 * Operand kinds, one letter per encoded argument:
 *   R register, f function, g global, i int, d float, s string, b bytes
 *   (string before version 5), t type, F field, C enum constructor,
 *   k constant, j jump; '*' a count byte and that many registers (the call
 *   list); "S" is switch.
 */
typedef struct hl_opinfo {
    const char *name;
    const char *args;
    uint16_t group;
} hl_opinfo;

#define G_CALL XXBYTE_GROUP_CALL
#define G_COND XXBYTE_GROUP_CONDITIONAL

static const hl_opinfo hl_ops[XXBYTE_HASHLINK_OPCODE_COUNT] = {
    {"mov", "RR", 0},
    {"int", "Ri", 0},
    {"float", "Rd", 0},
    {"bool", "Rk", 0},
    {"bytes", "Rb", 0},
    {"string", "Rs", 0},
    {"null", "R", 0},
    {"add", "RRR", 0},
    {"sub", "RRR", 0},
    {"mul", "RRR", 0},
    {"sdiv", "RRR", 0},
    {"udiv", "RRR", 0},
    {"smod", "RRR", 0},
    {"umod", "RRR", 0},
    {"shl", "RRR", 0},
    {"sshr", "RRR", 0},
    {"ushr", "RRR", 0},
    {"and", "RRR", 0},
    {"or", "RRR", 0},
    {"xor", "RRR", 0},
    {"neg", "RR", 0},
    {"not", "RR", 0},
    {"incr", "R", 0},
    {"decr", "R", 0},
    {"call0", "Rf", G_CALL},
    {"call1", "RfR", G_CALL},
    {"call2", "RfRR", G_CALL},
    {"call3", "RfRRR", G_CALL},
    {"call4", "RfRRRR", G_CALL},
    {"calln", "Rf*", G_CALL},
    {"callmethod", "RF*", G_CALL},
    {"callthis", "RF*", G_CALL},
    {"callclosure", "RR*", G_CALL},
    {"staticclosure", "Rf", 0},
    {"instanceclosure", "RfR", 0},
    {"virtualclosure", "RRF", 0},
    {"getglobal", "Rg", 0},
    {"setglobal", "gR", 0},
    {"field", "RRF", 0},
    {"setfield", "RFR", 0},
    {"getthis", "RF", 0},
    {"setthis", "FR", 0},
    {"dynget", "RRs", 0},
    {"dynset", "RsR", 0},
    {"jtrue", "Rj", G_COND},
    {"jfalse", "Rj", G_COND},
    {"jnull", "Rj", G_COND},
    {"jnotnull", "Rj", G_COND},
    {"jslt", "RRj", G_COND},
    {"jsgte", "RRj", G_COND},
    {"jsgt", "RRj", G_COND},
    {"jslte", "RRj", G_COND},
    {"jult", "RRj", G_COND},
    {"jugte", "RRj", G_COND},
    {"jnotlt", "RRj", G_COND},
    {"jnotgte", "RRj", G_COND},
    {"jeq", "RRj", G_COND},
    {"jnoteq", "RRj", G_COND},
    {"jalways", "j", XXBYTE_GROUP_JUMP | XXBYTE_GROUP_STOP},
    {"todyn", "RR", 0},
    {"tosfloat", "RR", 0},
    {"toufloat", "RR", 0},
    {"toint", "RR", 0},
    {"safecast", "RR", 0},
    {"unsafecast", "RR", 0},
    {"tovirtual", "RR", 0},
    {"label", "", 0},
    {"ret", "R", XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP},
    {"throw", "R", XXBYTE_GROUP_THROW | XXBYTE_GROUP_STOP},
    {"rethrow", "R", XXBYTE_GROUP_THROW | XXBYTE_GROUP_STOP},
    {"switch", "S", XXBYTE_GROUP_SWITCH},
    {"nullcheck", "R", 0},
    {"trap", "Rj", 0},
    {"endtrap", "k", 0},
    {"geti8", "RRR", 0},
    {"geti16", "RRR", 0},
    {"getmem", "RRR", 0},
    {"getarray", "RRR", 0},
    {"seti8", "RRR", 0},
    {"seti16", "RRR", 0},
    {"setmem", "RRR", 0},
    {"setarray", "RRR", 0},
    {"new", "R", 0},
    {"arraysize", "RR", 0},
    {"type", "Rt", 0},
    {"gettype", "RR", 0},
    {"gettid", "RR", 0},
    {"ref", "RR", 0},
    {"unref", "RR", 0},
    {"setref", "RR", 0},
    {"makeenum", "RC*", 0},
    {"enumalloc", "RC", 0},
    {"enumindex", "RR", 0},
    {"enumfield", "RRCk", 0},
    {"setenumfield", "RkR", 0},
    {"assert", "", 0},
    {"refdata", "RR", 0},
    {"refoffset", "RRR", 0},
    {"nop", "", 0},
    {"prefetch", "Rkk", 0},
    {"asm", "kkR", 0},
    {"catch", "g", 0},
};

xxbyte_status xxbyte_hashlink_read_index(const uint8_t *p, size_t size, int32_t *value, uint32_t *width, int *negative_zero)
{
    uint32_t b, v, w;
    int neg = 0;
    if (!p || !size) return XXBYTE_STATUS_TRUNCATED;
    b = p[0];
    if (!(b & 0x80u)) {
        v = b;
        w = 1;
    } else if (!(b & 0x40u)) {
        if (size < 2) return XXBYTE_STATUS_TRUNCATED;
        v = (b & 31u) << 8 | p[1];
        neg = (b & 0x20u) != 0;
        w = 2;
    } else {
        if (size < 4) return XXBYTE_STATUS_TRUNCATED;
        v = (b & 31u) << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
        neg = (b & 0x20u) != 0;
        w = 4;
    }
    if (value) *value = neg ? -(int32_t)v : (int32_t)v;
    if (width) *width = w;
    if (negative_zero) *negative_zero = neg && v == 0;
    return XXBYTE_STATUS_OK;
}

uint32_t xxbyte_hashlink_canonical_width(int32_t value, int negative_zero)
{
    if (negative_zero) return 2;
    if (value >= 0) return value < 0x80 ? 1u : value < 0x2000 ? 2u : 4u;
    return value > -0x2000 ? 2u : 4u;
}

static uint8_t kind_of(char c, uint32_t mode, uint8_t *type)
{
    *type = XXBYTE_OPERAND_INDEX;
    switch (c) {
        case 'R': *type = XXBYTE_OPERAND_REGISTER; return 0;
        case 'f': return XXBYTE_INDEX_FUNCTION;
        case 'g': return XXBYTE_INDEX_GLOBAL;
        case 'i': return XXBYTE_HASHLINK_INDEX_INT;
        case 'd': return XXBYTE_HASHLINK_INDEX_FLOAT;
        case 's': return XXBYTE_HASHLINK_INDEX_STRING;
        case 'b': return mode < XXBYTE_HASHLINK_MODE_HL5 ? XXBYTE_HASHLINK_INDEX_STRING : XXBYTE_HASHLINK_INDEX_BYTES;
        case 't': return XXBYTE_HASHLINK_INDEX_TYPE;
        case 'F': return XXBYTE_HASHLINK_INDEX_FIELD;
        case 'C': return XXBYTE_HASHLINK_INDEX_CONSTRUCT;
        default: *type = XXBYTE_OPERAND_IMMEDIATE; return 0; /* k, j */
    }
}

/* Reads one index argument at code[*pos] into a new operand. unsigned_only:
 * the reader rejects a negative value here (UINDEX). */
static xxbyte_status arg(xxbyte_instruction *insn, const uint8_t *code, size_t size, size_t *pos, uint8_t type, uint8_t kind, uint16_t flags,
                         int unsigned_only)
{
    int32_t v;
    uint32_t w;
    int nz;
    xxbyte_operand *op;
    xxbyte_status st = xxbyte_hashlink_read_index(code + *pos, size - *pos, &v, &w, &nz);
    if (st != XXBYTE_STATUS_OK) return st;
    if (unsigned_only && v < 0) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    op = &insn->operands[insn->operand_count++];
    op->type = type;
    op->kind = kind;
    op->flags = (uint16_t)(flags | (nz ? XXBYTE_HASHLINK_OPERAND_FLAG_NEGZERO : 0u));
    if (type == XXBYTE_OPERAND_IMMEDIATE) op->flags |= XXBYTE_OPERAND_FLAG_SIGNED;
    op->size = w;
    op->value = v;
    *pos += w;
    return XXBYTE_STATUS_OK;
}

static xxbyte_status hl_check_mode(uint32_t mode)
{
    return mode == XXBYTE_HASHLINK_MODE_HL4 || mode == XXBYTE_HASHLINK_MODE_HL5 ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static xxbyte_status hl_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    uint32_t op = code[0];
    const hl_opinfo *info;
    const char *a;
    size_t pos = 1;
    xxbyte_status st;
    (void)context;
    (void)address;
    if (op >= XXBYTE_HASHLINK_OPCODE_COUNT) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    info = &hl_ops[op];
    insn->opcode = op;
    insn->id = op + 1u;
    insn->mnemonic = info->name;
    insn->group = info->group;
    if (info->args[0] == 'S') {
        int32_t count = 0;
        uint32_t i;
        if ((st = arg(insn, code, code_size, &pos, XXBYTE_OPERAND_REGISTER, 0, 0, 1)) != XXBYTE_STATUS_OK) return st;
        if ((st = arg(insn, code, code_size, &pos, XXBYTE_OPERAND_IMMEDIATE, 0, XXBYTE_HASHLINK_OPERAND_FLAG_COUNT, 1)) != XXBYTE_STATUS_OK) return st;
        count = (int32_t)insn->operands[1].value;
        if ((size_t)count > code_size - pos) return XXBYTE_STATUS_TRUNCATED; /* every entry takes a byte at least */
        insn->operands[1].flags &= (uint16_t)~XXBYTE_OPERAND_FLAG_SIGNED;
        insn->table_count = (uint32_t)count;
        insn->table_offset = (uint32_t)pos;
        for (i = 0; i < (uint32_t)count; ++i) {
            int32_t v;
            uint32_t w;
            if ((st = xxbyte_hashlink_read_index(code + pos, code_size - pos, &v, &w, NULL)) != XXBYTE_STATUS_OK) return st;
            if (v < 0) return XXBYTE_STATUS_INVALID_INSTRUCTION;
            pos += w;
        }
        if ((st = arg(insn, code, code_size, &pos, XXBYTE_OPERAND_IMMEDIATE, 0, XXBYTE_HASHLINK_OPERAND_FLAG_JUMP, 1)) != XXBYTE_STATUS_OK) return st;
        insn->size = (uint32_t)pos;
        return XXBYTE_STATUS_OK;
    }
    for (a = info->args; *a; ++a) {
        uint8_t type, kind;
        if (*a == '*') {
            uint32_t count, i;
            xxbyte_operand *o;
            if (pos >= code_size) return XXBYTE_STATUS_TRUNCATED;
            count = code[pos];
            o = &insn->operands[insn->operand_count++];
            o->type = XXBYTE_OPERAND_IMMEDIATE;
            o->flags = XXBYTE_HASHLINK_OPERAND_FLAG_COUNT;
            o->size = 1;
            o->value = count;
            ++pos;
            insn->table_count = count;
            insn->table_offset = (uint32_t)pos;
            for (i = 0; i < count; ++i) {
                uint32_t w;
                if ((st = xxbyte_hashlink_read_index(code + pos, code_size - pos, NULL, &w, NULL)) != XXBYTE_STATUS_OK) return st;
                pos += w;
            }
            continue;
        }
        kind = kind_of(*a, mode, &type);
        if ((st = arg(insn, code, code_size, &pos, type, kind, *a == 'j' ? XXBYTE_HASHLINK_OPERAND_FLAG_JUMP : 0u, 0)) != XXBYTE_STATUS_OK) return st;
    }
    insn->size = (uint32_t)pos;
    return XXBYTE_STATUS_OK;
}

xxbyte_status xxbyte_hashlink_table_entry(const xxbyte_instruction *instruction, uint32_t index, int32_t *value, uint32_t *width, int *negative_zero)
{
    size_t pos;
    uint32_t i;
    if (!instruction || instruction->family != XXBYTE_FAMILY_HASHLINK || !instruction->code || index >= instruction->table_count ||
        instruction->table_offset >= instruction->size)
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    pos = instruction->table_offset;
    for (i = 0;; ++i) {
        int32_t v;
        uint32_t w;
        int nz;
        xxbyte_status st = xxbyte_hashlink_read_index(instruction->code + pos, instruction->size - pos, &v, &w, &nz);
        if (st != XXBYTE_STATUS_OK) return st;
        if (i == index) {
            if (value) *value = v;
            if (width) *width = w;
            if (negative_zero) *negative_zero = nz;
            return XXBYTE_STATUS_OK;
        }
        pos += w;
    }
}

static xxbyte_status hl_switch_entry(const xxbyte_instruction *instruction, uint32_t index, int64_t *key, int64_t *target)
{
    int32_t v;
    xxbyte_status st;
    if (!(instruction->group & XXBYTE_GROUP_SWITCH)) return XXBYTE_STATUS_INVALID_ARGUMENT;
    st = xxbyte_hashlink_table_entry(instruction, index, &v, NULL, NULL);
    if (st != XXBYTE_STATUS_OK) return st;
    if (key) *key = index;
    if (target) *target = v;
    return XXBYTE_STATUS_OK;
}

/* ---- text ---- */

static const char *prefix_of(const xxbyte_operand *op)
{
    if (op->type == XXBYTE_OPERAND_REGISTER) return "r";
    if (op->type != XXBYTE_OPERAND_INDEX) return "";
    switch (op->kind) {
        case XXBYTE_INDEX_FUNCTION: return "f";
        case XXBYTE_INDEX_GLOBAL: return "g";
        case XXBYTE_HASHLINK_INDEX_INT: return "i";
        case XXBYTE_HASHLINK_INDEX_FLOAT: return "d";
        case XXBYTE_HASHLINK_INDEX_STRING: return "s";
        case XXBYTE_HASHLINK_INDEX_BYTES: return "b";
        case XXBYTE_HASHLINK_INDEX_TYPE: return "t";
        case XXBYTE_HASHLINK_INDEX_FIELD: return "fld";
        case XXBYTE_HASHLINK_INDEX_CONSTRUCT: return "ctr";
        default: return "";
    }
}

/* prefix, value ("-0" for a negative zero, "+n" for jumps), ":width" when
 * the width is not the writer's. */
static int put_value(xxbyte_fmt *fmt, const char *prefix, int32_t value, uint32_t width, int nz, int jump)
{
    if (!xxbyte_fmt_str(fmt, prefix)) return 0;
    if (nz) {
        if (!xxbyte_fmt_str(fmt, "-0")) return 0;
    } else if (jump && value >= 0) {
        if (!xxbyte_fmt_printf(fmt, "+%d", (int)value)) return 0;
    } else if (!xxbyte_fmt_printf(fmt, "%d", (int)value)) {
        return 0;
    }
    if (width != xxbyte_hashlink_canonical_width(value, nz) && !xxbyte_fmt_printf(fmt, ":%u", (unsigned)width)) return 0;
    return 1;
}

static int put_operand(const xxbyte_instruction *insn, uint32_t index, xxbyte_fmt *fmt)
{
    const xxbyte_operand *op = &insn->operands[index];
    if (op->type == XXBYTE_OPERAND_INDEX) {
        int r = xxbyte_fmt_resolve(fmt, insn, index);
        if (r < 0) return 0;
        if (r > 0) return 1;
    }
    return put_value(fmt, prefix_of(op), (int32_t)op->value, op->size, (op->flags & XXBYTE_HASHLINK_OPERAND_FLAG_NEGZERO) != 0,
                     (op->flags & XXBYTE_HASHLINK_OPERAND_FLAG_JUMP) != 0);
}

/* The table entries: registers ("r1, r2") or jumps ("+2, +0"). */
static int put_table(const xxbyte_instruction *insn, xxbyte_fmt *fmt, const char *prefix, int jump)
{
    uint32_t i;
    for (i = 0; i < insn->table_count; ++i) {
        int32_t v;
        uint32_t w;
        int nz;
        if (xxbyte_hashlink_table_entry(insn, i, &v, &w, &nz) != XXBYTE_STATUS_OK) return 0;
        if (i && !xxbyte_fmt_str(fmt, ", ")) return 0;
        if (!put_value(fmt, prefix, v, w, nz, jump)) return 0;
    }
    return 1;
}

static int hl_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    uint32_t i, op = insn->opcode;
    if (insn->operand_count == 0) return 1;
    if (!xxbyte_fmt_char(fmt, ' ')) return 0;
    if (op == HL_OP_SWITCH) {
        return put_operand(insn, 0, fmt) && xxbyte_fmt_str(fmt, ", [") && put_table(insn, fmt, "", 1) && xxbyte_fmt_str(fmt, "], ") &&
               put_operand(insn, 2, fmt);
    }
    if (op >= HL_OP_CALL0 && op <= HL_OP_CALL4) {
        /* call0..call4: dst, f(args) */
        if (!put_operand(insn, 0, fmt) || !xxbyte_fmt_str(fmt, ", ") || !put_operand(insn, 1, fmt) || !xxbyte_fmt_char(fmt, '(')) return 0;
        for (i = 2; i < insn->operand_count; ++i)
            if ((i > 2 && !xxbyte_fmt_str(fmt, ", ")) || !put_operand(insn, i, fmt)) return 0;
        return xxbyte_fmt_char(fmt, ')');
    }
    if ((op >= HL_OP_CALLN && op <= HL_OP_CALLCLOSURE) || op == HL_OP_MAKEENUM) {
        return put_operand(insn, 0, fmt) && xxbyte_fmt_str(fmt, ", ") && put_operand(insn, 1, fmt) && xxbyte_fmt_char(fmt, '(') &&
               put_table(insn, fmt, "r", 0) && xxbyte_fmt_char(fmt, ')');
    }
    for (i = 0; i < insn->operand_count; ++i)
        if ((i && !xxbyte_fmt_str(fmt, ", ")) || !put_operand(insn, i, fmt)) return 0;
    return 1;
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

const char *xxbyte_hashlink_opcode_name(uint32_t opcode)
{
    return opcode < XXBYTE_HASHLINK_OPCODE_COUNT ? hl_ops[opcode].name : NULL;
}

int32_t xxbyte_hashlink_opcode_from_name(const char *name)
{
    uint32_t i;
    if (!name) return -1;
    for (i = 0; i < XXBYTE_HASHLINK_OPCODE_COUNT; ++i)
        if (ieq(hl_ops[i].name, name)) return (int32_t)i;
    return -1;
}

const char *xxbyte_hashlink_mode_name(uint32_t mode)
{
    return mode == XXBYTE_HASHLINK_MODE_HL5 ? "hl5" : mode == XXBYTE_HASHLINK_MODE_HL4 ? "hl4" : NULL;
}

xxbyte_status xxbyte_hashlink_mode_from_name(const char *name, uint32_t *mode)
{
    if (!name || !mode) return XXBYTE_STATUS_INVALID_ARGUMENT;
    if (ieq(name, "hl5") || ieq(name, "hashlink") || ieq(name, "hl")) {
        *mode = XXBYTE_HASHLINK_MODE_HL5;
        return XXBYTE_STATUS_OK;
    }
    if (ieq(name, "hl4")) {
        *mode = XXBYTE_HASHLINK_MODE_HL4;
        return XXBYTE_STATUS_OK;
    }
    return XXBYTE_STATUS_UNSUPPORTED_MODE;
}

const xxbyte_family_ops xxbyte_hashlink_ops = {
    XXBYTE_FAMILY_HASHLINK, XXBYTE_HASHLINK_MODE_DEFAULT, hl_check_mode, hl_decode, hl_switch_entry, hl_format_operands, NULL, xxbyte_hashlink_list_file,
};

#endif
