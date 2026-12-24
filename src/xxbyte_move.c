/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Move bytecode instructions (binary format versions 1..5). The opcode
 * numbers, operand encodings and Debug text follow the Diem/Move
 * move-binary-format crate (mv-binary-format 0.3.2, Apache-2.0), read for
 * facts only; tools/move/move_diff.py checks the text against the crate.
 */

#include "xxbyte_move_internal.h"

#if XXBYTE_USE_MOVE

enum { W_NONE = 0, W_FIELD, W_FIELD_INST, W_SDEF, W_SDEF_INST };

typedef struct mv_op {
    const char *name;
    uint8_t shape;
    uint8_t kind;    /* index kind */
    uint8_t wrapper; /* W_* */
    uint8_t version; /* first version */
    uint16_t group;
} mv_op;

#define K_CODE XXBYTE_MOVE_INDEX_CODE_OFFSET
#define K_FH XXBYTE_MOVE_INDEX_FIELD_HANDLE
#define K_FI XXBYTE_MOVE_INDEX_FIELD_INST
#define K_FNH XXBYTE_MOVE_INDEX_FUNCTION_HANDLE
#define K_FNI XXBYTE_MOVE_INDEX_FUNCTION_INST
#define K_SD XXBYTE_MOVE_INDEX_STRUCT_DEF
#define K_SDI XXBYTE_MOVE_INDEX_STRUCT_DEF_INST
#define K_SIG XXBYTE_MOVE_INDEX_SIGNATURE
#define K_CONST XXBYTE_INDEX_CONSTANT
#define K_LOC XXBYTE_INDEX_LOCAL

#define S_N XXBYTE_MOVE_SHAPE_NONE
#define S_U8 XXBYTE_MOVE_SHAPE_U8
#define S_U64 XXBYTE_MOVE_SHAPE_U64
#define S_U128 XXBYTE_MOVE_SHAPE_U128
#define S_I XXBYTE_MOVE_SHAPE_INDEX
#define S_L XXBYTE_MOVE_SHAPE_LOCAL
#define S_SC XXBYTE_MOVE_SHAPE_SIG_COUNT

#define G_STOP_JUMP (XXBYTE_GROUP_JUMP | XXBYTE_GROUP_STOP)
#define G_COND XXBYTE_GROUP_CONDITIONAL
#define G_RET (XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP)
#define G_THROW (XXBYTE_GROUP_THROW | XXBYTE_GROUP_STOP)
#define G_CALL XXBYTE_GROUP_CALL

/* Indexed by opcode - 1. */
static const mv_op mv_ops[XXBYTE_MOVE_OPCODE_COUNT] = {
    {"Pop", S_N, 0, W_NONE, 1, 0},
    {"Ret", S_N, 0, W_NONE, 1, G_RET},
    {"BrTrue", S_I, K_CODE, W_NONE, 1, G_COND},
    {"BrFalse", S_I, K_CODE, W_NONE, 1, G_COND},
    {"Branch", S_I, K_CODE, W_NONE, 1, G_STOP_JUMP},
    {"LdU64", S_U64, 0, W_NONE, 1, 0},
    {"LdConst", S_I, K_CONST, W_NONE, 1, 0},
    {"LdTrue", S_N, 0, W_NONE, 1, 0},
    {"LdFalse", S_N, 0, W_NONE, 1, 0},
    {"CopyLoc", S_L, K_LOC, W_NONE, 1, 0},
    {"MoveLoc", S_L, K_LOC, W_NONE, 1, 0},
    {"StLoc", S_L, K_LOC, W_NONE, 1, 0},
    {"MutBorrowLoc", S_L, K_LOC, W_NONE, 1, 0},
    {"ImmBorrowLoc", S_L, K_LOC, W_NONE, 1, 0},
    {"MutBorrowField", S_I, K_FH, W_FIELD, 1, 0},
    {"ImmBorrowField", S_I, K_FH, W_FIELD, 1, 0},
    {"Call", S_I, K_FNH, W_NONE, 1, G_CALL},
    {"Pack", S_I, K_SD, W_NONE, 1, 0},
    {"Unpack", S_I, K_SD, W_NONE, 1, 0},
    {"ReadRef", S_N, 0, W_NONE, 1, 0},
    {"WriteRef", S_N, 0, W_NONE, 1, 0},
    {"Add", S_N, 0, W_NONE, 1, 0},
    {"Sub", S_N, 0, W_NONE, 1, 0},
    {"Mul", S_N, 0, W_NONE, 1, 0},
    {"Mod", S_N, 0, W_NONE, 1, 0},
    {"Div", S_N, 0, W_NONE, 1, 0},
    {"BitOr", S_N, 0, W_NONE, 1, 0},
    {"BitAnd", S_N, 0, W_NONE, 1, 0},
    {"Xor", S_N, 0, W_NONE, 1, 0},
    {"Or", S_N, 0, W_NONE, 1, 0},
    {"And", S_N, 0, W_NONE, 1, 0},
    {"Not", S_N, 0, W_NONE, 1, 0},
    {"Eq", S_N, 0, W_NONE, 1, 0},
    {"Neq", S_N, 0, W_NONE, 1, 0},
    {"Lt", S_N, 0, W_NONE, 1, 0},
    {"Gt", S_N, 0, W_NONE, 1, 0},
    {"Le", S_N, 0, W_NONE, 1, 0},
    {"Ge", S_N, 0, W_NONE, 1, 0},
    {"Abort", S_N, 0, W_NONE, 1, G_THROW},
    {"Nop", S_N, 0, W_NONE, 1, 0},
    {"Exists", S_I, K_SD, W_SDEF, 1, 0},
    {"MutBorrowGlobal", S_I, K_SD, W_SDEF, 1, 0},
    {"ImmBorrowGlobal", S_I, K_SD, W_SDEF, 1, 0},
    {"MoveFrom", S_I, K_SD, W_SDEF, 1, 0},
    {"MoveTo", S_I, K_SD, W_SDEF, 1, 0},
    {"FreezeRef", S_N, 0, W_NONE, 1, 0},
    {"Shl", S_N, 0, W_NONE, 1, 0},
    {"Shr", S_N, 0, W_NONE, 1, 0},
    {"LdU8", S_U8, 0, W_NONE, 1, 0},
    {"LdU128", S_U128, 0, W_NONE, 1, 0},
    {"CastU8", S_N, 0, W_NONE, 1, 0},
    {"CastU64", S_N, 0, W_NONE, 1, 0},
    {"CastU128", S_N, 0, W_NONE, 1, 0},
    {"MutBorrowFieldGeneric", S_I, K_FI, W_FIELD_INST, 1, 0},
    {"ImmBorrowFieldGeneric", S_I, K_FI, W_FIELD_INST, 1, 0},
    {"CallGeneric", S_I, K_FNI, W_NONE, 1, G_CALL},
    {"PackGeneric", S_I, K_SDI, W_NONE, 1, 0},
    {"UnpackGeneric", S_I, K_SDI, W_NONE, 1, 0},
    {"ExistsGeneric", S_I, K_SDI, W_SDEF_INST, 1, 0},
    {"MutBorrowGlobalGeneric", S_I, K_SDI, W_SDEF_INST, 1, 0},
    {"ImmBorrowGlobalGeneric", S_I, K_SDI, W_SDEF_INST, 1, 0},
    {"MoveFromGeneric", S_I, K_SDI, W_SDEF_INST, 1, 0},
    {"MoveToGeneric", S_I, K_SDI, W_SDEF_INST, 1, 0},
    {"VecPack", S_SC, K_SIG, W_NONE, 4, 0},
    {"VecLen", S_I, K_SIG, W_NONE, 4, 0},
    {"VecImmBorrow", S_I, K_SIG, W_NONE, 4, 0},
    {"VecMutBorrow", S_I, K_SIG, W_NONE, 4, 0},
    {"VecPushBack", S_I, K_SIG, W_NONE, 4, 0},
    {"VecPopBack", S_I, K_SIG, W_NONE, 4, 0},
    {"VecUnpack", S_SC, K_SIG, W_NONE, 4, 0},
    {"VecSwap", S_I, K_SIG, W_NONE, 4, 0},
};

static const char *const mv_wrappers[] = {NULL, "FieldHandleIndex", "FieldInstantiationIndex", "StructDefinitionIndex", "StructDefInstantiationIndex"};

const char *const xxbyte_move_status_names[MV_STATUS_COUNT] = {
    "OK",
    "MALFORMED",
    "BAD_MAGIC",
    "UNKNOWN_VERSION",
    "BAD_HEADER_TABLE",
    "DUPLICATE_TABLE",
    "UNKNOWN_TABLE_TYPE",
    "UNKNOWN_SERIALIZED_TYPE",
    "UNKNOWN_ABILITY",
    "UNKNOWN_NATIVE_STRUCT_FLAG",
    "UNKNOWN_OPCODE",
    "BAD_U64",
    "BAD_U128",
    "INVALID_FLAG_BITS",
    "UNKNOWN_INVARIANT_VIOLATION_ERROR",
    "INDEX_OUT_OF_BOUNDS",
    "NO_MODULE_HANDLES",
    "TOO_MANY_LOCALS",
    "NUMBER_OF_TYPE_ARGUMENTS_MISMATCH",
    "OUT_OF_MEMORY",
};

static const mv_op *mv_find(uint32_t opcode)
{
    if (opcode < XXBYTE_MOVE_OPCODE_FIRST || opcode > XXBYTE_MOVE_OPCODE_LAST) {
        return NULL;
    }
    return &mv_ops[opcode - 1u];
}

const char *xxbyte_move_opcode_name(uint32_t opcode)
{
    const mv_op *op = mv_find(opcode);
    return op != NULL ? op->name : NULL;
}

uint32_t xxbyte_move_opcode_shape(uint32_t opcode)
{
    const mv_op *op = mv_find(opcode);
    return op != NULL ? op->shape : 0u;
}

const char *xxbyte_move_opcode_wrapper(uint32_t opcode)
{
    const mv_op *op = mv_find(opcode);
    return op != NULL ? mv_wrappers[op->wrapper] : NULL;
}

uint32_t xxbyte_move_opcode_version(uint32_t opcode)
{
    const mv_op *op = mv_find(opcode);
    return op != NULL ? op->version : 0u;
}

/* read_uleb128_as_u64 followed by the "greater than max" check. */
static mv_status mv_uleb(const uint8_t *p, size_t size, size_t *pos, uint64_t max, uint64_t *value, int *eof)
{
    uint64_t v = 0;
    unsigned shift = 0;

    while (*pos < size) {
        uint8_t byte = p[(*pos)++];
        uint64_t cur = byte & 0x7Fu;
        if (((cur << shift) >> shift) != cur) {
            return MV_MALFORMED;
        }
        v |= cur << shift;
        if ((byte & 0x80u) == 0) {
            if (shift > 0 && cur == 0) {
                return MV_MALFORMED;
            }
            if (v > max) {
                return MV_MALFORMED;
            }
            *value = v;
            return MV_OK;
        }
        shift += 7;
        if (shift > 64) {
            return MV_MALFORMED;
        }
    }
    *eof = 1;
    return MV_MALFORMED;
}

mv_status xxbyte_move_read_bytecode(uint32_t version, const uint8_t *p, size_t size, size_t *used, mv_bytecode *out, int *eof)
{
    const mv_op *op;
    size_t pos = 0;
    mv_status st = MV_OK;
    uint64_t v = 0;

    *eof = 0;
    out->op = 0;
    out->a = 0;
    out->b = 0;
    if (size == 0) {
        *eof = 1;
        return MV_MALFORMED;
    }
    op = mv_find(p[0]);
    if (op == NULL) {
        return MV_UNKNOWN_OPCODE;
    }
    pos = 1;
    if (version < op->version) {
        return MV_MALFORMED;
    }
    out->op = p[0];
    switch (op->shape) {
        case S_U8:
            if (pos >= size) {
                *eof = 1;
                return MV_MALFORMED;
            }
            out->a = p[pos++];
            break;
        case S_U64:
            if (size - pos < 8u) {
                *eof = 1;
                return MV_BAD_U64;
            }
            out->a = xxbyte_u64le(p + pos);
            pos += 8;
            break;
        case S_U128:
            if (size - pos < 16u) {
                *eof = 1;
                return MV_BAD_U128;
            }
            out->a = xxbyte_u64le(p + pos);
            out->b = xxbyte_u64le(p + pos + 8);
            pos += 16;
            break;
        case S_I:
            st = mv_uleb(p, size, &pos, 65535u, &v, eof);
            out->a = v;
            break;
        case S_L:
            st = mv_uleb(p, size, &pos, 255u, &v, eof);
            out->a = v;
            break;
        case S_SC:
            st = mv_uleb(p, size, &pos, 65535u, &v, eof);
            out->a = v;
            if (st == MV_OK) {
                if (size - pos < 8u) {
                    *eof = 1;
                    return MV_BAD_U64;
                }
                out->b = xxbyte_u64le(p + pos);
                pos += 8;
            }
            break;
        default:
            break;
    }
    if (st != MV_OK) {
        return st;
    }
    *used = pos;
    return MV_OK;
}

int xxbyte_move_append_u128(xx_buf_t *out, uint64_t lo, uint64_t hi)
{
    char digits[48];
    size_t n = 0;
    uint32_t limb[4];

    limb[0] = (uint32_t)(hi >> 32);
    limb[1] = (uint32_t)hi;
    limb[2] = (uint32_t)(lo >> 32);
    limb[3] = (uint32_t)lo;
    do {
        uint64_t rem = 0;
        int i;
        for (i = 0; i < 4; ++i) {
            uint64_t cur = (rem << 32) | limb[i];
            limb[i] = (uint32_t)(cur / 10u);
            rem = cur % 10u;
        }
        digits[n++] = (char)('0' + (int)rem);
    } while ((limb[0] | limb[1] | limb[2] | limb[3]) != 0 && n < sizeof(digits));
    while (n > 0) {
        if (!xx_buf_append_char(out, digits[--n])) {
            return 0;
        }
    }
    return 1;
}

/* "(" operand ")" after the mnemonic; resolved names replace the index text
 * when a resolver is given. */
static int mv_operand_text(xx_buf_t *out, const mv_op *op, const mv_bytecode *bc)
{
    switch (op->shape) {
        case S_N:
            return 1;
        case S_U8:
        case S_U64:
            return xx_buf_appendf(out, "(%llu)", (unsigned long long)bc->a) ? 1 : 0;
        case S_U128:
            return xx_buf_append_char(out, '(') && xxbyte_move_append_u128(out, bc->a, bc->b) && xx_buf_append_char(out, ')');
        case S_SC:
            return xx_buf_appendf(out, "(%llu, %llu)", (unsigned long long)bc->a, (unsigned long long)bc->b) ? 1 : 0;
        default:
            if (op->wrapper != W_NONE) {
                return xx_buf_appendf(out, "(%s(%llu))", mv_wrappers[op->wrapper], (unsigned long long)bc->a) ? 1 : 0;
            }
            return xx_buf_appendf(out, "(%llu)", (unsigned long long)bc->a) ? 1 : 0;
    }
}

int xxbyte_move_format_bytecode(xx_buf_t *out, const mv_bytecode *bc)
{
    const mv_op *op = mv_find(bc->op);

    if (op == NULL) {
        return 0;
    }
    return xx_buf_append_str(out, op->name) && mv_operand_text(out, op, bc);
}

static xxbyte_status mv_check_mode(uint32_t mode)
{
    uint32_t v = mode & XXBYTE_MOVE_MODE_VERSION_MASK;

    if ((mode & ~0xFFu) != 0 || v < 1u || v > XXBYTE_MOVE_VERSION_MAX || (mode & XXBYTE_MOVE_MODE_ADDR_MASK) == XXBYTE_MOVE_MODE_ADDR_MASK ||
        (mode & XXBYTE_MOVE_MODE_KIND_MASK) == XXBYTE_MOVE_MODE_KIND_MASK) {
        return XXBYTE_STATUS_UNSUPPORTED_MODE;
    }
    return XXBYTE_STATUS_OK;
}

static xxbyte_status mv_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    mv_bytecode bc;
    size_t used = 0;
    int eof = 0;
    mv_status st;
    const mv_op *op;
    xxbyte_operand *o;

    (void)context;
    (void)address;
    st = xxbyte_move_read_bytecode(mode & XXBYTE_MOVE_MODE_VERSION_MASK, code, code_size, &used, &bc, &eof);
    if (st != MV_OK) {
        return eof ? XXBYTE_STATUS_TRUNCATED : XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    op = mv_find(bc.op);
    insn->size = (uint32_t)used;
    insn->opcode = bc.op;
    insn->id = bc.op;
    insn->mnemonic = op->name;
    insn->group = op->group;
    switch (op->shape) {
        case S_U8:
            (void)xxbyte_add_operand(insn, XXBYTE_OPERAND_IMMEDIATE, 1, (int64_t)bc.a);
            break;
        case S_U64:
            (void)xxbyte_add_operand(insn, XXBYTE_OPERAND_IMMEDIATE, 8, (int64_t)bc.a);
            break;
        case S_U128:
            o = xxbyte_add_operand(insn, XXBYTE_OPERAND_IMMEDIATE, 16, (int64_t)bc.a);
            if (o != NULL) {
                o->extra = bc.b;
            }
            break;
        case S_I:
        case S_L:
            (void)xxbyte_add_index(insn, (xxbyte_index_kind)op->kind, (uint32_t)(used - 1u), (int64_t)bc.a);
            break;
        case S_SC:
            (void)xxbyte_add_index(insn, (xxbyte_index_kind)op->kind, (uint32_t)(used - 9u), (int64_t)bc.a);
            (void)xxbyte_add_operand(insn, XXBYTE_OPERAND_IMMEDIATE, 8, (int64_t)bc.b);
            break;
        default:
            break;
    }
    return XXBYTE_STATUS_OK;
}

static int mv_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    const mv_op *op = mv_find(insn->opcode);
    mv_bytecode bc;

    if (op == NULL) {
        return 0;
    }
    bc.op = (uint8_t)insn->opcode;
    bc.a = insn->operand_count > 0 ? (uint64_t)insn->operands[0].value : 0u;
    bc.b = 0;
    if (op->shape == S_U128 && insn->operand_count > 0) {
        bc.b = insn->operands[0].extra;
    } else if (op->shape == S_SC && insn->operand_count > 1) {
        bc.b = (uint64_t)insn->operands[1].value;
    }
    if ((op->shape == S_I || op->shape == S_L || op->shape == S_SC) && fmt->resolver != NULL) {
        int r;
        if (!xxbyte_fmt_char(fmt, '(')) {
            return 0;
        }
        r = xxbyte_fmt_resolve(fmt, insn, 0);
        if (r < 0) {
            return 0;
        }
        if (r > 0) {
            if (op->shape == S_SC) {
                return xxbyte_fmt_printf(fmt, ", %llu)", (unsigned long long)bc.b);
            }
            return xxbyte_fmt_char(fmt, ')');
        }
        xxbyte_fmt_rewind(fmt, xxbyte_fmt_mark(fmt) - 1u);
    }
    return mv_operand_text(fmt->out, op, &bc);
}

static const struct {
    const char *name;
    uint32_t mode;
} mv_aliases[] = {
    {"move", XXBYTE_MOVE_MODE_DEFAULT},
    {"aptos", XXBYTE_MOVE_MODE_V5},
    {"sui", XXBYTE_MOVE_MODE_V5},
    {"diem", XXBYTE_MOVE_MODE_V5 | XXBYTE_MOVE_MODE_ADDR16},
};

static int mv_lower(int c)
{
    return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c;
}

/* Case-insensitive prefix match of word at *p; advances on success. */
static int mv_take(const char **p, const char *word)
{
    size_t i;

    for (i = 0; word[i] != '\0'; ++i) {
        if (mv_lower((unsigned char)(*p)[i]) != word[i]) {
            return 0;
        }
    }
    *p += i;
    return 1;
}

xxbyte_status xxbyte_move_mode_from_name(const char *name, uint32_t *mode)
{
    const char *p = name;
    uint32_t m = 0;
    size_t i;

    if (name == NULL || mode == NULL) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    for (i = 0; i < sizeof(mv_aliases) / sizeof(mv_aliases[0]); ++i) {
        const char *q = p;
        if (mv_take(&q, mv_aliases[i].name) && (*q == '\0' || *q == '-')) {
            m = mv_aliases[i].mode;
            p = q;
            break;
        }
    }
    if (m == 0) {
        if (mv_lower((unsigned char)p[0]) != 'v' || p[1] < '1' || p[1] > '5') {
            return XXBYTE_STATUS_UNSUPPORTED_MODE;
        }
        m = (uint32_t)(p[1] - '0');
        p += 2;
    }
    while (*p == '-') {
        ++p;
        if (mv_take(&p, "addr16")) {
            m = (m & ~XXBYTE_MOVE_MODE_ADDR_MASK) | XXBYTE_MOVE_MODE_ADDR16;
        } else if (mv_take(&p, "addr20")) {
            m = (m & ~XXBYTE_MOVE_MODE_ADDR_MASK) | XXBYTE_MOVE_MODE_ADDR20;
        } else if (mv_take(&p, "addr32")) {
            m &= ~XXBYTE_MOVE_MODE_ADDR_MASK;
        } else if (mv_take(&p, "module")) {
            m = (m & ~XXBYTE_MOVE_MODE_KIND_MASK) | XXBYTE_MOVE_MODE_MODULE;
        } else if (mv_take(&p, "script")) {
            m = (m & ~XXBYTE_MOVE_MODE_KIND_MASK) | XXBYTE_MOVE_MODE_SCRIPT;
        } else {
            return XXBYTE_STATUS_UNSUPPORTED_MODE;
        }
        if (*p != '\0' && *p != '-') {
            return XXBYTE_STATUS_UNSUPPORTED_MODE;
        }
    }
    if (*p != '\0') {
        return XXBYTE_STATUS_UNSUPPORTED_MODE;
    }
    *mode = m;
    return XXBYTE_STATUS_OK;
}

const char *xxbyte_move_mode_name(uint32_t mode, char *buffer, size_t buffer_size)
{
    xx_buf_t b;
    const char *addr = "";
    const char *kind = "";
    const char *result = NULL;

    if (buffer == NULL || buffer_size == 0 || mv_check_mode(mode) != XXBYTE_STATUS_OK) {
        return NULL;
    }
    if ((mode & XXBYTE_MOVE_MODE_ADDR_MASK) == XXBYTE_MOVE_MODE_ADDR16) {
        addr = "-addr16";
    } else if ((mode & XXBYTE_MOVE_MODE_ADDR_MASK) == XXBYTE_MOVE_MODE_ADDR20) {
        addr = "-addr20";
    }
    if ((mode & XXBYTE_MOVE_MODE_KIND_MASK) == XXBYTE_MOVE_MODE_MODULE) {
        kind = "-module";
    } else if ((mode & XXBYTE_MOVE_MODE_KIND_MASK) == XXBYTE_MOVE_MODE_SCRIPT) {
        kind = "-script";
    }
    xx_buf_init(&b);
    if (xx_buf_appendf(&b, "v%u%s%s", (unsigned)(mode & XXBYTE_MOVE_MODE_VERSION_MASK), addr, kind) && b.size < buffer_size) {
        memcpy(buffer, b.data, b.size + 1u);
        result = buffer;
    }
    xx_buf_free(&b);
    return result;
}

const xxbyte_family_ops xxbyte_move_ops = {
    XXBYTE_FAMILY_MOVE, XXBYTE_MOVE_MODE_DEFAULT, mv_check_mode, mv_decode, NULL, mv_format_operands, NULL, xxbyte_move_list_file,
};

#endif
