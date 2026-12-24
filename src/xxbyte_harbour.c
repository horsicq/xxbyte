/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Harbour p-code decoder and formatter (see xxbyte_harbour.h). The opcode
 * numbers and operand layouts below were observed in what the Harbour 3.2
 * compiler writes (tools/harbour/README.md); no Harbour source is used.
 */

#include "xxbyte_harbour_internal.h"

#if XXBYTE_USE_HARBOUR

#include <xxfclib/memory/xx_memory.h>

typedef enum hb_layout {
    HL_NONE,
    HL_U8,        /* unsigned byte */
    HL_U16,       /* unsigned 16-bit */
    HL_CALL8,     /* argument count, 8-bit */
    HL_CALL16,    /* argument count, 16-bit */
    HL_FRAME,     /* locals 8, params 8 */
    HL_LFRAME,    /* locals 16, params 8 */
    HL_TSTAMP,    /* day 32, ms 32 */
    HL_DATE,      /* day 32 */
    HL_J8,        /* relative jumps */
    HL_J16,
    HL_J24,
    HL_LOCALNAME, /* local 16, name */
    HL_MODULENAME,
    HL_STATICNAME, /* scope 8, static 16, name */
    HL_SYM8,
    HL_SYM16,
    HL_PARAMETER, /* symbol 16, number 8 */
    HL_LOCAL8,
    HL_LOCAL16,
    HL_STATIC16,
    HL_BLOCK8,
    HL_BLOCK16,
    HL_BLOCK24,
    HL_S8,
    HL_S16,
    HL_S32,
    HL_S64,
    HL_DOUBLE,
    HL_STR8,
    HL_STR16,
    HL_STR24,
    HL_STRHIDDEN,
    HL_STATICS,       /* symbol 16, count 16 */
    HL_THREADSTATICS, /* count 16, statics 16 each */
    HL_LNADDINT,      /* local 8, addend 16 */
    HL_LADDINT,       /* local 16, addend 16 */
    HL_ENUMSTART,     /* count 8, direction 8 */
    HL_SWITCH,        /* count 16 [cases] */
    HL_WITHMSG        /* symbol 16 */
} hb_layout;

typedef struct hb_op {
    const char *name;
    uint8_t layout;
} hb_op;

static const hb_op hb_ops[XXBYTE_HARBOUR_OPCODE_MAX + 1] = {
    /*   0 */ {"and", HL_NONE},
    /*   1 */ {"arraypush", HL_NONE},
    /*   2 */ {"arraypop", HL_NONE},
    /*   3 */ {"arraydim", HL_U16},
    /*   4 */ {"arraygen", HL_U16},
    /*   5 */ {"equal", HL_NONE},
    /*   6 */ {"endblock", HL_NONE},
    /*   7 */ {"endproc", HL_NONE},
    /*   8 */ {"exactlyequal", HL_NONE},
    /*   9 */ {"false", HL_NONE},
    /*  10 */ {"fortest", HL_NONE},
    /*  11 */ {"function", HL_CALL16},
    /*  12 */ {"functionshort", HL_CALL8},
    /*  13 */ {"frame", HL_FRAME},
    /*  14 */ {NULL, HL_NONE},
    /*  15 */ {"greater", HL_NONE},
    /*  16 */ {"greaterequal", HL_NONE},
    /*  17 */ {"dec", HL_NONE},
    /*  18 */ {"divide", HL_NONE},
    /*  19 */ {"do", HL_CALL16},
    /*  20 */ {"doshort", HL_CALL8},
    /*  21 */ {"duplicate", HL_NONE},
    /*  22 */ {"pushtimestamp", HL_TSTAMP},
    /*  23 */ {"inc", HL_NONE},
    /*  24 */ {"instring", HL_NONE},
    /*  25 */ {"jumpnear", HL_J8},
    /*  26 */ {"jump", HL_J16},
    /*  27 */ {"jumpfar", HL_J24},
    /*  28 */ {"jumpfalsenear", HL_J8},
    /*  29 */ {"jumpfalse", HL_J16},
    /*  30 */ {"jumpfalsefar", HL_J24},
    /*  31 */ {"jumptruenear", HL_J8},
    /*  32 */ {"jumptrue", HL_J16},
    /*  33 */ {"jumptruefar", HL_J24},
    /*  34 */ {"lessequal", HL_NONE},
    /*  35 */ {"less", HL_NONE},
    /*  36 */ {"line", HL_U16},
    /*  37 */ {"localname", HL_LOCALNAME},
    /*  38 */ {"macropop", HL_U8},
    /*  39 */ {"macropopaliased", HL_U8},
    /*  40 */ {"macropush", HL_U8},
    /*  41 */ {"macroarraygen", HL_U16},
    /*  42 */ {"macropushlist", HL_U8},
    /*  43 */ {"macropushindex", HL_NONE},
    /*  44 */ {"macropushpare", HL_U8},
    /*  45 */ {"macropushaliased", HL_U8},
    /*  46 */ {"macrosymbol", HL_NONE},
    /*  47 */ {"macrotext", HL_NONE},
    /*  48 */ {"message", HL_SYM16},
    /*  49 */ {"minus", HL_NONE},
    /*  50 */ {"modulus", HL_NONE},
    /*  51 */ {"modulename", HL_MODULENAME},
    /*  52 */ {NULL, HL_NONE},
    /*  53 */ {NULL, HL_NONE},
    /*  54 */ {NULL, HL_NONE},
    /*  55 */ {NULL, HL_NONE},
    /*  56 */ {NULL, HL_NONE},
    /*  57 */ {NULL, HL_NONE},
    /*  58 */ {NULL, HL_NONE},
    /*  59 */ {NULL, HL_NONE},
    /*  60 */ {NULL, HL_NONE},
    /*  61 */ {NULL, HL_NONE},
    /*  62 */ {NULL, HL_NONE},
    /*  63 */ {NULL, HL_NONE},
    /*  64 */ {NULL, HL_NONE},
    /*  65 */ {"mult", HL_NONE},
    /*  66 */ {"negate", HL_NONE},
    /*  67 */ {NULL, HL_NONE},
    /*  68 */ {"not", HL_NONE},
    /*  69 */ {"notequal", HL_NONE},
    /*  70 */ {"or", HL_NONE},
    /*  71 */ {"parameter", HL_PARAMETER},
    /*  72 */ {"plus", HL_NONE},
    /*  73 */ {"pop", HL_NONE},
    /*  74 */ {"popalias", HL_NONE},
    /*  75 */ {"popaliasedfield", HL_SYM16},
    /*  76 */ {"popaliasedfieldnear", HL_SYM8},
    /*  77 */ {"popaliasedvar", HL_SYM16},
    /*  78 */ {"popfield", HL_SYM16},
    /*  79 */ {"poplocal", HL_LOCAL16},
    /*  80 */ {"poplocalnear", HL_LOCAL8},
    /*  81 */ {"popmemvar", HL_SYM16},
    /*  82 */ {"popstatic", HL_STATIC16},
    /*  83 */ {"popvariable", HL_SYM16},
    /*  84 */ {"power", HL_NONE},
    /*  85 */ {"pushalias", HL_NONE},
    /*  86 */ {"pushaliasedfield", HL_SYM16},
    /*  87 */ {"pushaliasedfieldnear", HL_SYM8},
    /*  88 */ {"pushaliasedvar", HL_SYM16},
    /*  89 */ {"pushblock", HL_BLOCK16},
    /*  90 */ {"pushblockshort", HL_BLOCK8},
    /*  91 */ {"pushfield", HL_SYM16},
    /*  92 */ {"pushbyte", HL_S8},
    /*  93 */ {"pushint", HL_S16},
    /*  94 */ {"pushlocal", HL_LOCAL16},
    /*  95 */ {"pushlocalnear", HL_LOCAL8},
    /*  96 */ {"pushlocalref", HL_LOCAL16},
    /*  97 */ {"pushlong", HL_S32},
    /*  98 */ {"pushmemvar", HL_SYM16},
    /*  99 */ {"pushmemvarref", HL_SYM16},
    /* 100 */ {"pushnil", HL_NONE},
    /* 101 */ {"pushdouble", HL_DOUBLE},
    /* 102 */ {"pushself", HL_NONE},
    /* 103 */ {"pushstatic", HL_STATIC16},
    /* 104 */ {"pushstaticref", HL_STATIC16},
    /* 105 */ {"pushstr", HL_STR16},
    /* 106 */ {"pushstrshort", HL_STR8},
    /* 107 */ {"pushsym", HL_SYM16},
    /* 108 */ {"pushsymnear", HL_SYM8},
    /* 109 */ {"pushvariable", HL_SYM16},
    /* 110 */ {"retvalue", HL_NONE},
    /* 111 */ {"send", HL_CALL16},
    /* 112 */ {"sendshort", HL_CALL8},
    /* 113 */ {"seqbegin", HL_J24},
    /* 114 */ {"seqend", HL_J24},
    /* 115 */ {"seqrecover", HL_NONE},
    /* 116 */ {"sframe", HL_SYM16},
    /* 117 */ {"statics", HL_STATICS},
    /* 118 */ {"staticname", HL_STATICNAME},
    /* 119 */ {"swapalias", HL_NONE},
    /* 120 */ {"true", HL_NONE},
    /* 121 */ {"zero", HL_NONE},
    /* 122 */ {"one", HL_NONE},
    /* 123 */ {"macrofunc", HL_U16},
    /* 124 */ {"macrodo", HL_U16},
    /* 125 */ {NULL, HL_NONE},
    /* 126 */ {"localnearaddint", HL_LNADDINT},
    /* 127 */ {"macropushref", HL_NONE},
    /* 128 */ {"pushlonglong", HL_S64},
    /* 129 */ {"enumstart", HL_ENUMSTART},
    /* 130 */ {"enumnext", HL_NONE},
    /* 131 */ {"enumprev", HL_NONE},
    /* 132 */ {"enumend", HL_NONE},
    /* 133 */ {"switch", HL_SWITCH},
    /* 134 */ {"pushdate", HL_DATE},
    /* 135 */ {"pluseqpop", HL_NONE},
    /* 136 */ {"minuseqpop", HL_NONE},
    /* 137 */ {"multeqpop", HL_NONE},
    /* 138 */ {"diveqpop", HL_NONE},
    /* 139 */ {"pluseq", HL_NONE},
    /* 140 */ {"minuseq", HL_NONE},
    /* 141 */ {"multeq", HL_NONE},
    /* 142 */ {"diveq", HL_NONE},
    /* 143 */ {"withobjectstart", HL_NONE},
    /* 144 */ {"withobjectmessage", HL_WITHMSG},
    /* 145 */ {"withobjectend", HL_NONE},
    /* 146 */ {"macrosend", HL_U16},
    /* 147 */ {"pushovarref", HL_NONE},
    /* 148 */ {"arraypushref", HL_NONE},
    /* 149 */ {"vframe", HL_FRAME},
    /* 150 */ {"largeframe", HL_LFRAME},
    /* 151 */ {"largevframe", HL_LFRAME},
    /* 152 */ {"pushstrhidden", HL_STRHIDDEN},
    /* 153 */ {"localaddint", HL_LADDINT},
    /* 154 */ {"modeqpop", HL_NONE},
    /* 155 */ {"expeqpop", HL_NONE},
    /* 156 */ {"modeq", HL_NONE},
    /* 157 */ {"expeq", HL_NONE},
    /* 158 */ {"duplunref", HL_NONE},
    /* 159 */ {NULL, HL_NONE},
    /* 160 */ {NULL, HL_NONE},
    /* 161 */ {"pushblocklarge", HL_BLOCK24},
    /* 162 */ {"pushstrlarge", HL_STR24},
    /* 163 */ {"swap", HL_U8},
    /* 164 */ {"pushvparams", HL_NONE},
    /* 165 */ {"pushunref", HL_NONE},
    /* 166 */ {"seqalways", HL_J24},
    /* 167 */ {"alwaysbegin", HL_J24},
    /* 168 */ {"alwaysend", HL_NONE},
    /* 169 */ {"deceqpop", HL_NONE},
    /* 170 */ {"inceqpop", HL_NONE},
    /* 171 */ {"deceq", HL_NONE},
    /* 172 */ {"inceq", HL_NONE},
    /* 173 */ {"localdec", HL_LOCAL16},
    /* 174 */ {"localinc", HL_LOCAL16},
    /* 175 */ {"localincpush", HL_LOCAL16},
    /* 176 */ {"pushfuncsym", HL_SYM16},
    /* 177 */ {"hashgen", HL_U16},
    /* 178 */ {"seqblock", HL_NONE},
    /* 179 */ {"threadstatics", HL_THREADSTATICS},
    /* 180 */ {"pushaparams", HL_NONE},
};

/* Opcodes with a fixed group. */
enum {
    OP_JUMPNEAR = 25,
    OP_JUMP = 26,
    OP_JUMPFAR = 27,
    OP_JUMPFALSENEAR = 28,
    OP_JUMPTRUEFAR = 33,
    OP_MACROFUNC = 123,
    OP_MACRODO = 124,
    OP_MACROSEND = 146,
    OP_PUSHLONG = 97,
    OP_PUSHNIL = 100,
    OP_PUSHSTR = 105,
    OP_PUSHSTRSHORT = 106,
    OP_PUSHLONGLONG = 128,
    OP_PUSHSTRHIDDEN = 152,
    OP_PUSHSTRLARGE = 162,
    OP_SEQBEGIN = 113,
    OP_SEQEND = 114,
    OP_SEQALWAYS = 166,
    OP_ALWAYSBEGIN = 167
};

static uint32_t rd24(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
}

static xxbyte_operand *add(xxbyte_instruction *insn, xxbyte_operand_type type, uint32_t size, int64_t value)
{
    return xxbyte_add_operand(insn, type, size, value);
}

static void add_index(xxbyte_instruction *insn, uint8_t kind, uint32_t size, int64_t value, uint16_t flags)
{
    xxbyte_operand *op = add(insn, XXBYTE_OPERAND_INDEX, size, value);
    if (op) {
        op->kind = kind;
        op->flags = flags;
    }
}

static void add_imm(xxbyte_instruction *insn, uint32_t size, int64_t value, int is_signed)
{
    xxbyte_operand *op = add(insn, XXBYTE_OPERAND_IMMEDIATE, size, value);
    if (op && is_signed) op->flags = XXBYTE_OPERAND_FLAG_SIGNED;
}

/* NUL-terminated name at code[at]: BYTES operand with the NUL. */
static xxbyte_status add_cstr(xxbyte_instruction *insn, const uint8_t *code, size_t size, size_t at, size_t *end)
{
    const uint8_t *z;
    if (at >= size) return XXBYTE_STATUS_TRUNCATED;
    z = (const uint8_t *)memchr(code + at, 0, size - at);
    if (!z) return XXBYTE_STATUS_TRUNCATED;
    *end = (size_t)(z - code) + 1u;
    add(insn, XXBYTE_OPERAND_BYTES, (uint32_t)(*end - at), (int64_t)at);
    return XXBYTE_STATUS_OK;
}

static uint32_t group_of(uint32_t opcode, uint32_t layout)
{
    if (layout == HL_CALL8 || layout == HL_CALL16 || opcode == OP_MACROFUNC || opcode == OP_MACRODO || opcode == OP_MACROSEND) return XXBYTE_GROUP_CALL;
    if (opcode == HB_OP_ENDPROC || opcode == HB_OP_ENDBLOCK) return XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP;
    if (opcode == OP_JUMPNEAR || opcode == OP_JUMP || opcode == OP_JUMPFAR || opcode == OP_SEQEND) return XXBYTE_GROUP_JUMP | XXBYTE_GROUP_STOP;
    if ((opcode >= OP_JUMPFALSENEAR && opcode <= OP_JUMPTRUEFAR) || opcode == OP_SEQBEGIN || opcode == OP_SEQALWAYS) return XXBYTE_GROUP_CONDITIONAL;
    return XXBYTE_GROUP_NONE;
}

static xxbyte_status need(size_t size, size_t n)
{
    return size < n ? XXBYTE_STATUS_TRUNCATED : XXBYTE_STATUS_OK;
}

/* A switch case at code[0]: a constant push then a jump. Returns its size, 0 if it is not one. */
static size_t switch_case(const uint8_t *code, size_t size, uint64_t address, xxbyte_instruction *push, xxbyte_instruction *jump)
{
    uint8_t op;
    memset(push, 0, sizeof(*push));
    if (size == 0) return 0; /* the switch ends the buffer: no case follows */
    push->code = code;
    if (xxbyte_harbour_decode_one(code, size, address, push) != XXBYTE_STATUS_OK) return 0;
    op = code[0];
    if (op != OP_PUSHLONG && op != OP_PUSHLONGLONG && op != OP_PUSHSTRSHORT && op != OP_PUSHSTR && op != OP_PUSHSTRLARGE && op != OP_PUSHNIL) return 0;
    if (push->size >= size) return 0;
    memset(jump, 0, sizeof(*jump));
    jump->code = code + push->size;
    if (xxbyte_harbour_decode_one(code + push->size, size - push->size, address + push->size, jump) != XXBYTE_STATUS_OK) return 0;
    op = code[push->size];
    if (op != OP_JUMPNEAR && op != OP_JUMP && op != OP_JUMPFAR) return 0;
    return (size_t)push->size + jump->size;
}

xxbyte_status xxbyte_harbour_decode_one(const uint8_t *code, size_t size, uint64_t address, xxbyte_instruction *insn)
{
    uint32_t opcode = code[0], n, i;
    const hb_op *op;
    size_t len = 1, end;
    xxbyte_status st;

    if (opcode > XXBYTE_HARBOUR_OPCODE_MAX || !hb_ops[opcode].name) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    op = &hb_ops[opcode];
    switch (op->layout) {
        case HL_NONE: break;
        case HL_U8:
        case HL_CALL8:
            if ((st = need(size, 2)) != XXBYTE_STATUS_OK) return st;
            add_imm(insn, 1, code[1], 0);
            len = 2;
            break;
        case HL_U16:
        case HL_CALL16:
            if ((st = need(size, 3)) != XXBYTE_STATUS_OK) return st;
            add_imm(insn, 2, xxbyte_u16le(code + 1), 0);
            len = 3;
            break;
        case HL_FRAME:
        case HL_ENUMSTART:
            if ((st = need(size, 3)) != XXBYTE_STATUS_OK) return st;
            add_imm(insn, 1, code[1], 0);
            add_imm(insn, 1, code[2], 0);
            len = 3;
            break;
        case HL_LFRAME:
            if ((st = need(size, 4)) != XXBYTE_STATUS_OK) return st;
            add_imm(insn, 2, xxbyte_u16le(code + 1), 0);
            add_imm(insn, 1, code[3], 0);
            len = 4;
            break;
        case HL_DATE:
            if ((st = need(size, 5)) != XXBYTE_STATUS_OK) return st;
            add_imm(insn, 4, xxbyte_u32le(code + 1), 0);
            len = 5;
            break;
        case HL_TSTAMP:
            if ((st = need(size, 9)) != XXBYTE_STATUS_OK) return st;
            add_imm(insn, 4, xxbyte_u32le(code + 1), 0);
            add_imm(insn, 4, xxbyte_u32le(code + 5), 0);
            len = 9;
            break;
        case HL_J8:
            if ((st = need(size, 2)) != XXBYTE_STATUS_OK) return st;
            add(insn, XXBYTE_OPERAND_BRANCH, 1, (int64_t)(address + (uint64_t)xxbyte_sext(code[1], 8)));
            len = 2;
            break;
        case HL_J16:
            if ((st = need(size, 3)) != XXBYTE_STATUS_OK) return st;
            add(insn, XXBYTE_OPERAND_BRANCH, 2, (int64_t)(address + (uint64_t)xxbyte_sext(xxbyte_u16le(code + 1), 16)));
            len = 3;
            break;
        case HL_J24:
            if ((st = need(size, 4)) != XXBYTE_STATUS_OK) return st;
            add(insn, XXBYTE_OPERAND_BRANCH, 3, (int64_t)(address + (uint64_t)xxbyte_sext(rd24(code + 1), 24)));
            len = 4;
            break;
        case HL_LOCALNAME:
            if ((st = need(size, 3)) != XXBYTE_STATUS_OK) return st;
            add_imm(insn, 2, xxbyte_u16le(code + 1), 0);
            if ((st = add_cstr(insn, code, size, 3, &end)) != XXBYTE_STATUS_OK) return st;
            len = end;
            break;
        case HL_MODULENAME:
            if ((st = add_cstr(insn, code, size, 1, &end)) != XXBYTE_STATUS_OK) return st;
            len = end;
            break;
        case HL_STATICNAME:
            if ((st = need(size, 4)) != XXBYTE_STATUS_OK) return st;
            add_imm(insn, 1, code[1], 0);
            add_index(insn, XXBYTE_HARBOUR_INDEX_STATIC, 2, xxbyte_u16le(code + 2), 0);
            if ((st = add_cstr(insn, code, size, 4, &end)) != XXBYTE_STATUS_OK) return st;
            len = end;
            break;
        case HL_SYM8:
            if ((st = need(size, 2)) != XXBYTE_STATUS_OK) return st;
            add_index(insn, XXBYTE_HARBOUR_INDEX_SYMBOL, 1, code[1], 0);
            len = 2;
            break;
        case HL_SYM16:
        case HL_WITHMSG:
            if ((st = need(size, 3)) != XXBYTE_STATUS_OK) return st;
            add_index(insn, XXBYTE_HARBOUR_INDEX_SYMBOL, 2, xxbyte_u16le(code + 1), 0);
            len = 3;
            break;
        case HL_PARAMETER:
            if ((st = need(size, 4)) != XXBYTE_STATUS_OK) return st;
            add_index(insn, XXBYTE_HARBOUR_INDEX_SYMBOL, 2, xxbyte_u16le(code + 1), 0);
            add_imm(insn, 1, code[3], 0);
            len = 4;
            break;
        case HL_LOCAL8:
            if ((st = need(size, 2)) != XXBYTE_STATUS_OK) return st;
            add_index(insn, XXBYTE_INDEX_LOCAL, 1, xxbyte_sext(code[1], 8), XXBYTE_OPERAND_FLAG_SIGNED);
            len = 2;
            break;
        case HL_LOCAL16:
            if ((st = need(size, 3)) != XXBYTE_STATUS_OK) return st;
            add_index(insn, XXBYTE_INDEX_LOCAL, 2, xxbyte_sext(xxbyte_u16le(code + 1), 16), XXBYTE_OPERAND_FLAG_SIGNED);
            len = 3;
            break;
        case HL_STATIC16:
            if ((st = need(size, 3)) != XXBYTE_STATUS_OK) return st;
            add_index(insn, XXBYTE_HARBOUR_INDEX_STATIC, 2, xxbyte_u16le(code + 1), 0);
            len = 3;
            break;
        case HL_LNADDINT:
            if ((st = need(size, 4)) != XXBYTE_STATUS_OK) return st;
            add_index(insn, XXBYTE_INDEX_LOCAL, 1, xxbyte_sext(code[1], 8), XXBYTE_OPERAND_FLAG_SIGNED);
            add_imm(insn, 2, xxbyte_sext(xxbyte_u16le(code + 2), 16), 1);
            len = 4;
            break;
        case HL_LADDINT:
            if ((st = need(size, 5)) != XXBYTE_STATUS_OK) return st;
            add_index(insn, XXBYTE_INDEX_LOCAL, 2, xxbyte_sext(xxbyte_u16le(code + 1), 16), XXBYTE_OPERAND_FLAG_SIGNED);
            add_imm(insn, 2, xxbyte_sext(xxbyte_u16le(code + 3), 16), 1);
            len = 5;
            break;
        case HL_BLOCK8:
            if ((st = need(size, 2)) != XXBYTE_STATUS_OK) return st;
            if (code[1] < 3) return XXBYTE_STATUS_INVALID_INSTRUCTION;
            add(insn, XXBYTE_OPERAND_BRANCH, 1, (int64_t)(address + code[1]));
            len = 2;
            break;
        case HL_BLOCK16:
        case HL_BLOCK24: {
            uint32_t w = op->layout == HL_BLOCK16 ? 2u : 3u, total;
            if ((st = need(size, 1u + w + 4u)) != XXBYTE_STATUS_OK) return st;
            total = w == 2 ? xxbyte_u16le(code + 1) : rd24(code + 1);
            n = xxbyte_u16le(code + 1 + w + 2);
            len = 1u + w + 4u + 2u * (size_t)n;
            if ((st = need(size, len)) != XXBYTE_STATUS_OK) return st;
            if (total < len + 1u) return XXBYTE_STATUS_INVALID_INSTRUCTION;
            add(insn, XXBYTE_OPERAND_BRANCH, w, (int64_t)(address + total));
            add_imm(insn, 2, xxbyte_u16le(code + 1 + w), 0);
            add_imm(insn, 2, n, 0);
            insn->table_count = n;
            insn->table_offset = 1u + w + 4u;
            break;
        }
        case HL_S8:
            if ((st = need(size, 2)) != XXBYTE_STATUS_OK) return st;
            add_imm(insn, 1, xxbyte_sext(code[1], 8), 1);
            len = 2;
            break;
        case HL_S16:
            if ((st = need(size, 3)) != XXBYTE_STATUS_OK) return st;
            add_imm(insn, 2, xxbyte_sext(xxbyte_u16le(code + 1), 16), 1);
            len = 3;
            break;
        case HL_S32:
            if ((st = need(size, 5)) != XXBYTE_STATUS_OK) return st;
            add_imm(insn, 4, xxbyte_sext(xxbyte_u32le(code + 1), 32), 1);
            len = 5;
            break;
        case HL_S64:
            if ((st = need(size, 9)) != XXBYTE_STATUS_OK) return st;
            add_imm(insn, 8, (int64_t)xxbyte_u64le(code + 1), 1);
            len = 9;
            break;
        case HL_DOUBLE:
            if ((st = need(size, 11)) != XXBYTE_STATUS_OK) return st;
            add(insn, XXBYTE_OPERAND_FLOAT, 8, (int64_t)xxbyte_u64le(code + 1));
            add_imm(insn, 1, code[9], 0);
            add_imm(insn, 1, code[10], 0);
            len = 11;
            break;
        case HL_STR8:
        case HL_STR16:
        case HL_STR24: {
            uint32_t w = op->layout == HL_STR8 ? 1u : op->layout == HL_STR16 ? 2u : 3u;
            if ((st = need(size, 1u + w)) != XXBYTE_STATUS_OK) return st;
            n = w == 1 ? code[1] : w == 2 ? xxbyte_u16le(code + 1) : rd24(code + 1);
            if (n == 0) return XXBYTE_STATUS_INVALID_INSTRUCTION;
            len = 1u + w + (size_t)n;
            if ((st = need(size, len)) != XXBYTE_STATUS_OK) return st;
            add(insn, XXBYTE_OPERAND_BYTES, n, 1 + (int64_t)w);
            break;
        }
        case HL_STRHIDDEN:
            if ((st = need(size, 4)) != XXBYTE_STATUS_OK) return st;
            n = xxbyte_u16le(code + 2);
            len = 4u + (size_t)n;
            if ((st = need(size, len)) != XXBYTE_STATUS_OK) return st;
            add_imm(insn, 1, code[1], 0);
            add(insn, XXBYTE_OPERAND_BYTES, n, 4);
            break;
        case HL_STATICS:
            if ((st = need(size, 5)) != XXBYTE_STATUS_OK) return st;
            add_index(insn, XXBYTE_HARBOUR_INDEX_SYMBOL, 2, xxbyte_u16le(code + 1), 0);
            add_imm(insn, 2, xxbyte_u16le(code + 3), 0);
            len = 5;
            break;
        case HL_THREADSTATICS:
            if ((st = need(size, 3)) != XXBYTE_STATUS_OK) return st;
            n = xxbyte_u16le(code + 1);
            len = 3u + 2u * (size_t)n;
            if ((st = need(size, len)) != XXBYTE_STATUS_OK) return st;
            add_imm(insn, 2, n, 0);
            insn->table_count = n;
            insn->table_offset = 3;
            break;
        case HL_SWITCH: {
            size_t at;
            if ((st = need(size, 3)) != XXBYTE_STATUS_OK) return st;
            n = xxbyte_u16le(code + 1);
            add_imm(insn, 2, n, 0);
            len = 3;
            /* the cases, when they all follow */
            for (i = 0, at = 3; i < n; ++i) {
                xxbyte_instruction push, jump;
                size_t c = switch_case(code + at, size - at, address + at, &push, &jump);
                if (!c) break;
                at += c;
            }
            if (n && i == n) {
                len = at;
                insn->table_count = n;
                insn->table_offset = 3;
                insn->group = XXBYTE_GROUP_SWITCH;
            }
            break;
        }
        default: return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    if (len > UINT32_MAX) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    insn->size = (uint32_t)len;
    insn->opcode = opcode;
    insn->id = opcode + 1u;
    insn->mnemonic = op->name;
    if (op->layout != HL_SWITCH) insn->group = group_of(opcode, op->layout);
    return XXBYTE_STATUS_OK;
}

/* ---- text ---- */

void xxbyte_harbour_put_string(xx_buf_t *out, const uint8_t *text, size_t length)
{
    size_t i;
    xx_buf_append_char(out, '"');
    for (i = 0; i < length; ++i) {
        uint8_t c = text[i];
        if (c == '"' || c == '\\') {
            xx_buf_append_char(out, '\\');
            xx_buf_append_char(out, (char)c);
        } else if (c >= 0x20 && c < 0x7F) xx_buf_append_char(out, (char)c);
        else xx_buf_appendf(out, "\\x%02X", (unsigned)c);
    }
    xx_buf_append_char(out, '"');
}

/* Gregorian date of a Julian day number; 0 when outside years 1..9999. */
static int civil_from_jdn(uint32_t jdn, uint32_t *y, uint32_t *m, uint32_t *d)
{
    int64_t a, b, c, dd, e, mm, year;
    if (jdn < 1721426u || jdn > 5373484u) return 0; /* 0001-01-01 .. 9999-12-31 */
    a = (int64_t)jdn + 32044;
    b = (4 * a + 3) / 146097;
    c = a - 146097 * b / 4;
    dd = (4 * c + 3) / 1461;
    e = c - 1461 * dd / 4;
    mm = (5 * e + 2) / 153;
    *d = (uint32_t)(e - (153 * mm + 2) / 5 + 1);
    *m = (uint32_t)(mm + 3 - 12 * (mm / 10));
    year = 100 * b + dd - 4800 + mm / 10;
    *y = (uint32_t)year;
    return 1;
}

static void put_date(xx_buf_t *out, uint32_t jdn)
{
    uint32_t y, m, d;
    if (civil_from_jdn(jdn, &y, &m, &d)) xx_buf_appendf(out, "0d%04u%02u%02u", y, m, d);
    else xx_buf_appendf(out, "%u", jdn);
}

static void put_timestamp(xx_buf_t *out, uint32_t jdn, uint32_t ms)
{
    uint32_t y, m, d;
    if (ms < 86400000u && civil_from_jdn(jdn, &y, &m, &d))
        xx_buf_appendf(out, "t\"%04u-%02u-%02u %02u:%02u:%02u.%03u\"", y, m, d, ms / 3600000u, ms / 60000u % 60u, ms / 1000u % 60u, ms % 1000u);
    else xx_buf_appendf(out, "%u, %u", jdn, ms);
}

static int fmt_branch(xxbyte_fmt *fmt, const xxbyte_operand *op)
{
    return xxbyte_fmt_printf(fmt, "0x%04llX", (unsigned long long)(uint64_t)op->value);
}

/* Resolver names of the INDEX operands as a " ; a, b" comment. */
static int fmt_comment(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    uint32_t i;
    int named = 0;
    if (!fmt->resolver) return 1;
    for (i = 0; i < insn->operand_count; ++i) {
        size_t mark;
        int r;
        if (insn->operands[i].type != XXBYTE_OPERAND_INDEX) continue;
        mark = xxbyte_fmt_mark(fmt);
        if (!xxbyte_fmt_str(fmt, named ? ", " : " ; ")) return 0;
        r = xxbyte_fmt_resolve(fmt, insn, i);
        if (r < 0) return 0;
        if (r == 0) xxbyte_fmt_rewind(fmt, mark);
        else named = 1;
    }
    return 1;
}

static int fmt_plain(const xxbyte_instruction *insn, xxbyte_fmt *fmt);

/* "mnemonic operands" of a nested (switch case) instruction. */
static int fmt_nested(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    const char *m = insn->mnemonic;
    for (; *m; ++m) {
        char c = *m;
        if ((fmt->flags & XXBYTE_FORMAT_UPPERCASE) && c >= 'a' && c <= 'z') c = (char)(c - 32);
        if (!xxbyte_fmt_char(fmt, c)) return 0;
    }
    return fmt_plain(insn, fmt);
}

static int fmt_plain(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    xx_buf_t *out = fmt->out;
    uint32_t i, layout = hb_ops[insn->opcode].layout;
    const uint8_t *code = insn->code;

    if (insn->operand_count == 0 && layout != HL_THREADSTATICS) return 1;
    xx_buf_append_char(out, ' ');
    switch (layout) {
        case HL_STR8:
        case HL_STR16:
        case HL_STR24: {
            const xxbyte_operand *op = &insn->operands[0];
            const uint8_t *s = code + op->value;
            xxbyte_harbour_put_string(out, s, op->size - 1u);
            if (s[op->size - 1u]) xx_buf_appendf(out, ", 0x%02X", (unsigned)s[op->size - 1u]);
            return xx_buf_ok(out);
        }
        case HL_STRHIDDEN: {
            const xxbyte_operand *op = &insn->operands[1];
            const uint8_t *s = code + op->value;
            xx_buf_appendf(out, "%u, ", (unsigned)insn->operands[0].value);
            if (insn->operands[0].value == 1) {
                uint8_t small[256];
                uint8_t *plain = op->size <= sizeof(small) ? small : (uint8_t *)xx_mem_alloc(op->size);
                if (!plain) return 0;
                for (i = 0; i < op->size; ++i) plain[i] = (uint8_t)(s[i] ^ 0xF3u);
                xxbyte_harbour_put_string(out, plain, op->size);
                if (plain != small) xx_mem_free(plain);
            } else {
                xx_buf_append_str(out, "x\"");
                for (i = 0; i < op->size; ++i) xx_buf_appendf(out, "%02X", (unsigned)s[i]);
                xx_buf_append_char(out, '"');
            }
            return xx_buf_ok(out);
        }
        case HL_MODULENAME:
            xxbyte_harbour_put_string(out, code + insn->operands[0].value, insn->operands[0].size - 1u);
            return xx_buf_ok(out);
        case HL_LOCALNAME:
            xx_buf_appendf(out, "%u, ", (unsigned)insn->operands[0].value);
            xxbyte_harbour_put_string(out, code + insn->operands[1].value, insn->operands[1].size - 1u);
            return fmt_comment(insn, fmt) && xx_buf_ok(out);
        case HL_STATICNAME:
            xx_buf_appendf(out, "%u, %u, ", (unsigned)insn->operands[0].value, (unsigned)insn->operands[1].value);
            xxbyte_harbour_put_string(out, code + insn->operands[2].value, insn->operands[2].size - 1u);
            return fmt_comment(insn, fmt) && xx_buf_ok(out);
        case HL_DOUBLE: {
            uint64_t bits = (uint64_t)insn->operands[0].value;
            double v;
            if ((bits & UINT64_C(0x7FF0000000000000)) == UINT64_C(0x7FF0000000000000) && (bits & UINT64_C(0x000FFFFFFFFFFFFF)))
                xx_buf_appendf(out, "nan:0x%016llX", (unsigned long long)bits);
            else {
                memcpy(&v, &bits, sizeof(v));
                if (!xxbyte_fmt_double(fmt, v)) return 0;
            }
            xx_buf_appendf(out, ", %u, %u", (unsigned)insn->operands[1].value, (unsigned)insn->operands[2].value);
            return xx_buf_ok(out);
        }
        case HL_DATE: put_date(out, (uint32_t)insn->operands[0].value); return xx_buf_ok(out);
        case HL_TSTAMP: put_timestamp(out, (uint32_t)insn->operands[0].value, (uint32_t)insn->operands[1].value); return xx_buf_ok(out);
        case HL_BLOCK8: return fmt_branch(fmt, &insn->operands[0]);
        case HL_BLOCK16:
        case HL_BLOCK24:
            if (!fmt_branch(fmt, &insn->operands[0])) return 0;
            xx_buf_appendf(out, ", %u, [", (unsigned)insn->operands[1].value);
            for (i = 0; i < insn->table_count; ++i) xx_buf_appendf(out, i ? ", %u" : "%u", (unsigned)xxbyte_u16le(code + insn->table_offset + 2u * i));
            xx_buf_append_char(out, ']');
            return xx_buf_ok(out);
        case HL_THREADSTATICS:
            xx_buf_append_char(out, '[');
            for (i = 0; i < insn->table_count; ++i) xx_buf_appendf(out, i ? ", %u" : "%u", (unsigned)xxbyte_u16le(code + insn->table_offset + 2u * i));
            xx_buf_append_char(out, ']');
            return xx_buf_ok(out);
        case HL_SWITCH: {
            size_t at = 3;
            xx_buf_appendf(out, "%u", (unsigned)insn->operands[0].value);
            for (i = 0; i < insn->table_count; ++i) {
                xxbyte_instruction push, jump;
                size_t c = switch_case(code + at, insn->size - at, insn->address + at, &push, &jump);
                if (!c) return 0;
                push.family = jump.family = insn->family;
                push.mode = jump.mode = insn->mode;
                xx_buf_append_str(out, " [");
                if (!fmt_nested(&push, fmt)) return 0;
                xx_buf_append_str(out, ": ");
                if (!fmt_nested(&jump, fmt)) return 0;
                xx_buf_append_char(out, ']');
                at += c;
            }
            return xx_buf_ok(out);
        }
        default: break;
    }
    for (i = 0; i < insn->operand_count; ++i) {
        const xxbyte_operand *op = &insn->operands[i];
        if (i) xx_buf_append_str(out, ", ");
        if (op->type == XXBYTE_OPERAND_BRANCH) {
            if (!fmt_branch(fmt, op)) return 0;
        } else if (op->flags & XXBYTE_OPERAND_FLAG_SIGNED) xx_buf_appendf(out, "%lld", (long long)op->value);
        else xx_buf_appendf(out, "%llu", (unsigned long long)(uint64_t)op->value);
    }
    return fmt_comment(insn, fmt) && xx_buf_ok(out);
}

/* ---- family ops ---- */

static xxbyte_status hb_check_mode(uint32_t mode)
{
    return mode == XXBYTE_HARBOUR_MODE_V3 ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static xxbyte_status hb_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    (void)mode;
    (void)context;
    return xxbyte_harbour_decode_one(code, code_size, address, insn);
}

xxbyte_status xxbyte_harbour_switch_case(const xxbyte_instruction *instruction, uint32_t index, xxbyte_harbour_case *info)
{
    size_t at = 3;
    uint32_t i;
    if (!instruction || !info || instruction->family != XXBYTE_FAMILY_HARBOUR || instruction->opcode != HB_OP_SWITCH || !instruction->code ||
        index >= instruction->table_count)
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    for (i = 0;; ++i) {
        xxbyte_instruction push, jump;
        size_t c = switch_case(instruction->code + at, instruction->size - at, instruction->address + at, &push, &jump);
        if (!c) return XXBYTE_STATUS_INVALID_INSTRUCTION;
        if (i == index) {
            memset(info, 0, sizeof(*info));
            info->push_offset = (uint32_t)at;
            info->jump_offset = (uint32_t)at + push.size;
            info->target = (uint64_t)jump.operands[0].value;
            if (push.opcode == OP_PUSHNIL) info->kind = XXBYTE_HARBOUR_CASE_OTHERWISE;
            else if (push.opcode == OP_PUSHLONG || push.opcode == OP_PUSHLONGLONG) {
                info->kind = XXBYTE_HARBOUR_CASE_INTEGER;
                info->value = push.operands[0].value;
            } else {
                info->kind = XXBYTE_HARBOUR_CASE_STRING;
                info->text = push.code + push.operands[0].value;
                info->length = push.operands[0].size - 1u;
            }
            return XXBYTE_STATUS_OK;
        }
        at += c;
    }
}

static xxbyte_status hb_switch_entry(const xxbyte_instruction *instruction, uint32_t index, int64_t *key, int64_t *target)
{
    xxbyte_harbour_case c;
    xxbyte_status st = xxbyte_harbour_switch_case(instruction, index, &c);
    if (st != XXBYTE_STATUS_OK) return st;
    *key = c.kind == XXBYTE_HARBOUR_CASE_INTEGER ? c.value : 0;
    *target = (int64_t)c.target;
    return XXBYTE_STATUS_OK;
}

xxbyte_status xxbyte_harbour_table_entry(const xxbyte_instruction *instruction, uint32_t index, uint32_t *value)
{
    if (!instruction || !value || instruction->family != XXBYTE_FAMILY_HARBOUR || !instruction->code || index >= instruction->table_count ||
        instruction->opcode == HB_OP_SWITCH)
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    *value = xxbyte_u16le(instruction->code + instruction->table_offset + 2u * index);
    return XXBYTE_STATUS_OK;
}

const char *xxbyte_harbour_opcode_name(uint32_t opcode)
{
    return opcode <= XXBYTE_HARBOUR_OPCODE_MAX ? hb_ops[opcode].name : NULL;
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

const char *xxbyte_harbour_opcode_operands(uint32_t opcode)
{
    static const char *const shapes[] = {
        "",         "u8",         "u16",           "u8",          "u16",       "frame",     "largeframe", "timestamp",  "date",     "jump8",
        "jump16",   "jump24",     "localname",     "modulename",  "staticname", "sym8",     "sym16",      "parameter",  "local8",   "local16",
        "static16", "block8",     "block16",       "block24",     "s8",        "s16",       "s32",        "s64",        "double",   "str8",
        "str16",    "str24",      "strhidden",     "statics",     "threadstatics", "localnearaddint", "localaddint", "enumstart", "switch", "sym16"};
    if (opcode > XXBYTE_HARBOUR_OPCODE_MAX || !hb_ops[opcode].name || hb_ops[opcode].layout >= sizeof(shapes) / sizeof(shapes[0])) return NULL;
    return shapes[hb_ops[opcode].layout];
}

int32_t xxbyte_harbour_opcode_from_name(const char *name)
{
    uint32_t i;
    if (!name) return -1;
    for (i = 0; i <= XXBYTE_HARBOUR_OPCODE_MAX; ++i)
        if (hb_ops[i].name && ieq(hb_ops[i].name, name)) return (int32_t)i;
    return -1;
}

const char *xxbyte_harbour_mode_name(uint32_t mode)
{
    return mode == XXBYTE_HARBOUR_MODE_V3 ? "harbour3" : NULL;
}

xxbyte_status xxbyte_harbour_mode_from_name(const char *name, uint32_t *mode)
{
    if (!name || !mode) return XXBYTE_STATUS_INVALID_ARGUMENT;
    if (ieq(name, "harbour3") || ieq(name, "harbour") || ieq(name, "v3")) {
        *mode = XXBYTE_HARBOUR_MODE_V3;
        return XXBYTE_STATUS_OK;
    }
    return XXBYTE_STATUS_UNSUPPORTED_MODE;
}

const xxbyte_family_ops xxbyte_harbour_ops = {
    XXBYTE_FAMILY_HARBOUR, XXBYTE_HARBOUR_MODE_DEFAULT, hb_check_mode, hb_decode, hb_switch_entry, fmt_plain, NULL, xxbyte_harbour_list_file,
};

#endif
