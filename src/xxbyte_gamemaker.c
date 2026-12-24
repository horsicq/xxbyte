/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * GameMaker VM bytecode (versions 13..17): one instruction per decode, text
 * in UndertaleModTool's disassembly syntax (see xxbyte_gamemaker.h). The
 * encodings and the text were established by running UndertaleModTool's
 * CLI as a black box on generated data files (tools/gamemaker/).
 */

#include "xxbyte_gamemaker_internal.h"

#include <string.h>

#if XXBYTE_USE_GAMEMAKER

#define T_DOUBLE XXBYTE_GAMEMAKER_TYPE_DOUBLE
#define T_INT32 XXBYTE_GAMEMAKER_TYPE_INT32
#define T_INT64 XXBYTE_GAMEMAKER_TYPE_INT64
#define T_VARIABLE XXBYTE_GAMEMAKER_TYPE_VARIABLE
#define T_STRING XXBYTE_GAMEMAKER_TYPE_STRING
#define T_INT16 XXBYTE_GAMEMAKER_TYPE_INT16

static const char *const gm_names[XXBYTE_GAMEMAKER_ID_COUNT] = {
    NULL,       "conv",     "mul",      "div",      "rem",        "mod",        "add",       "sub",       "and",      "or",          "xor",
    "neg",      "not",      "shl",      "shr",      "cmp",        "pop",        "pushi",     "dup",       "callv",    "ret",         "exit",
    "popz",     "b",        "bt",       "bf",       "pushenv",    "popenv",     "push",      "pushloc",   "pushglb",  "pushbltn",    "call",
    "chkindex", "pushaf",   "popaf",    "pushac",   "setowner",   "isstaticok", "setstatic", "savearef",  "restorearef", "chknullish", "pushref",
    "break",
};

/* Opcodes of versions 15+ and of 13/14, by id (0: none). */
static const uint8_t gm_new_op[XXBYTE_GAMEMAKER_ID_COUNT] = {
    0,    0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x45, 0x84, 0x86, 0x99, 0x9C, 0x9D, 0x9E,
    0xB6, 0xB7, 0xB8, 0xBA, 0xBB, 0xC0, 0xC1, 0xC2, 0xC3, 0xD9, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
};
static const uint8_t gm_old_op[XXBYTE_GAMEMAKER_ID_COUNT] = {
    0,    0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x11, 0x41, 0,    0x82, 0,    0x9D, 0x9E, 0x9F,
    0xB7, 0xB8, 0xB9, 0xBB, 0xBC, 0xC0, 0,    0,    0,    0xDA, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
};

static const char *const gm_types[16] = {"d",  "f",  "i",  "l",  "b",  "v",  "s",  "instance", "delete", "undefined", "unsignedint",
                                         "11", "12", "13", "14", "e"};
static const char *const gm_comparisons[7] = {NULL, "LT", "LTE", "EQ", "NEQ", "GTE", "GT"};

int xxbyte_gamemaker_mode_ok(uint32_t mode)
{
    return mode >= XXBYTE_GAMEMAKER_MODE_BC13 && mode <= XXBYTE_GAMEMAKER_MODE_BC17;
}

uint32_t xxbyte_gamemaker_shape(uint32_t id)
{
    switch (id) {
        case XXBYTE_GAMEMAKER_ID_NEG:
        case XXBYTE_GAMEMAKER_ID_NOT:
        case XXBYTE_GAMEMAKER_ID_RET:
        case XXBYTE_GAMEMAKER_ID_EXIT:
        case XXBYTE_GAMEMAKER_ID_POPZ: return GM_SHAPE_UNARY;
        case XXBYTE_GAMEMAKER_ID_CMP: return GM_SHAPE_CMP;
        case XXBYTE_GAMEMAKER_ID_POP: return GM_SHAPE_POP;
        case XXBYTE_GAMEMAKER_ID_PUSHI:
        case XXBYTE_GAMEMAKER_ID_PUSH:
        case XXBYTE_GAMEMAKER_ID_PUSHLOC:
        case XXBYTE_GAMEMAKER_ID_PUSHGLB:
        case XXBYTE_GAMEMAKER_ID_PUSHBLTN: return GM_SHAPE_PUSH;
        case XXBYTE_GAMEMAKER_ID_DUP: return GM_SHAPE_DUP;
        case XXBYTE_GAMEMAKER_ID_CALLV: return GM_SHAPE_CALLV;
        case XXBYTE_GAMEMAKER_ID_CALL: return GM_SHAPE_CALL;
        case XXBYTE_GAMEMAKER_ID_B:
        case XXBYTE_GAMEMAKER_ID_BT:
        case XXBYTE_GAMEMAKER_ID_BF:
        case XXBYTE_GAMEMAKER_ID_PUSHENV:
        case XXBYTE_GAMEMAKER_ID_POPENV: return GM_SHAPE_BRANCH;
        default: break;
    }
    if (id >= XXBYTE_GAMEMAKER_ID_CHKINDEX && id <= XXBYTE_GAMEMAKER_ID_BREAK) {
        return GM_SHAPE_BREAK;
    }
    return id != 0 && id < XXBYTE_GAMEMAKER_ID_COUNT ? GM_SHAPE_BINARY : 0u;
}

uint32_t xxbyte_gamemaker_lookup(uint32_t mode, uint32_t op, uint32_t *shape, uint32_t *comparison)
{
    uint32_t id;

    *comparison = 0;
    *shape = 0;
    if (op == 0xFF) {
        *shape = GM_SHAPE_BREAK;
        return XXBYTE_GAMEMAKER_ID_BREAK; /* refined by the caller */
    }
    if (mode <= XXBYTE_GAMEMAKER_MODE_BC14) {
        if (op >= 0x11 && op <= 0x16) {
            *comparison = op - 0x10;
            *shape = GM_SHAPE_CMP;
            return XXBYTE_GAMEMAKER_ID_CMP;
        }
        for (id = 1; id < XXBYTE_GAMEMAKER_ID_CHKINDEX; ++id) {
            if (gm_old_op[id] != 0 && gm_old_op[id] == op && id != XXBYTE_GAMEMAKER_ID_CMP) {
                *shape = xxbyte_gamemaker_shape(id);
                return id;
            }
        }
        /* a newer opcode (op is no old one, which returned above) */
        for (id = 1; id < XXBYTE_GAMEMAKER_ID_CHKINDEX; ++id) {
            if (gm_new_op[id] == op) {
                *shape = xxbyte_gamemaker_shape(id);
                return id;
            }
        }
        return 0;
    }
    for (id = 1; id < XXBYTE_GAMEMAKER_ID_CHKINDEX; ++id) {
        if (gm_new_op[id] == op) {
            *shape = xxbyte_gamemaker_shape(id);
            return id;
        }
    }
    return 0;
}

int32_t xxbyte_gamemaker_branch_offset(uint32_t mode, uint32_t word)
{
    uint32_t low = word & 0xFFFFFFu;
    if (mode <= XXBYTE_GAMEMAKER_MODE_BC14) {
        /* versions 13/14: a 24-bit signed offset */
        return (int32_t)((low & 0x800000u) != 0 ? low | 0xFF000000u : low);
    }
    /* 15+: sign bit 22; bit 23 adds 2^23 to a positive offset */
    if ((low & 0x400000u) != 0) {
        low |= 0xFF800000u;
    }
    return (int32_t)low;
}

int xxbyte_gamemaker_branch_is_drop(uint32_t mode, uint32_t word)
{
    return xxbyte_gamemaker_branch_offset(mode, word) == GM_DROP_OFFSET;
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static xxbyte_operand *add(xxbyte_instruction *insn, uint8_t type, uint8_t kind, uint16_t flags, uint32_t size, int64_t value, uint64_t extra)
{
    xxbyte_operand *op = &insn->operands[insn->operand_count++];
    op->type = type;
    op->kind = kind;
    op->flags = flags;
    op->size = size;
    op->value = value;
    op->extra = extra;
    return op;
}

/* The first type operand's extra holds the decode context (0 for none):
 * the formatter prints UTMT's text with it. */
static void add_type(xxbyte_instruction *insn, uint32_t type, const xxbyte_gamemaker_context *context)
{
    add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, XXBYTE_OPERAND_FLAG_IMPLICIT | XXBYTE_GAMEMAKER_OPERAND_FLAG_TYPE, 0, (int64_t)type,
        insn->operand_count == 0 ? (uint64_t)(uintptr_t)context : 0u);
}

static const xxbyte_gamemaker_ref *find_ref(const xxbyte_gamemaker_context *context, uint64_t address)
{
    uint32_t lo = 0, hi;

    if (context == NULL || context->refs == NULL) {
        return NULL;
    }
    hi = context->ref_count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (context->refs[mid].address < address) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo < context->ref_count && context->refs[lo].address == address ? &context->refs[lo] : NULL;
}

/* A variable or function reference operand (raw: the reference word). */
static void add_ref(xxbyte_instruction *insn, const xxbyte_gamemaker_context *context, uint32_t kind, uint32_t raw)
{
    const xxbyte_gamemaker_ref *ref = find_ref(context, insn->address);
    uint8_t index_kind = kind == XXBYTE_GAMEMAKER_REF_VARIABLE ? XXBYTE_INDEX_VARIABLE : XXBYTE_INDEX_FUNCTION;
    if (ref != NULL && ref->kind == kind &&
        ref->index < (kind == XXBYTE_GAMEMAKER_REF_VARIABLE ? context->variable_count : context->function_count)) {
        add(insn, XXBYTE_OPERAND_INDEX, index_kind, XXBYTE_GAMEMAKER_OPERAND_FLAG_RESOLVED, 4, (int64_t)ref->index, raw);
    } else {
        add(insn, XXBYTE_OPERAND_INDEX, index_kind, 0, 4, (int64_t)(raw & 0x07FFFFFFu), raw);
    }
}

xxbyte_status xxbyte_gamemaker_decode_insn(uint32_t mode, const xxbyte_gamemaker_context *context, const uint8_t *code, size_t size, uint64_t address,
                                           xxbyte_instruction *insn)
{
    uint32_t word, op, t1, t2, v16, shape, comparison, id, length = 4;

    if (size == 0) {
        return XXBYTE_STATUS_END_OF_INPUT;
    }
    if (size < 4) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    word = le32(code);
    op = word >> 24;
    t1 = (word >> 16) & 0xFu;
    t2 = (word >> 20) & 0xFu;
    v16 = word & 0xFFFFu;
    id = xxbyte_gamemaker_lookup(mode, op, &shape, &comparison);
    if (id == 0) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    insn->address = address;
    switch (shape) {
        case GM_SHAPE_BINARY:
            add_type(insn, t1, context);
            add_type(insn, t2, context);
            break;
        case GM_SHAPE_UNARY: add_type(insn, t1, context); break;
        case GM_SHAPE_CMP:
            add_type(insn, t1, context);
            add_type(insn, t2, context);
            if (comparison == 0) {
                add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, XXBYTE_GAMEMAKER_OPERAND_FLAG_COMPARISON, 1, (int64_t)(v16 >> 8), 0);
            } else {
                add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, XXBYTE_GAMEMAKER_OPERAND_FLAG_COMPARISON | XXBYTE_OPERAND_FLAG_IMPLICIT, 0, (int64_t)comparison, 0);
            }
            break;
        case GM_SHAPE_POP:
            add_type(insn, t1, context);
            add_type(insn, t2, context);
            if (t1 == T_INT16) {
                add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, XXBYTE_GAMEMAKER_OPERAND_FLAG_SWAP, 2, (int64_t)v16, 0);
            } else {
                length = 8;
                if (size < length) {
                    return XXBYTE_STATUS_TRUNCATED;
                }
                add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, XXBYTE_OPERAND_FLAG_SIGNED | XXBYTE_GAMEMAKER_OPERAND_FLAG_INSTANCE, 2, (int64_t)(int16_t)v16, 0);
                add_ref(insn, context, XXBYTE_GAMEMAKER_REF_VARIABLE, le32(code + 4));
            }
            break;
        case GM_SHAPE_PUSH:
            add_type(insn, t1, context);
            switch (t1) {
                case T_DOUBLE:
                case T_INT64: length = 12; break;
                case T_INT32:
                case T_VARIABLE:
                case T_STRING: length = 8; break;
                default: break;
            }
            if (size < length) {
                return XXBYTE_STATUS_TRUNCATED;
            }
            switch (t1) {
                case T_DOUBLE: {
                    uint64_t bits = (uint64_t)le32(code + 4) | ((uint64_t)le32(code + 8) << 32);
                    add(insn, XXBYTE_OPERAND_FLOAT, 0, 0, 8, (int64_t)bits, 0);
                    break;
                }
                case T_INT64: {
                    uint64_t bits = (uint64_t)le32(code + 4) | ((uint64_t)le32(code + 8) << 32);
                    add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, XXBYTE_OPERAND_FLAG_SIGNED, 8, (int64_t)bits, 0);
                    break;
                }
                case T_INT32: {
                    uint32_t raw = le32(code + 4);
                    const xxbyte_gamemaker_ref *ref = find_ref(context, address);
                    if (ref != NULL && ref->kind == XXBYTE_GAMEMAKER_REF_FUNCTION && ref->index < context->function_count) {
                        add(insn, XXBYTE_OPERAND_INDEX, XXBYTE_INDEX_FUNCTION, XXBYTE_GAMEMAKER_OPERAND_FLAG_RESOLVED, 4, (int64_t)ref->index, raw);
                    } else if (ref != NULL && ref->kind == XXBYTE_GAMEMAKER_REF_VARIABLE && ref->index < context->variable_count) {
                        add(insn, XXBYTE_OPERAND_INDEX, XXBYTE_INDEX_VARIABLE, XXBYTE_GAMEMAKER_OPERAND_FLAG_RESOLVED, 4, (int64_t)ref->index, raw);
                    } else {
                        add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, XXBYTE_OPERAND_FLAG_SIGNED, 4, (int64_t)(int32_t)raw, 0);
                    }
                    break;
                }
                case T_STRING: add(insn, XXBYTE_OPERAND_INDEX, XXBYTE_INDEX_STRING, 0, 4, (int64_t)le32(code + 4), 0); break;
                case T_VARIABLE:
                    add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, XXBYTE_OPERAND_FLAG_SIGNED | XXBYTE_GAMEMAKER_OPERAND_FLAG_INSTANCE, 2, (int64_t)(int16_t)v16, 0);
                    add_ref(insn, context, XXBYTE_GAMEMAKER_REF_VARIABLE, le32(code + 4));
                    break;
                case T_INT16: add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, XXBYTE_OPERAND_FLAG_SIGNED, 2, (int64_t)(int16_t)v16, 0); break;
                default: break;
            }
            break;
        case GM_SHAPE_DUP:
            add_type(insn, t1, context);
            add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, 0, 1, (int64_t)(v16 & 0xFFu), 0);
            if ((v16 >> 8) != 0) {
                add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, XXBYTE_GAMEMAKER_OPERAND_FLAG_EXTRA, 1, (int64_t)((v16 >> 8) & 0x7Fu), (uint64_t)(v16 >> 8));
            }
            break;
        case GM_SHAPE_CALLV:
            add_type(insn, t1, context);
            add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, XXBYTE_GAMEMAKER_OPERAND_FLAG_ARGC, 1, (int64_t)(v16 & 0xFFu), 0);
            break;
        case GM_SHAPE_CALL:
            length = 8;
            if (size < length) {
                return XXBYTE_STATUS_TRUNCATED;
            }
            add_type(insn, t1, context);
            add_ref(insn, context, XXBYTE_GAMEMAKER_REF_FUNCTION, le32(code + 4));
            add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, XXBYTE_GAMEMAKER_OPERAND_FLAG_ARGC, 2, (int64_t)v16, 0);
            break;
        case GM_SHAPE_BRANCH:
            if (xxbyte_gamemaker_branch_is_drop(mode, word)) {
                add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, XXBYTE_GAMEMAKER_OPERAND_FLAG_DROP, 3, (int64_t)GM_DROP, 0);
            } else {
                int32_t offset = xxbyte_gamemaker_branch_offset(mode, word);
                add(insn, XXBYTE_OPERAND_BRANCH, 0, XXBYTE_OPERAND_FLAG_SIGNED, 3, (int64_t)(address + (uint64_t)((int64_t)offset * 4)),
                    (uint64_t)(int64_t)offset);
            }
            break;
        case GM_SHAPE_BREAK: {
            int32_t ext = (int16_t)v16;
            if (ext <= -1 && ext >= -11) {
                id = (uint32_t)(XXBYTE_GAMEMAKER_ID_CHKINDEX - 1 - ext);
            }
            add_type(insn, t1, context);
            add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, XXBYTE_OPERAND_FLAG_SIGNED | XXBYTE_OPERAND_FLAG_IMPLICIT | XXBYTE_GAMEMAKER_OPERAND_FLAG_BREAK, 2,
                (int64_t)ext, 0);
            if (mode >= XXBYTE_GAMEMAKER_MODE_BC17 && t1 == T_INT32) {
                length = 8;
                if (size < length) {
                    return XXBYTE_STATUS_TRUNCATED;
                }
                add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, XXBYTE_OPERAND_FLAG_SIGNED, 4, (int64_t)(int32_t)le32(code + 4), 0);
            }
            break;
        }
        default: return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    insn->size = length;
    insn->opcode = word; /* the whole first word: types and field included */
    insn->id = id;
    insn->mnemonic = gm_names[id];
    switch (id) {
        case XXBYTE_GAMEMAKER_ID_B: insn->group = XXBYTE_GROUP_JUMP | XXBYTE_GROUP_STOP; break;
        case XXBYTE_GAMEMAKER_ID_BT:
        case XXBYTE_GAMEMAKER_ID_BF:
        case XXBYTE_GAMEMAKER_ID_PUSHENV:
        case XXBYTE_GAMEMAKER_ID_POPENV:
            insn->group = insn->operands[0].type == XXBYTE_OPERAND_BRANCH ? XXBYTE_GROUP_CONDITIONAL : XXBYTE_GROUP_NONE;
            break;
        case XXBYTE_GAMEMAKER_ID_RET:
        case XXBYTE_GAMEMAKER_ID_EXIT: insn->group = XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP; break;
        case XXBYTE_GAMEMAKER_ID_CALL:
        case XXBYTE_GAMEMAKER_ID_CALLV: insn->group = XXBYTE_GROUP_CALL; break;
        default: break;
    }
    return XXBYTE_STATUS_OK;
}

uint32_t xxbyte_gamemaker_canonical(const xxbyte_instruction *insn)
{
    uint32_t word = insn->opcode, op = word >> 24, t1 = (word >> 16) & 0xFu, v16 = word & 0xFFFFu;
    uint32_t mode = insn->mode, id = insn->id, shape = xxbyte_gamemaker_shape(id);
    uint32_t cop = op;

    if (mode <= XXBYTE_GAMEMAKER_MODE_BC14) {
        if (id == XXBYTE_GAMEMAKER_ID_CMP) {
            cop = op; /* an old cmp opcode is the comparison */
        } else if (gm_old_op[id] != 0) {
            cop = gm_old_op[id];
        }
    }
    cop <<= 24;
    switch (shape) {
        case GM_SHAPE_BINARY: return cop | (word & 0x00FF0000u);
        case GM_SHAPE_UNARY: return cop | (word & 0x000F0000u);
        case GM_SHAPE_CMP: return cop | (word & 0x00FF0000u) | (mode <= XXBYTE_GAMEMAKER_MODE_BC14 ? 0u : (v16 & 0xFF00u));
        case GM_SHAPE_POP: return cop | (word & 0x00FFFFFFu);
        case GM_SHAPE_PUSH: return cop | (word & 0x000F0000u) | ((t1 == T_INT16 || t1 == T_VARIABLE) ? v16 : 0u);
        case GM_SHAPE_DUP: {
            uint32_t high = v16 >> 8;
            if (high != 0 && (high & 0x7Fu) != 0) {
                high &= 0x7Fu;
            }
            return cop | (word & 0x000F0000u) | (high << 8) | (v16 & 0xFFu);
        }
        case GM_SHAPE_CALLV: return cop | (word & 0x000F0000u) | (v16 & 0xFFu);
        case GM_SHAPE_CALL: return cop | (word & 0x000F0000u) | v16;
        case GM_SHAPE_BRANCH: {
            uint32_t low = word & 0xFFFFFFu;
            if (xxbyte_gamemaker_branch_is_drop(mode, word)) {
                low = GM_DROP;
            } else if (mode >= XXBYTE_GAMEMAKER_MODE_BC15 && (low & 0x400000u) != 0) {
                low &= 0x7FFFFFu; /* bit 23 of a negative offset is not read */
            }
            return cop | low;
        }
        case GM_SHAPE_BREAK: return cop | (word & 0x000F0000u) | v16;
        default: return word;
    }
}

/* ---- text ---- */

int xxbyte_gamemaker_put_string(xx_buf_t *out, const char *data, size_t size)
{
    size_t i;
    if (!xx_buf_append_char(out, '"')) {
        return 0;
    }
    for (i = 0; i < size; ++i) {
        char c = data[i];
        switch (c) {
            case '"': xx_buf_append_str(out, "\\\""); break;
            case '\\': xx_buf_append_str(out, "\\\\"); break;
            case '\n': xx_buf_append_str(out, "\\n"); break;
            case '\r': xx_buf_append_str(out, "\\r"); break;
            default: xx_buf_append_char(out, c); break;
        }
    }
    return xx_buf_append_char(out, '"') ? 1 : 0;
}

int xxbyte_gamemaker_put_double(xx_buf_t *out, uint64_t bits, int lossless)
{
    xx_buf_t tmp;
    xxbyte_fmt f;
    double value;
    char digits[40];
    char text[400];
    const char *s;
    int count = 0, x = 0, n = 0, i, ok;
    int negative = (int)(bits >> 63);
    uint32_t biased = (uint32_t)((bits >> 52) & 0x7FFu);

    if (biased == 0x7FFu) {
        if ((bits & ((UINT64_C(1) << 52) - 1u)) != 0) {
            if (lossless && bits != UINT64_C(0xFFF8000000000000)) {
                return xx_buf_appendf(out, "#0x%016llX", (unsigned long long)bits) ? 1 : 0;
            }
            return xx_buf_append_str(out, "NaN") ? 1 : 0;
        }
        return xx_buf_append_str(out, negative ? "-Infinity" : "Infinity") ? 1 : 0;
    }
    if ((bits & ~(UINT64_C(1) << 63)) == 0) {
        return xx_buf_append_str(out, negative ? "-0" : "0") ? 1 : 0;
    }
    memcpy(&value, &bits, sizeof(value));
    if (negative) {
        value = -value;
    }
    xx_buf_init(&tmp);
    f.out = &tmp;
    f.flags = 0;
    f.resolver = NULL;
    f.context = NULL;
    ok = xxbyte_fmt_double(&f, value) && xx_buf_append_char(&tmp, '\0');
    if (!ok || tmp.data == NULL) {
        xx_buf_free(&tmp);
        return 0;
    }
    /* Python-repr text: "d.ddde+XX", "ddd.ddd" or "0.000ddd" */
    s = tmp.data;
    if (strchr(s, 'e') != NULL) {
        const char *e = strchr(s, 'e');
        int sign = 1, exp = 0;
        for (; s < e; ++s) {
            if (*s >= '0' && *s <= '9' && count < (int)sizeof(digits)) {
                digits[count++] = *s;
            }
        }
        ++s;
        if (*s == '-') {
            sign = -1;
            ++s;
        } else if (*s == '+') {
            ++s;
        }
        for (; *s >= '0' && *s <= '9'; ++s) {
            exp = exp * 10 + (*s - '0');
        }
        x = sign * exp;
    } else {
        const char *dot = strchr(s, '.');
        int int_len = dot != NULL ? (int)(dot - s) : (int)strlen(s);
        if (!(int_len == 1 && s[0] == '0')) {
            x = int_len - 1;
            for (; *s; ++s) {
                if (*s >= '0' && *s <= '9' && count < (int)sizeof(digits)) {
                    digits[count++] = *s;
                }
            }
        } else {
            int zeros = 0;
            s = dot + 1;
            while (*s == '0') {
                ++zeros;
                ++s;
            }
            x = -(zeros + 1);
            for (; *s; ++s) {
                if (*s >= '0' && *s <= '9' && count < (int)sizeof(digits)) {
                    digits[count++] = *s;
                }
            }
        }
    }
    xx_buf_free(&tmp);
    while (count > 1 && digits[count - 1] == '0') {
        --count;
    }
    if (count == 0) {
        digits[count++] = '0';
    }
    if (negative) {
        text[n++] = '-';
    }
    if (x > -5 && x < 17) {
        if (x < 0) {
            text[n++] = '0';
            text[n++] = '.';
            for (i = 0; i < -x - 1; ++i) {
                text[n++] = '0';
            }
            for (i = 0; i < count; ++i) {
                text[n++] = digits[i];
            }
        } else {
            for (i = 0; i <= x; ++i) {
                text[n++] = i < count ? digits[i] : '0';
            }
            if (count > x + 1) {
                text[n++] = '.';
                for (i = x + 1; i < count; ++i) {
                    text[n++] = digits[i];
                }
            }
        }
    } else {
        int magnitude = x < 0 ? -x : x;
        text[n++] = digits[0];
        if (count > 1) {
            text[n++] = '.';
            for (i = 1; i < count; ++i) {
                text[n++] = digits[i];
            }
        }
        text[n++] = 'E';
        text[n++] = x < 0 ? '-' : '+';
        if (magnitude >= 100) {
            text[n++] = (char)('0' + magnitude / 100);
        }
        text[n++] = (char)('0' + magnitude / 10 % 10);
        text[n++] = (char)('0' + magnitude % 10);
    }
    text[n] = '\0';
    return xx_buf_append_str(out, text) ? 1 : 0;
}

static const char *instance_first(int32_t instance)
{
    return instance == 0 ? "" : xxbyte_gamemaker_instance_name(instance);
}

static int put_instance(xx_buf_t *out, int32_t instance, int zero_is_undefined)
{
    const char *name = zero_is_undefined && instance == 0 ? "undefined" : instance_first(instance);
    if (name != NULL) {
        if (*name == '\0') {
            return 1;
        }
        return xx_buf_append_str(out, name) && xx_buf_append_char(out, '.');
    }
    return xx_buf_appendf(out, "%d.", (int)instance) ? 1 : 0;
}

/* A variable reference; instance NULL when not printed. */
static int put_variable(xx_buf_t *out, const xxbyte_instruction *insn, const xxbyte_operand *instance, const xxbyte_operand *ref, int utmt,
                        const xxbyte_gamemaker_context *context)
{
    uint32_t raw = (uint32_t)ref->extra;
    uint32_t vartype = (raw >> 24) & 0xF8u;
    int resolved = (ref->flags & XXBYTE_GAMEMAKER_OPERAND_FLAG_RESOLVED) != 0 && context != NULL && (uint64_t)ref->value < context->variable_count;
    if (utmt && instance != NULL && insn->id == XXBYTE_GAMEMAKER_ID_POP && vartype == 0xE0u) {
        /* UTMT prints the instance of pop [instance] as a number */
        if (instance->value != 0 && !xx_buf_appendf(out, "%d.", (int)instance->value)) {
            return 0;
        }
    } else if (instance != NULL && !put_instance(out, (int32_t)instance->value, 0)) {
        return 0;
    }
    if (vartype != 0xA0u) {
        const char *name = xxbyte_gamemaker_vartype_name(vartype);
        if (name != NULL) {
            xx_buf_appendf(out, "[%s]", name);
        } else {
            xx_buf_appendf(out, "[%u]", (unsigned)vartype);
        }
        if (utmt && resolved && !put_instance(out, context->variables[ref->value].instance_type, 1)) {
            return 0;
        }
    }
    if (utmt && resolved) {
        const xxbyte_gamemaker_string *s = &context->variables[ref->value].name;
        return xx_buf_append(out, s->data, s->size) ? 1 : 0;
    }
    return xx_buf_appendf(out, "#%u", (unsigned)(raw & 0x07FFFFFFu)) ? 1 : 0;
}

int xxbyte_gamemaker_format_body(const xxbyte_instruction *insn, xxbyte_fmt *fmt, xxbyte_gamemaker_label_fn label, void *self)
{
    xx_buf_t *out = fmt->out;
    uint32_t shape = xxbyte_gamemaker_shape(insn->id);
    const xxbyte_operand *ops = insn->operands;
    const xxbyte_gamemaker_context *context =
        (shape != GM_SHAPE_BRANCH && insn->operand_count != 0) ? (const xxbyte_gamemaker_context *)(uintptr_t)ops[0].extra : NULL;
    int utmt = context != NULL || label != NULL;
    switch (shape) {
        case GM_SHAPE_BINARY:
        case GM_SHAPE_CMP:
        case GM_SHAPE_POP:
            xx_buf_appendf(out, ".%s.%s", gm_types[ops[0].value & 15], gm_types[ops[1].value & 15]);
            break;
        case GM_SHAPE_BRANCH: break;
        default: xx_buf_appendf(out, ".%s", gm_types[ops[0].value & 15]); break;
    }
    switch (shape) {
        case GM_SHAPE_CMP: {
            uint32_t kind = (uint32_t)ops[2].value;
            if (kind >= 1 && kind <= 6) {
                xx_buf_appendf(out, " %s", gm_comparisons[kind]);
            } else {
                xx_buf_appendf(out, " %u", (unsigned)kind);
            }
            break;
        }
        case GM_SHAPE_POP:
            if (insn->operand_count == 3) { /* pop.e.T: a swap */
                xx_buf_appendf(out, " %u", (unsigned)ops[2].value);
            } else {
                xx_buf_append_char(out, ' ');
                if (!put_variable(out, insn, (utmt && ops[0].value != T_VARIABLE) ? NULL : &ops[2], &ops[3], utmt, context)) {
                    return 0;
                }
            }
            break;
        case GM_SHAPE_PUSH:
            if (insn->operand_count < 2) {
                if (utmt) {
                    xx_buf_append_char(out, ' ');
                }
                break;
            }
            xx_buf_append_char(out, ' ');
            switch (ops[0].value) {
                case T_DOUBLE:
                    if (!xxbyte_gamemaker_put_double(out, (uint64_t)ops[1].value, !utmt)) {
                        return 0;
                    }
                    break;
                case T_INT64: xx_buf_appendf(out, "%lld", (long long)ops[1].value); break;
                case T_INT16: xx_buf_appendf(out, "%d", (int)ops[1].value); break;
                case T_INT32:
                    if (ops[1].type == XXBYTE_OPERAND_INDEX && context != NULL) {
                        const xxbyte_gamemaker_string *s = ops[1].kind == XXBYTE_INDEX_FUNCTION ? &context->functions[ops[1].value]
                                                                                                 : &context->variables[ops[1].value].name;
                        xx_buf_append_str(out, ops[1].kind == XXBYTE_INDEX_FUNCTION ? "[function]" : "[variable]");
                        xx_buf_append(out, s->data, s->size);
                    } else if (ops[1].type == XXBYTE_OPERAND_INDEX) {
                        xx_buf_appendf(out, "%d", (int)(int32_t)(uint32_t)ops[1].extra);
                    } else {
                        xx_buf_appendf(out, "%d", (int)ops[1].value);
                    }
                    break;
                case T_STRING:
                    if (utmt && context != NULL && (uint64_t)ops[1].value < context->string_count) {
                        const xxbyte_gamemaker_string *s = &context->strings[ops[1].value];
                        if (!xxbyte_gamemaker_put_string(out, s->data, s->size)) {
                            return 0;
                        }
                    }
                    xx_buf_appendf(out, "@%u", (unsigned)(uint32_t)ops[1].value);
                    break;
                case T_VARIABLE:
                    if (!put_variable(out, insn, &ops[1], &ops[2], utmt, context)) {
                        return 0;
                    }
                    break;
                default: break;
            }
            break;
        case GM_SHAPE_DUP:
            xx_buf_appendf(out, " %u", (unsigned)ops[1].value);
            if (insn->operand_count > 2) {
                xx_buf_appendf(out, " %u", (unsigned)ops[2].value);
            }
            break;
        case GM_SHAPE_CALLV: xx_buf_appendf(out, " %u", (unsigned)ops[1].value); break;
        case GM_SHAPE_CALL:
            xx_buf_append_char(out, ' ');
            if (utmt && context != NULL && (ops[1].flags & XXBYTE_GAMEMAKER_OPERAND_FLAG_RESOLVED) != 0 && (uint64_t)ops[1].value < context->function_count) {
                xx_buf_append(out, context->functions[ops[1].value].data, context->functions[ops[1].value].size);
            } else {
                /* lossless: the whole reference word */
                xx_buf_appendf(out, "#%u", (unsigned)((uint32_t)ops[1].extra & (utmt ? 0x07FFFFFFu : 0xFFFFFFFFu)));
            }
            xx_buf_appendf(out, "(argc=%u)", (unsigned)ops[2].value);
            break;
        case GM_SHAPE_BRANCH:
            if (ops[0].type != XXBYTE_OPERAND_BRANCH) {
                xx_buf_append_str(out, " <drop>");
            } else if (label != NULL) {
                xx_buf_append_char(out, ' ');
                if (!label(self, insn, out)) {
                    return 0;
                }
            } else {
                int64_t offset = (int64_t)ops[0].extra;
                xx_buf_appendf(out, offset >= 0 ? " +%lld" : " %lld", (long long)offset);
            }
            break;
        case GM_SHAPE_BREAK:
            if (insn->id == XXBYTE_GAMEMAKER_ID_BREAK) {
                xx_buf_appendf(out, " %d", (int)ops[1].value);
            }
            if (insn->operand_count > 2) {
                xx_buf_appendf(out, " %d", (int)ops[2].value);
            }
            break;
        default: break;
    }
    if (!utmt && xxbyte_gamemaker_canonical(insn) != insn->opcode) {
        xx_buf_appendf(out, " {0x%08X}", (unsigned)insn->opcode);
    }
    return xx_buf_ok(out) ? 1 : 0;
}

static xxbyte_status gm_check_mode(uint32_t mode)
{
    return xxbyte_gamemaker_mode_ok(mode) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static xxbyte_status gm_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    return xxbyte_gamemaker_decode_insn(mode, (const xxbyte_gamemaker_context *)context, code, code_size, address, insn);
}

static int gm_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    return xxbyte_gamemaker_format_body(insn, fmt, NULL, NULL);
}

static size_t gm_unit_size(uint32_t mode)
{
    (void)mode;
    return 4;
}

const xxbyte_family_ops xxbyte_gamemaker_ops = {
    XXBYTE_FAMILY_GAMEMAKER, XXBYTE_GAMEMAKER_MODE_DEFAULT, gm_check_mode, gm_decode, NULL, gm_format_operands, gm_unit_size, xxbyte_gamemaker_list_file,
};

const char *xxbyte_gamemaker_id_name(uint32_t id)
{
    return id != 0 && id < XXBYTE_GAMEMAKER_ID_COUNT ? gm_names[id] : NULL;
}

int32_t xxbyte_gamemaker_opcode(uint32_t mode, uint32_t id)
{
    if (!xxbyte_gamemaker_mode_ok(mode) || id == 0 || id >= XXBYTE_GAMEMAKER_ID_COUNT) {
        return -1;
    }
    if (mode <= XXBYTE_GAMEMAKER_MODE_BC14) {
        uint32_t k;
        if (gm_old_op[id] != 0) {
            return gm_old_op[id];
        }
        /* an alias: the newer opcode, if it collides with no old one */
        for (k = 1; k < XXBYTE_GAMEMAKER_ID_COUNT; ++k) {
            if (gm_old_op[k] == gm_new_op[id] || (gm_new_op[id] >= 0x11 && gm_new_op[id] <= 0x16)) {
                return -1;
            }
        }
    }
    return gm_new_op[id];
}

int32_t xxbyte_gamemaker_break_code(uint32_t id)
{
    if (id >= XXBYTE_GAMEMAKER_ID_CHKINDEX && id <= XXBYTE_GAMEMAKER_ID_PUSHREF) {
        return -(int32_t)(id - XXBYTE_GAMEMAKER_ID_CHKINDEX + 1);
    }
    return 0;
}

const char *xxbyte_gamemaker_type_name(uint32_t type)
{
    return type < 16 ? gm_types[type] : NULL;
}

const char *xxbyte_gamemaker_comparison_name(uint32_t kind)
{
    return kind >= 1 && kind <= 6 ? gm_comparisons[kind] : NULL;
}

const char *xxbyte_gamemaker_instance_name(int32_t instance)
{
    switch (instance) {
        case -1: return "self";
        case -2: return "other";
        case -3: return "all";
        case -4: return "noone";
        case -5: return "global";
        case -6: return "builtin";
        case -7: return "local";
        case -9: return "stacktop";
        case -15: return "arg";
        case -16: return "static";
        default: return NULL;
    }
}

const char *xxbyte_gamemaker_vartype_name(uint32_t vartype)
{
    switch (vartype) {
        case 0x00: return "array";
        case 0x10: return "arraypushaf";
        case 0x80: return "stacktop";
        case 0x90: return "arraypopaf";
        case 0xE0: return "instance";
        default: return NULL;
    }
}

#else
typedef int xxbyte_gamemaker_disabled;
#endif
