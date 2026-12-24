/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Emacs Lisp byte-code decoder. The opcode numbers and names are facts of
 * the byte-code format (written from the format description and checked
 * against Emacs's disassembler as a black box); no Emacs source is used.
 */
#include "xxbyte_internal.h"

#if XXBYTE_USE_ELC

#include "xxbyte_elc_internal.h"

#include <string.h>

/* Operand shapes. */
enum {
    ELC_K_INVALID = 0,
    ELC_K_NONE,     /* no operand */
    ELC_K_RANGE,    /* op+0..5 in the opcode, op+6 one byte, op+7 two bytes */
    ELC_K_CONST,    /* 0xC0..0xFF: constant index in the opcode */
    ELC_K_CONST2,   /* 0x81: two-byte constant index */
    ELC_K_JUMP,     /* two-byte absolute target */
    ELC_K_RJUMP,    /* one-byte relative target (operand - 128 from the next pc) */
    ELC_K_BYTE,     /* one-byte count */
    ELC_K_WORD,     /* two-byte count (stack-set2) */
    ELC_K_DISCARDN  /* one byte: count | 0x80 to preserve the top */
};

/* Mode gates. */
enum {
    ELC_G_ALL = 0,
    ELC_G_LEX,     /* mode >= 24 */
    ELC_G_HANDLER, /* mode >= 25 */
    ELC_G_SWITCH,  /* mode >= 26 */
    ELC_G_OLD      /* mode <= 25 */
};

typedef struct elc_op {
    const char *name;
    uint8_t kind;
    uint8_t gate;
    uint16_t group;
    uint8_t index_kind; /* for RANGE: 0 IMMEDIATE, else the INDEX kind */
} elc_op;

#define OP(n) {n, ELC_K_NONE, ELC_G_ALL, XXBYTE_GROUP_NONE, 0}
#define NOP {NULL, ELC_K_INVALID, ELC_G_ALL, 0, 0}

/* Range bases (opcode >> 3 for 0..47). */
static const elc_op elc_ranges[6] = {
    {"stack-ref", ELC_K_RANGE, ELC_G_LEX, XXBYTE_GROUP_NONE, 0},
    {"varref", ELC_K_RANGE, ELC_G_ALL, XXBYTE_GROUP_NONE, XXBYTE_ELC_INDEX_SYMBOL},
    {"varset", ELC_K_RANGE, ELC_G_ALL, XXBYTE_GROUP_NONE, XXBYTE_ELC_INDEX_SYMBOL},
    {"varbind", ELC_K_RANGE, ELC_G_ALL, XXBYTE_GROUP_NONE, XXBYTE_ELC_INDEX_SYMBOL},
    {"call", ELC_K_RANGE, ELC_G_ALL, XXBYTE_GROUP_CALL, 0},
    {"unbind", ELC_K_RANGE, ELC_G_ALL, XXBYTE_GROUP_NONE, 0},
};

/* Opcodes 48..191 (0xC0.. are constants). */
static const elc_op elc_ops[144] = {
    /* 48 */ {"pophandler", ELC_K_NONE, ELC_G_HANDLER, XXBYTE_GROUP_NONE, 0},
    /* 49 */ {"pushconditioncase", ELC_K_JUMP, ELC_G_HANDLER, XXBYTE_GROUP_CONDITIONAL, 0},
    /* 50 */ {"pushcatch", ELC_K_JUMP, ELC_G_HANDLER, XXBYTE_GROUP_CONDITIONAL, 0},
    /* 51-55 */ NOP, NOP, NOP, NOP, NOP,
    /* 56 */ OP("nth"), OP("symbolp"), OP("consp"), OP("stringp"), OP("listp"), OP("eq"), OP("memq"), OP("not"),
    /* 64 */ OP("car"), OP("cdr"), OP("cons"), OP("list1"), OP("list2"), OP("list3"), OP("list4"), OP("length"),
    /* 72 */ OP("aref"), OP("aset"), OP("symbol-value"), OP("symbol-function"), OP("set"), OP("fset"), OP("get"), OP("substring"),
    /* 80 */ OP("concat2"), OP("concat3"), OP("concat4"), OP("sub1"), OP("add1"), OP("eqlsign"), OP("gtr"), OP("lss"),
    /* 88 */ OP("leq"), OP("geq"), OP("diff"), OP("negate"), OP("plus"), OP("max"), OP("min"), OP("mult"),
    /* 96 */ OP("point"), OP("save-current-buffer-OBSOLETE"), OP("goto-char"), OP("insert"), OP("point-max"), OP("point-min"), OP("char-after"),
    OP("following-char"),
    /* 104 */ OP("preceding-char"), OP("current-column"), OP("indent-to"), NOP, OP("eolp"), OP("eobp"), OP("bolp"), OP("bobp"),
    /* 112 */ OP("current-buffer"), OP("set-buffer"), OP("save-current-buffer"), NOP, OP("interactive-p"), OP("forward-char"), OP("forward-word"),
    OP("skip-chars-forward"),
    /* 120 */ OP("skip-chars-backward"), OP("forward-line"), OP("char-syntax"), OP("buffer-substring"), OP("delete-region"), OP("narrow-to-region"),
    OP("widen"), OP("end-of-line"),
    /* 128 */ NOP,
    /* 129 */ {"constant", ELC_K_CONST2, ELC_G_ALL, XXBYTE_GROUP_NONE, XXBYTE_INDEX_CONSTANT},
    /* 130 */ {"goto", ELC_K_JUMP, ELC_G_ALL, XXBYTE_GROUP_JUMP | XXBYTE_GROUP_STOP, 0},
    /* 131 */ {"goto-if-nil", ELC_K_JUMP, ELC_G_ALL, XXBYTE_GROUP_CONDITIONAL, 0},
    /* 132 */ {"goto-if-not-nil", ELC_K_JUMP, ELC_G_ALL, XXBYTE_GROUP_CONDITIONAL, 0},
    /* 133 */ {"goto-if-nil-else-pop", ELC_K_JUMP, ELC_G_ALL, XXBYTE_GROUP_CONDITIONAL, 0},
    /* 134 */ {"goto-if-not-nil-else-pop", ELC_K_JUMP, ELC_G_ALL, XXBYTE_GROUP_CONDITIONAL, 0},
    /* 135 */ {"return", ELC_K_NONE, ELC_G_ALL, XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP, 0},
    /* 136 */ OP("discard"), OP("dup"), OP("save-excursion"), OP("save-window-excursion"), OP("save-restriction"), OP("catch"), OP("unwind-protect"),
    OP("condition-case"),
    /* 144 */ OP("temp-output-buffer-setup"), OP("temp-output-buffer-show"),
    /* 146 */ {"unbind-all", ELC_K_NONE, ELC_G_OLD, XXBYTE_GROUP_NONE, 0},
    /* 147 */ OP("set-marker"), OP("match-beginning"), OP("match-end"), OP("upcase"), OP("downcase"),
    /* 152 */ OP("string="), OP("string<"), OP("equal"), OP("nthcdr"), OP("elt"), OP("member"), OP("assq"), OP("nreverse"),
    /* 160 */ OP("setcar"), OP("setcdr"), OP("car-safe"), OP("cdr-safe"), OP("nconc"), OP("quo"), OP("rem"), OP("numberp"),
    /* 168 */ OP("integerp"), NOP,
    /* 170 */ {"Rgoto", ELC_K_RJUMP, ELC_G_OLD, XXBYTE_GROUP_JUMP | XXBYTE_GROUP_STOP, 0},
    /* 171 */ {"Rgoto-if-nil", ELC_K_RJUMP, ELC_G_OLD, XXBYTE_GROUP_CONDITIONAL, 0},
    /* 172 */ {"Rgoto-if-not-nil", ELC_K_RJUMP, ELC_G_OLD, XXBYTE_GROUP_CONDITIONAL, 0},
    /* 173 */ {"Rgoto-if-nil-else-pop", ELC_K_RJUMP, ELC_G_OLD, XXBYTE_GROUP_CONDITIONAL, 0},
    /* 174 */ {"Rgoto-if-not-nil-else-pop", ELC_K_RJUMP, ELC_G_OLD, XXBYTE_GROUP_CONDITIONAL, 0},
    /* 175 */ {"listN", ELC_K_BYTE, ELC_G_ALL, XXBYTE_GROUP_NONE, 0},
    /* 176 */ {"concatN", ELC_K_BYTE, ELC_G_ALL, XXBYTE_GROUP_NONE, 0},
    /* 177 */ {"insertN", ELC_K_BYTE, ELC_G_ALL, XXBYTE_GROUP_NONE, 0},
    /* 178 */ {"stack-set", ELC_K_BYTE, ELC_G_LEX, XXBYTE_GROUP_NONE, 0},
    /* 179 */ {"stack-set", ELC_K_WORD, ELC_G_LEX, XXBYTE_GROUP_NONE, 0},
    /* 180 */ NOP, NOP,
    /* 182 */ {"discardN", ELC_K_DISCARDN, ELC_G_LEX, XXBYTE_GROUP_NONE, 0},
    /* 183 */ {"switch", ELC_K_NONE, ELC_G_SWITCH, XXBYTE_GROUP_SWITCH, 0},
    /* 184 */ NOP, NOP, NOP, NOP, NOP, NOP, NOP, NOP,
};

static const elc_op elc_constant_op = {"constant", ELC_K_CONST, ELC_G_ALL, XXBYTE_GROUP_NONE, XXBYTE_INDEX_CONSTANT};

static int gate_ok(uint32_t mode, uint8_t gate)
{
    switch (gate) {
        case ELC_G_LEX: return mode >= 24;
        case ELC_G_HANDLER: return mode >= 25;
        case ELC_G_SWITCH: return mode >= 26;
        case ELC_G_OLD: return mode <= 25;
        default: return 1;
    }
}

static const elc_op *lookup(uint32_t mode, uint32_t opcode)
{
    const elc_op *op;
    if (opcode > 0xFFu) return NULL;
    if (opcode >= 0xC0u) return &elc_constant_op;
    if (opcode < 48u) {
        op = &elc_ranges[opcode >> 3];
        if (opcode == 0) return NULL; /* stack-ref 0 is dup */
    } else {
        op = &elc_ops[opcode - 48u];
    }
    if (op->kind == ELC_K_INVALID || !gate_ok(mode, op->gate)) return NULL;
    return op;
}

const char *xxbyte_elc_opcode_name(uint32_t mode, uint32_t opcode)
{
    const elc_op *op;
    if (mode < XXBYTE_ELC_MODE_MIN || mode > XXBYTE_ELC_MODE_MAX) return NULL;
    op = lookup(mode, opcode);
    if (!op) return NULL;
    if (op->kind == ELC_K_DISCARDN) return "discardN";
    return op->name;
}

static xxbyte_status elc_check_mode(uint32_t mode)
{
    return mode >= XXBYTE_ELC_MODE_MIN && mode <= XXBYTE_ELC_MODE_MAX ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static void add(xxbyte_instruction *insn, uint8_t type, uint8_t kind, uint16_t flags, uint32_t size, int64_t value)
{
    xxbyte_operand *o = &insn->operands[insn->operand_count++];
    o->type = type;
    o->kind = kind;
    o->flags = flags;
    o->size = size;
    o->value = value;
    o->extra = 0;
}

static void add_counted(xxbyte_instruction *insn, const elc_op *op, uint32_t size, int64_t value, int is_long)
{
    uint16_t flags = (uint16_t)((size == 0 ? XXBYTE_OPERAND_FLAG_IMPLICIT : 0u) | (is_long ? XXBYTE_ELC_OPERAND_FLAG_LONG : 0u));
    if (op->index_kind) add(insn, XXBYTE_OPERAND_INDEX, op->index_kind, flags, size, value);
    else add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, flags, size, value);
}

xxbyte_status xxbyte_elc_decode_one(uint32_t mode, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    uint32_t opcode = code[0];
    const elc_op *op = lookup(mode, opcode);
    uint32_t v;

    if (!op) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    insn->opcode = opcode;
    insn->id = opcode + 1u;
    insn->group = op->group;
    insn->mnemonic = op->name;
    insn->size = 1;
    switch (op->kind) {
        case ELC_K_NONE: break;
        case ELC_K_RANGE: {
            uint32_t low = opcode & 7u;
            /* stack-ref has no in-opcode 0 (that is dup) */
            uint32_t inline_min = opcode < 8u ? 1u : 0u;
            if (low < 6u) {
                add_counted(insn, op, 0, low, 0);
            } else if (low == 6u) {
                if (code_size < 2) return XXBYTE_STATUS_TRUNCATED;
                v = code[1];
                insn->size = 2;
                add_counted(insn, op, 1, v, v >= inline_min && v < 6u);
            } else {
                if (code_size < 3) return XXBYTE_STATUS_TRUNCATED;
                v = (uint32_t)code[1] | ((uint32_t)code[2] << 8);
                insn->size = 3;
                add_counted(insn, op, 2, v, v < 256u);
            }
            break;
        }
        case ELC_K_CONST: add_counted(insn, op, 0, opcode - 0xC0u, 0); break;
        case ELC_K_CONST2:
            if (code_size < 3) return XXBYTE_STATUS_TRUNCATED;
            v = (uint32_t)code[1] | ((uint32_t)code[2] << 8);
            insn->size = 3;
            add_counted(insn, op, 2, v, v < 64u);
            break;
        case ELC_K_JUMP:
            if (code_size < 3) return XXBYTE_STATUS_TRUNCATED;
            v = (uint32_t)code[1] | ((uint32_t)code[2] << 8);
            insn->size = 3;
            add(insn, XXBYTE_OPERAND_BRANCH, 0, 0, 2, (int64_t)v);
            break;
        case ELC_K_RJUMP:
            if (code_size < 2) return XXBYTE_STATUS_TRUNCATED;
            insn->size = 2;
            add(insn, XXBYTE_OPERAND_BRANCH, 0, 0, 1, (int64_t)(address + 2u + (uint64_t)code[1] - 128u));
            break;
        case ELC_K_BYTE:
            if (code_size < 2) return XXBYTE_STATUS_TRUNCATED;
            insn->size = 2;
            add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, 0, 1, code[1]);
            break;
        case ELC_K_WORD:
            if (code_size < 3) return XXBYTE_STATUS_TRUNCATED;
            v = (uint32_t)code[1] | ((uint32_t)code[2] << 8);
            insn->size = 3;
            add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, (uint16_t)(v < 256u ? XXBYTE_ELC_OPERAND_FLAG_LONG : 0u), 2, v);
            break;
        case ELC_K_DISCARDN:
            if (code_size < 2) return XXBYTE_STATUS_TRUNCATED;
            insn->size = 2;
            if (code[1] & 0x80u) insn->mnemonic = "discardN-preserve-tos";
            add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, 0, 1, code[1] & 0x7Fu);
            break;
        default: return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    return XXBYTE_STATUS_OK;
}

static xxbyte_status elc_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    (void)context;
    return xxbyte_elc_decode_one(mode, code, code_size, address, insn);
}

static int elc_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    const xxbyte_operand *o;
    if (insn->operand_count == 0) return 1;
    o = &insn->operands[0];
    if (!xxbyte_fmt_char(fmt, ' ')) return 0;
    if (o->flags & XXBYTE_ELC_OPERAND_FLAG_LONG) {
        if (!xxbyte_fmt_str(fmt, o->size == 1 ? "byte " : "word ")) return 0;
    }
    if (o->type == XXBYTE_OPERAND_INDEX || o->type == XXBYTE_OPERAND_BRANCH) {
        int r = xxbyte_fmt_resolve(fmt, insn, 0);
        if (r < 0) return 0;
        if (r > 0) return 1;
    }
    return xxbyte_fmt_printf(fmt, "%lld", (long long)o->value);
}

static const char *const elc_mode_names[] = {"emacs19", "emacs20", "emacs21", "emacs22", "emacs23", "emacs24", "emacs25",
                                             "emacs26", "emacs27", "emacs28", "emacs29", "emacs30", "emacs31"};

const char *xxbyte_elc_mode_name(uint32_t mode)
{
    if (mode < XXBYTE_ELC_MODE_MIN || mode > XXBYTE_ELC_MODE_MAX) return NULL;
    return elc_mode_names[mode - XXBYTE_ELC_MODE_MIN];
}

xxbyte_status xxbyte_elc_mode_from_name(const char *name, uint32_t *mode)
{
    uint32_t v = 0;
    int digits = 0;
    if (!name || !mode) return XXBYTE_STATUS_INVALID_ARGUMENT;
    if (strncmp(name, "emacs", 5) == 0) name += 5;
    else if (strncmp(name, "elc", 3) == 0) name += 3;
    while (*name >= '0' && *name <= '9' && digits < 4) {
        v = v * 10u + (uint32_t)(*name++ - '0');
        ++digits;
    }
    if (*name || digits == 0 || elc_check_mode(v) != XXBYTE_STATUS_OK) return XXBYTE_STATUS_UNSUPPORTED_MODE;
    *mode = v;
    return XXBYTE_STATUS_OK;
}

int xxbyte_elc_argdesc(int64_t value, uint32_t *required, uint32_t *total, int *rest)
{
    uint32_t req, tot;
    if (value < 0 || value > 0x7FFF) return 0;
    req = (uint32_t)value & 0x7Fu;
    tot = (uint32_t)(value >> 8) & 0x7Fu;
    if (tot < req) return 0;
    if (required) *required = req;
    if (total) *total = tot;
    if (rest) *rest = (value & 0x80) != 0;
    return 1;
}

const xxbyte_family_ops xxbyte_elc_ops = {
    XXBYTE_FAMILY_ELC, XXBYTE_ELC_MODE_DEFAULT, elc_check_mode, elc_decode, NULL, elc_format_operands, NULL, xxbyte_elc_list_file,
};

#endif
