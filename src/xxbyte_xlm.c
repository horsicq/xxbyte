/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Excel 4.0 macro (XLM) formula tokens: the BIFF8 Rgce of [MS-XLS] 2.5.198.
 * One instruction per token; xxbyte_xlm_formula renders a whole token
 * stream as the formula text.
 */

#include "xxbyte_xlm_internal.h"

#include <xxfclib/memory/xx_memory.h>

#if XXBYTE_USE_XLM

#define XLM_FUNC_GOTO 53u
#define XLM_FUNC_HALT 54u
#define XLM_FUNC_RETURN 55u
#define XLM_FUNC_USER 255u
#define XLM_MAX_STACK 1024u
#define XLM_MAX_TEXT (1024u * 1024u)

enum {
    XLM_K_NONE = 0,
    XLM_K_OPERATOR,  /* binary operator */
    XLM_K_UNARY,     /* prefix or suffix operator */
    XLM_K_PAREN,
    XLM_K_MISSARG,
    XLM_K_STR,
    XLM_K_ERR,
    XLM_K_BOOL,
    XLM_K_INT,
    XLM_K_NUM,
    XLM_K_EXP,       /* ptgExp, ptgTbl */
    XLM_K_ATTR,
    XLM_K_LIST,
    XLM_K_SXNAME,
    XLM_K_ARRAY,
    XLM_K_FUNC,
    XLM_K_FUNCVAR,
    XLM_K_NAME,
    XLM_K_REF,
    XLM_K_AREA,
    XLM_K_MEM,       /* ptgMemArea, ptgMemErr, ptgMemNoMem: 4 unused bytes, cce */
    XLM_K_MEMFUNC,
    XLM_K_REFERR,
    XLM_K_AREAERR,
    XLM_K_REFN,
    XLM_K_AREAN,
    XLM_K_NAMEX,
    XLM_K_REF3D,
    XLM_K_AREA3D,
    XLM_K_REFERR3D,
    XLM_K_AREAERR3D
};

typedef struct xlm_base {
    const char *name;
    uint8_t kind;
    const char *text; /* operator text */
} xlm_base;

static const xlm_base xlm_bases[0x20] = {
    {NULL, 0, NULL},
    {"ptgExp", XLM_K_EXP, NULL},
    {"ptgTbl", XLM_K_EXP, NULL},
    {"ptgAdd", XLM_K_OPERATOR, "+"},
    {"ptgSub", XLM_K_OPERATOR, "-"},
    {"ptgMul", XLM_K_OPERATOR, "*"},
    {"ptgDiv", XLM_K_OPERATOR, "/"},
    {"ptgPower", XLM_K_OPERATOR, "^"},
    {"ptgConcat", XLM_K_OPERATOR, "&"},
    {"ptgLT", XLM_K_OPERATOR, "<"},
    {"ptgLE", XLM_K_OPERATOR, "<="},
    {"ptgEQ", XLM_K_OPERATOR, "="},
    {"ptgGE", XLM_K_OPERATOR, ">="},
    {"ptgGT", XLM_K_OPERATOR, ">"},
    {"ptgNE", XLM_K_OPERATOR, "<>"},
    {"ptgIsect", XLM_K_OPERATOR, " "},
    {"ptgUnion", XLM_K_OPERATOR, ","},
    {"ptgRange", XLM_K_OPERATOR, ":"},
    {"ptgUplus", XLM_K_UNARY, "+"},
    {"ptgUminus", XLM_K_UNARY, "-"},
    {"ptgPercent", XLM_K_UNARY, "%"},
    {"ptgParen", XLM_K_PAREN, NULL},
    {"ptgMissArg", XLM_K_MISSARG, NULL},
    {"ptgStr", XLM_K_STR, NULL},
    {NULL, 0, NULL}, /* ptgExtend: by eptg */
    {NULL, 0, NULL}, /* ptgAttr: by type */
    {NULL, 0, NULL}, /* ptgSheet, ptgEndSheet: not in BIFF8 */
    {NULL, 0, NULL},
    {"ptgErr", XLM_K_ERR, NULL},
    {"ptgBool", XLM_K_BOOL, NULL},
    {"ptgInt", XLM_K_INT, NULL},
    {"ptgNum", XLM_K_NUM, NULL},
};

#define XLM_CLS(n, k) {{"ptg" n, "ptg" n "V", "ptg" n "A"}, k}
typedef struct xlm_cls {
    const char *name[3];
    uint8_t kind;
} xlm_cls;

static const xlm_cls xlm_classes[0x20] = {
    XLM_CLS("Array", XLM_K_ARRAY),       XLM_CLS("Func", XLM_K_FUNC),         XLM_CLS("FuncVar", XLM_K_FUNCVAR),
    XLM_CLS("Name", XLM_K_NAME),         XLM_CLS("Ref", XLM_K_REF),           XLM_CLS("Area", XLM_K_AREA),
    XLM_CLS("MemArea", XLM_K_MEM),       XLM_CLS("MemErr", XLM_K_MEM),        XLM_CLS("MemNoMem", XLM_K_MEM),
    XLM_CLS("MemFunc", XLM_K_MEMFUNC),   XLM_CLS("RefErr", XLM_K_REFERR),     XLM_CLS("AreaErr", XLM_K_AREAERR),
    XLM_CLS("RefN", XLM_K_REFN),         XLM_CLS("AreaN", XLM_K_AREAN),       {{NULL, NULL, NULL}, 0},
    {{NULL, NULL, NULL}, 0},             {{NULL, NULL, NULL}, 0},             {{NULL, NULL, NULL}, 0},
    {{NULL, NULL, NULL}, 0},             {{NULL, NULL, NULL}, 0},             {{NULL, NULL, NULL}, 0},
    {{NULL, NULL, NULL}, 0},             {{NULL, NULL, NULL}, 0},             {{NULL, NULL, NULL}, 0},
    {{NULL, NULL, NULL}, 0},             XLM_CLS("NameX", XLM_K_NAMEX),       XLM_CLS("Ref3d", XLM_K_REF3D),
    XLM_CLS("Area3d", XLM_K_AREA3D),     XLM_CLS("RefErr3d", XLM_K_REFERR3D), XLM_CLS("AreaErr3d", XLM_K_AREAERR3D),
    {{NULL, NULL, NULL}, 0},             {{NULL, NULL, NULL}, 0},
};

/* Mnemonic ids: 1-0x7F the token byte (0x01-0x1F base, 0x20-0x7F class
 * tokens), then the ptgAttr and ptgExtend tokens. */
enum { XLM_ID_ATTR_FIRST = 0x80, XLM_ID_LIST = 0x90, XLM_ID_SXNAME = 0x91 };

static const struct {
    uint8_t type;
    const char *name;
} xlm_attrs[] = {
    {0x01, "ptgAttrSemi"},   {0x02, "ptgAttrIf"},     {0x04, "ptgAttrChoose"}, {0x08, "ptgAttrGoto"},    {0x10, "ptgAttrSum"},
    {0x20, "ptgAttrBaxcel"}, {0x21, "ptgAttrBaxcelSemi"}, {0x40, "ptgAttrSpace"},  {0x41, "ptgAttrSpaceSemi"},
};

static uint32_t rd16(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8;
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void add(xxbyte_instruction *insn, uint8_t type, uint8_t kind, uint16_t flags, uint32_t size, int64_t value)
{
    xxbyte_operand *op = &insn->operands[insn->operand_count++];
    op->type = type;
    op->kind = kind;
    op->flags = flags;
    op->size = size;
    op->value = value;
}

static void add_imm(xxbyte_instruction *insn, uint32_t size, int64_t value)
{
    add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, 0, size, value);
}

/* Absolute cell part: row (16 bits) and column word (14 bits, colRelative
 * bit 14, rowRelative bit 15). */
static void add_cell(xxbyte_instruction *insn, uint32_t row, uint32_t colword)
{
    add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, (colword & 0x8000u) ? XXBYTE_XLM_OPERAND_FLAG_RELATIVE : 0u, 2, row);
    add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, (colword & 0x4000u) ? XXBYTE_XLM_OPERAND_FLAG_RELATIVE : 0u, 2, colword & 0x3FFFu);
}

/* Shared-formula cell part: relative parts are signed offsets (the row a
 * 16-bit, the column an 8-bit signed integer). */
static void add_cell_n(xxbyte_instruction *insn, uint32_t row, uint32_t colword)
{
    if (colword & 0x8000u) add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, XXBYTE_XLM_OPERAND_FLAG_RELATIVE | XXBYTE_OPERAND_FLAG_SIGNED, 2, (int16_t)row);
    else add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, 0, 2, row);
    if (colword & 0x4000u)
        add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, XXBYTE_XLM_OPERAND_FLAG_RELATIVE | XXBYTE_OPERAND_FLAG_SIGNED, 2, (int8_t)(colword & 0xFFu));
    else add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, 0, 2, colword & 0x3FFFu);
}

static int xlm_kind_of(const xxbyte_instruction *insn)
{
    uint32_t ptg = insn->opcode;
    if (ptg >= 0x100u) {
        if ((ptg >> 8) == 0x19u) return XLM_K_ATTR;
        return (ptg & 0xFFu) == 0x19u ? XLM_K_LIST : XLM_K_SXNAME;
    }
    if (ptg < 0x20u) return xlm_bases[ptg].kind;
    return xlm_classes[ptg & 0x1Fu].kind;
}

xxbyte_status xxbyte_xlm_decode_token(const uint8_t *code, size_t size, uint64_t address, xxbyte_instruction *insn)
{
    uint32_t ptg = code[0], need = 1, kind;
    (void)address;
    insn->opcode = ptg;
    if (ptg == 0x18u || ptg == 0x19u) {
        uint32_t sub, i;
        if (size < 2) return XXBYTE_STATUS_TRUNCATED;
        sub = code[1];
        insn->opcode = ptg << 8 | sub;
        if (ptg == 0x19u) {
            for (i = 0; i < sizeof(xlm_attrs) / sizeof(xlm_attrs[0]); ++i)
                if (xlm_attrs[i].type == sub) break;
            if (i == sizeof(xlm_attrs) / sizeof(xlm_attrs[0])) return XXBYTE_STATUS_INVALID_INSTRUCTION;
            if (size < 4) return XXBYTE_STATUS_TRUNCATED;
            insn->id = XLM_ID_ATTR_FIRST + i;
            insn->mnemonic = xlm_attrs[i].name;
            insn->size = 4;
            if (sub == 0x04u) {
                uint32_t count = rd16(code + 2);
                uint64_t total = 4u + 2u * ((uint64_t)count + 1u);
                if (total > size) return XXBYTE_STATUS_TRUNCATED;
                insn->size = (uint32_t)total;
                insn->table_count = count + 1u;
                insn->table_offset = 4;
                insn->group = XXBYTE_GROUP_SWITCH;
                add_imm(insn, 2, count);
            } else if (sub == 0x40u || sub == 0x41u) {
                add_imm(insn, 1, code[2]);
                add_imm(insn, 1, code[3]);
            } else {
                add_imm(insn, 2, rd16(code + 2));
                if (sub == 0x08u) insn->group = XXBYTE_GROUP_JUMP | XXBYTE_GROUP_STOP;
                else if (sub == 0x02u) insn->group = XXBYTE_GROUP_CONDITIONAL;
            }
            return XXBYTE_STATUS_OK;
        }
        if (sub == 0x19u) { /* PtgList */
            if (size < 14) return XXBYTE_STATUS_TRUNCATED;
            insn->id = XLM_ID_LIST;
            insn->mnemonic = "ptgList";
            insn->size = 14;
            add(insn, XXBYTE_OPERAND_INDEX, XXBYTE_XLM_INDEX_EXTERN_SHEET, 0, 2, rd16(code + 2));
            add_imm(insn, 2, rd16(code + 4));
            add_imm(insn, 4, rd32(code + 6));
            add_imm(insn, 2, rd16(code + 10));
            add_imm(insn, 2, rd16(code + 12));
            return XXBYTE_STATUS_OK;
        }
        if (sub == 0x1Du) { /* PtgSxName */
            if (size < 6) return XXBYTE_STATUS_TRUNCATED;
            insn->id = XLM_ID_SXNAME;
            insn->mnemonic = "ptgSxName";
            insn->size = 6;
            add(insn, XXBYTE_OPERAND_INDEX, XXBYTE_XLM_INDEX_SX_NAME, 0, 4, rd32(code + 2));
            return XXBYTE_STATUS_OK;
        }
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    if (ptg >= 0x80u) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    if (ptg < 0x20u) {
        if (!xlm_bases[ptg].name) return XXBYTE_STATUS_INVALID_INSTRUCTION;
        insn->mnemonic = xlm_bases[ptg].name;
        kind = xlm_bases[ptg].kind;
    } else {
        const xlm_cls *c = &xlm_classes[ptg & 0x1Fu];
        if (!c->kind) return XXBYTE_STATUS_INVALID_INSTRUCTION;
        insn->mnemonic = c->name[(ptg >> 5) - 1u];
        kind = c->kind;
    }
    insn->id = ptg;
    switch (kind) {
        case XLM_K_EXP: need = 5; break;
        case XLM_K_STR:
            if (size < 3) return XXBYTE_STATUS_TRUNCATED;
            need = 3u + (uint32_t)code[1] * ((code[2] & 1u) ? 2u : 1u);
            if ((code[2] & 0xFEu) != 0) return XXBYTE_STATUS_INVALID_INSTRUCTION;
            break;
        case XLM_K_ERR:
        case XLM_K_BOOL: need = 2; break;
        case XLM_K_INT: need = 3; break;
        case XLM_K_NUM: need = 9; break;
        case XLM_K_ARRAY: need = 8; break;
        case XLM_K_FUNC: need = 3; break;
        case XLM_K_FUNCVAR: need = 4; break;
        case XLM_K_NAME: need = 5; break;
        case XLM_K_REF:
        case XLM_K_REFERR:
        case XLM_K_REFN: need = 5; break;
        case XLM_K_AREA:
        case XLM_K_AREAERR:
        case XLM_K_AREAN: need = 9; break;
        case XLM_K_MEM: need = 7; break;
        case XLM_K_MEMFUNC: need = 3; break;
        case XLM_K_NAMEX:
        case XLM_K_REF3D:
        case XLM_K_REFERR3D: need = 7; break;
        case XLM_K_AREA3D:
        case XLM_K_AREAERR3D: need = 11; break;
        default: need = 1; break;
    }
    if (need > size) return XXBYTE_STATUS_TRUNCATED;
    insn->size = need;
    switch (kind) {
        case XLM_K_EXP:
            add_imm(insn, 2, rd16(code + 1));
            add_imm(insn, 2, rd16(code + 3));
            break;
        case XLM_K_STR:
            add(insn, XXBYTE_OPERAND_BYTES, 0, (code[2] & 1u) ? XXBYTE_XLM_OPERAND_FLAG_UTF16 : 0u, need - 3u, 3);
            break;
        case XLM_K_ERR:
        case XLM_K_BOOL: add_imm(insn, 1, code[1]); break;
        case XLM_K_INT: add_imm(insn, 2, rd16(code + 1)); break;
        case XLM_K_NUM: {
            uint64_t bits = (uint64_t)rd32(code + 1) | (uint64_t)rd32(code + 5) << 32;
            add(insn, XXBYTE_OPERAND_FLOAT, 0, 0, 8, (int64_t)bits);
            break;
        }
        case XLM_K_FUNC: {
            uint32_t f = rd16(code + 1);
            add(insn, XXBYTE_OPERAND_INDEX, XXBYTE_XLM_INDEX_FUNCTION, 0, 2, f);
            insn->group = f == XLM_FUNC_GOTO ? XXBYTE_GROUP_JUMP | XXBYTE_GROUP_STOP
                          : f == XLM_FUNC_HALT || f == XLM_FUNC_RETURN ? XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP
                                                                        : XXBYTE_GROUP_CALL;
            break;
        }
        case XLM_K_FUNCVAR: {
            uint32_t tab = rd16(code + 2), f = tab & 0x7FFFu;
            int command = (tab & 0x8000u) != 0;
            add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, (code[1] & 0x80u) ? XXBYTE_XLM_OPERAND_FLAG_PROMPT : 0u, 1, code[1] & 0x7Fu);
            add(insn, XXBYTE_OPERAND_INDEX, command ? XXBYTE_XLM_INDEX_COMMAND : XXBYTE_XLM_INDEX_FUNCTION, 0, 2, f);
            insn->group = !command && f == XLM_FUNC_GOTO                             ? XXBYTE_GROUP_JUMP | XXBYTE_GROUP_STOP
                          : !command && (f == XLM_FUNC_HALT || f == XLM_FUNC_RETURN) ? XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP
                                                                                     : XXBYTE_GROUP_CALL;
            break;
        }
        case XLM_K_NAME: add(insn, XXBYTE_OPERAND_INDEX, XXBYTE_XLM_INDEX_NAME, 0, 4, rd32(code + 1)); break;
        case XLM_K_REF: add_cell(insn, rd16(code + 1), rd16(code + 3)); break;
        case XLM_K_REFN: add_cell_n(insn, rd16(code + 1), rd16(code + 3)); break;
        case XLM_K_AREA:
            add_cell(insn, rd16(code + 1), rd16(code + 5));
            add_cell(insn, rd16(code + 3), rd16(code + 7));
            break;
        case XLM_K_AREAN:
            add_cell_n(insn, rd16(code + 1), rd16(code + 5));
            add_cell_n(insn, rd16(code + 3), rd16(code + 7));
            break;
        case XLM_K_MEM: add_imm(insn, 2, rd16(code + 5)); break;
        case XLM_K_MEMFUNC: add_imm(insn, 2, rd16(code + 1)); break;
        case XLM_K_NAMEX:
            add(insn, XXBYTE_OPERAND_INDEX, XXBYTE_XLM_INDEX_EXTERN_SHEET, 0, 2, rd16(code + 1));
            add(insn, XXBYTE_OPERAND_INDEX, XXBYTE_XLM_INDEX_NAME, 0, 4, rd32(code + 3));
            break;
        case XLM_K_REF3D:
            add(insn, XXBYTE_OPERAND_INDEX, XXBYTE_XLM_INDEX_EXTERN_SHEET, 0, 2, rd16(code + 1));
            add_cell(insn, rd16(code + 3), rd16(code + 5));
            break;
        case XLM_K_AREA3D:
            add(insn, XXBYTE_OPERAND_INDEX, XXBYTE_XLM_INDEX_EXTERN_SHEET, 0, 2, rd16(code + 1));
            add_cell(insn, rd16(code + 3), rd16(code + 7));
            add_cell(insn, rd16(code + 5), rd16(code + 9));
            break;
        case XLM_K_REFERR3D:
        case XLM_K_AREAERR3D: add(insn, XXBYTE_OPERAND_INDEX, XXBYTE_XLM_INDEX_EXTERN_SHEET, 0, 2, rd16(code + 1)); break;
        default: break;
    }
    return XXBYTE_STATUS_OK;
}

static xxbyte_status xlm_check_mode(uint32_t mode)
{
    return mode == XXBYTE_XLM_MODE_BIFF8 ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static xxbyte_status xlm_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    (void)mode;
    (void)context;
    return xxbyte_xlm_decode_token(code, code_size, address, insn);
}

/* ---- text ---- */

static const char *xlm_error_text(uint32_t code)
{
    switch (code) {
        case 0x00: return "#NULL!";
        case 0x07: return "#DIV/0!";
        case 0x0F: return "#VALUE!";
        case 0x17: return "#REF!";
        case 0x1D: return "#NAME?";
        case 0x24: return "#NUM!";
        case 0x2A: return "#N/A";
        case 0x2B: return "#GETTING_DATA";
        default: return NULL;
    }
}

static void put_column(xx_buf_t *out, uint32_t col)
{
    char t[8];
    int n = 0, i;
    col += 1;
    while (col && n < 7) {
        t[n++] = (char)('A' + (col - 1) % 26);
        col = (col - 1) / 26;
    }
    for (i = n - 1; i >= 0; --i) xx_buf_append_char(out, t[i]);
}

/* "$A$1" / "A1" from a row and a column operand. */
static void put_a1(xx_buf_t *out, const xxbyte_operand *row, const xxbyte_operand *col)
{
    if (!(col->flags & XXBYTE_XLM_OPERAND_FLAG_RELATIVE)) xx_buf_append_char(out, '$');
    put_column(out, (uint32_t)col->value);
    if (!(row->flags & XXBYTE_XLM_OPERAND_FLAG_RELATIVE)) xx_buf_append_char(out, '$');
    xx_buf_appendf(out, "%u", (unsigned)row->value + 1u);
}

/* "R[-1]C2": relative parts as offsets, absolute parts 1-based. */
static void put_r1c1(xx_buf_t *out, const xxbyte_operand *row, const xxbyte_operand *col)
{
    if (row->flags & XXBYTE_XLM_OPERAND_FLAG_RELATIVE) {
        if (row->value) xx_buf_appendf(out, "R[%lld]", (long long)row->value);
        else xx_buf_append_char(out, 'R');
    } else {
        xx_buf_appendf(out, "R%u", (unsigned)row->value + 1u);
    }
    if (col->flags & XXBYTE_XLM_OPERAND_FLAG_RELATIVE) {
        if (col->value) xx_buf_appendf(out, "C[%lld]", (long long)col->value);
        else xx_buf_append_char(out, 'C');
    } else {
        xx_buf_appendf(out, "C%u", (unsigned)col->value + 1u);
    }
}

static void put_utf8(xx_buf_t *out, uint32_t c)
{
    if (c < 0x80u) {
        xx_buf_append_char(out, (char)c);
    } else if (c < 0x800u) {
        xx_buf_append_char(out, (char)(0xC0u | (c >> 6)));
        xx_buf_append_char(out, (char)(0x80u | (c & 0x3Fu)));
    } else {
        xx_buf_append_char(out, (char)(0xE0u | (c >> 12)));
        xx_buf_append_char(out, (char)(0x80u | ((c >> 6) & 0x3Fu)));
        xx_buf_append_char(out, (char)(0x80u | (c & 0x3Fu)));
    }
}

/* Excel string literal: quotes doubled, control characters as \xNN,
 * other characters as UTF-8 (8-bit characters are Latin-1). exact (the
 * token listing) also doubles backslashes, so that the text reads back
 * unambiguously. */
static void put_string(xx_buf_t *out, const uint8_t *chars, uint32_t size, int utf16, int exact)
{
    uint32_t i, step = utf16 ? 2u : 1u;
    xx_buf_append_char(out, '"');
    for (i = 0; i + step <= size; i += step) {
        uint32_t c = utf16 ? rd16(chars + i) : chars[i];
        if (c == '"') xx_buf_append_str(out, "\"\"");
        else if (c == '\\' && exact) xx_buf_append_str(out, "\\\\");
        else if (c < 0x20u || c == 0x7Fu) xx_buf_appendf(out, "\\x%02X", (unsigned)c);
        else if (c >= 0xD800u && c <= 0xDFFFu) xx_buf_appendf(out, "\\u%04X", (unsigned)c);
        else put_utf8(out, c);
    }
    xx_buf_append_char(out, '"');
}

static void put_float(xx_buf_t *out, uint64_t bits)
{
    xxbyte_fmt fmt;
    double d;
    memcpy(&d, &bits, sizeof(d));
    memset(&fmt, 0, sizeof(fmt));
    fmt.out = out;
    xxbyte_fmt_double(&fmt, d);
}

static void put_function(xx_buf_t *out, uint32_t number, int command)
{
    const char *name = xxbyte_xlm_function_name(number, command);
    if (name) xx_buf_append_str(out, name);
    else xx_buf_appendf(out, command ? "CMD_%u" : "FUNC_%u", (unsigned)number);
}

static void put_index_default(xx_buf_t *out, uint32_t kind, uint32_t value)
{
    switch (kind) {
        case XXBYTE_XLM_INDEX_NAME: xx_buf_appendf(out, "name_%u", (unsigned)value); break;
        case XXBYTE_XLM_INDEX_EXTERN_SHEET: xx_buf_appendf(out, "xti_%u", (unsigned)value); break;
        default: xx_buf_appendf(out, "%u", (unsigned)value); break;
    }
}

static void put_sheet_name(xx_buf_t *out, const char *name)
{
    const char *p;
    int quote = !name[0];
    for (p = name; *p; ++p)
        if (!((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '_' || *p == '.' || (unsigned char)*p >= 0x80u))
            quote = 1;
    if (!quote) {
        xx_buf_append_str(out, name);
        return;
    }
    xx_buf_append_char(out, '\'');
    for (p = name; *p; ++p) {
        if (*p == '\'') xx_buf_append_char(out, '\'');
        xx_buf_append_char(out, *p);
    }
    xx_buf_append_char(out, '\'');
}

/* Text of an operand token for the formula; the INDEX parts by names. */
static void token_text(const xxbyte_instruction *insn, int kind, const xxbyte_xlm_names *names, xx_buf_t *out)
{
    const xxbyte_operand *op = insn->operands;
    uint32_t sheet_operands = 0;
    if (kind == XLM_K_REF3D || kind == XLM_K_AREA3D || kind == XLM_K_REFERR3D || kind == XLM_K_AREAERR3D || kind == XLM_K_NAMEX) {
        uint32_t x = (uint32_t)op[0].value;
        if (names && x < names->sheet_count && names->sheets && names->sheets[x]) put_sheet_name(out, names->sheets[x]);
        else put_index_default(out, XXBYTE_XLM_INDEX_EXTERN_SHEET, x);
        xx_buf_append_char(out, '!');
        sheet_operands = 1;
    }
    op += sheet_operands;
    switch (kind) {
        case XLM_K_STR: put_string(out, insn->code + op[0].value, op[0].size, (op[0].flags & XXBYTE_XLM_OPERAND_FLAG_UTF16) != 0, 0); break;
        case XLM_K_ERR: {
            const char *e = xlm_error_text((uint32_t)op[0].value);
            if (e) xx_buf_append_str(out, e);
            else xx_buf_appendf(out, "#ERR%02X", (unsigned)op[0].value);
            break;
        }
        case XLM_K_BOOL:
            if (op[0].value <= 1) xx_buf_append_str(out, op[0].value ? "TRUE" : "FALSE");
            else xx_buf_appendf(out, "%u", (unsigned)op[0].value);
            break;
        case XLM_K_INT: xx_buf_appendf(out, "%u", (unsigned)op[0].value); break;
        case XLM_K_NUM: put_float(out, (uint64_t)op[0].value); break;
        case XLM_K_EXP: xx_buf_appendf(out, "R%uC%u", (unsigned)op[0].value + 1u, (unsigned)op[1].value + 1u); break;
        case XLM_K_NAME:
        case XLM_K_NAMEX: {
            uint32_t n = (uint32_t)op[0].value;
            if (names && n >= 1 && n <= names->name_count && names->names && names->names[n - 1]) xx_buf_append_str(out, names->names[n - 1]);
            else put_index_default(out, XXBYTE_XLM_INDEX_NAME, n);
            break;
        }
        case XLM_K_REF:
        case XLM_K_REF3D: put_a1(out, &op[0], &op[1]); break;
        case XLM_K_AREA:
        case XLM_K_AREA3D:
            put_a1(out, &op[0], &op[1]);
            xx_buf_append_char(out, ':');
            put_a1(out, &op[2], &op[3]);
            break;
        case XLM_K_REFN: put_r1c1(out, &op[0], &op[1]); break;
        case XLM_K_AREAN:
            put_r1c1(out, &op[0], &op[1]);
            xx_buf_append_char(out, ':');
            put_r1c1(out, &op[2], &op[3]);
            break;
        case XLM_K_REFERR:
        case XLM_K_AREAERR:
        case XLM_K_REFERR3D:
        case XLM_K_AREAERR3D: xx_buf_append_str(out, "#REF!"); break;
        case XLM_K_ARRAY: xx_buf_append_str(out, "{...}"); break;
        case XLM_K_MISSARG: break;
        case XLM_K_LIST: xx_buf_appendf(out, "Table%u[]", (unsigned)insn->operands[2].value); break;
        case XLM_K_SXNAME: xx_buf_appendf(out, "sxname_%u", (unsigned)op[0].value); break;
        default: break;
    }
}

/* ---- instruction formatter ---- */

static int fmt_index(xxbyte_fmt *fmt, const xxbyte_instruction *insn, uint32_t index)
{
    const xxbyte_operand *op = &insn->operands[index];
    int r = xxbyte_fmt_resolve(fmt, insn, index);
    if (r < 0) return 0;
    if (r > 0) return 1;
    if (op->kind == XXBYTE_XLM_INDEX_FUNCTION || op->kind == XXBYTE_XLM_INDEX_COMMAND)
        put_function(fmt->out, (uint32_t)op->value, op->kind == XXBYTE_XLM_INDEX_COMMAND);
    else put_index_default(fmt->out, op->kind, (uint32_t)op->value);
    return xx_buf_ok(fmt->out);
}

static int xlm_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    int kind = xlm_kind_of(insn);
    xx_buf_t *out = fmt->out;
    uint32_t i;
    if (insn->operand_count == 0 && kind != XLM_K_ARRAY) return 1;
    xx_buf_append_char(out, ' ');
    switch (kind) {
        case XLM_K_FUNC: return fmt_index(fmt, insn, 0);
        case XLM_K_FUNCVAR:
            xx_buf_appendf(out, "%u%s, ", (unsigned)insn->operands[0].value, (insn->operands[0].flags & XXBYTE_XLM_OPERAND_FLAG_PROMPT) ? "?" : "");
            return fmt_index(fmt, insn, 1);
        case XLM_K_NAME: return fmt_index(fmt, insn, 0);
        case XLM_K_NAMEX: return fmt_index(fmt, insn, 0) && xxbyte_fmt_str(fmt, ", ") && fmt_index(fmt, insn, 1);
        case XLM_K_REF3D:
        case XLM_K_AREA3D:
        case XLM_K_REFERR3D:
        case XLM_K_AREAERR3D: {
            xxbyte_instruction copy = *insn;
            if (!fmt_index(fmt, insn, 0)) return 0;
            xx_buf_append_char(out, '!');
            /* the cell text without the sheet part */
            copy.operand_count -= 1;
            memmove(copy.operands, copy.operands + 1, sizeof(copy.operands[0]) * copy.operand_count);
            token_text(&copy, kind == XLM_K_REF3D ? XLM_K_REF : kind == XLM_K_AREA3D ? XLM_K_AREA : XLM_K_REFERR, NULL, out);
            return xx_buf_ok(out);
        }
        case XLM_K_ATTR:
            if ((insn->opcode & 0xFFu) == 0x04u) {
                uint32_t off = 0;
                xx_buf_appendf(out, "%u [", (unsigned)insn->operands[0].value);
                for (i = 0; i < insn->table_count; ++i) {
                    xxbyte_xlm_choose_entry(insn, i, &off);
                    xx_buf_appendf(out, i ? ", %u" : "%u", (unsigned)off);
                }
                xx_buf_append_char(out, ']');
                return xx_buf_ok(out);
            }
            for (i = 0; i < insn->operand_count; ++i) xx_buf_appendf(out, i ? ", %u" : "%u", (unsigned)insn->operands[i].value);
            return xx_buf_ok(out);
        case XLM_K_LIST:
            if (!fmt_index(fmt, insn, 0)) return 0;
            xx_buf_appendf(out, ", 0x%04X, %u, %u, %u", (unsigned)insn->operands[1].value, (unsigned)insn->operands[2].value, (unsigned)insn->operands[3].value,
                           (unsigned)insn->operands[4].value);
            return xx_buf_ok(out);
        case XLM_K_SXNAME: return fmt_index(fmt, insn, 0);
        case XLM_K_STR: {
            /* u"..." for a UTF-16 string (fHighByte) */
            const xxbyte_operand *op = &insn->operands[0];
            int utf16 = (op->flags & XXBYTE_XLM_OPERAND_FLAG_UTF16) != 0;
            if (utf16) xx_buf_append_char(out, 'u');
            put_string(out, insn->code + op->value, op->size, utf16, 1);
            return xx_buf_ok(out);
        }
        case XLM_K_MEM:
        case XLM_K_MEMFUNC: xx_buf_appendf(out, "%u", (unsigned)insn->operands[0].value); return xx_buf_ok(out);
        default: token_text(insn, kind, NULL, out); return xx_buf_ok(out);
    }
}

/* ---- formula text ---- */

typedef struct xlm_stack {
    xx_buf_t item[XLM_MAX_STACK];
    uint32_t depth;
    int bad;
} xlm_stack;

static xx_buf_t *push(xlm_stack *s)
{
    if (s->depth >= XLM_MAX_STACK) {
        s->bad = 1;
        return NULL;
    }
    xx_buf_init(&s->item[s->depth]);
    return &s->item[s->depth++];
}

/* Pops count items into one new item: prefix item0 sep item1 ... suffix. */
static void combine(xlm_stack *s, uint32_t count, const char *prefix, const char *sep, const char *suffix)
{
    xx_buf_t joined;
    uint32_t i, base;
    if (count == 0 && s->depth >= XLM_MAX_STACK) {
        /* no room for the new item */
        s->bad = 1;
        return;
    }
    xx_buf_init(&joined);
    xx_buf_append_str(&joined, prefix);
    if (count > s->depth) {
        /* missing operands print as "?" */
        uint32_t missing = count - s->depth;
        s->bad = 1;
        for (i = 0; i < missing; ++i) {
            if (i) xx_buf_append_str(&joined, sep);
            xx_buf_append_char(&joined, '?');
        }
        if (s->depth) xx_buf_append_str(&joined, sep);
        count = s->depth;
    }
    base = s->depth - count;
    for (i = 0; i < count; ++i) {
        xx_buf_t *it = &s->item[base + i];
        if (i) xx_buf_append_str(&joined, sep);
        if (it->size && joined.size + it->size < XLM_MAX_TEXT) xx_buf_append(&joined, it->data, it->size);
        xx_buf_free(it);
    }
    xx_buf_append_str(&joined, suffix);
    s->depth = base;
    s->item[s->depth++] = joined;
}

xxbyte_status xxbyte_xlm_formula_buf(const uint8_t *rgce, size_t size, const xxbyte_xlm_names *names, xx_buf_t *out)
{
    xlm_stack *s = (xlm_stack *)xx_mem_alloc(sizeof(xlm_stack));
    size_t pos = 0;
    uint32_t i;
    xxbyte_status status = XXBYTE_STATUS_OK;
    if (!s) return XXBYTE_STATUS_OUT_OF_MEMORY;
    s->depth = 0;
    s->bad = 0;
    while (pos < size) {
        xxbyte_instruction insn;
        int kind;
        memset(&insn, 0, sizeof(insn));
        insn.code = rgce + pos;
        status = xxbyte_xlm_decode_token(rgce + pos, size - pos, pos, &insn);
        if (status != XXBYTE_STATUS_OK) break;
        pos += insn.size;
        kind = xlm_kind_of(&insn);
        switch (kind) {
            case XLM_K_OPERATOR: {
                char sep[4];
                const char *t = xlm_bases[insn.opcode].text;
                memcpy(sep, t, strlen(t) + 1);
                combine(s, 2, "", sep, "");
                break;
            }
            case XLM_K_UNARY:
                if (insn.opcode == 0x14u) combine(s, 1, "", "", "%");
                else combine(s, 1, xlm_bases[insn.opcode].text, "", "");
                break;
            case XLM_K_PAREN: combine(s, 1, "(", "", ")"); break;
            case XLM_K_ATTR:
                if ((insn.opcode & 0xFFu) == 0x10u) combine(s, 1, "SUM(", "", ")");
                break;
            case XLM_K_MEM:
            case XLM_K_MEMFUNC: break;
            case XLM_K_FUNC:
            case XLM_K_FUNCVAR: {
                uint32_t number, argc, minp = 0, maxp = 0;
                int command = 0;
                xx_buf_t name;
                if (kind == XLM_K_FUNC) {
                    number = (uint32_t)insn.operands[0].value;
                    /* ptgFunc is for fixed-count functions; otherwise take the minimum */
                    if (xxbyte_xlm_function_params(number, &minp, &maxp)) argc = minp;
                    else {
                        argc = 0;
                        s->bad = 1;
                    }
                } else {
                    argc = (uint32_t)insn.operands[0].value;
                    number = (uint32_t)insn.operands[1].value;
                    command = insn.operands[1].kind == XXBYTE_XLM_INDEX_COMMAND;
                }
                xx_buf_init(&name);
                if (!command && number == XLM_FUNC_USER && argc >= 1 && s->depth >= argc) {
                    /* user-defined function: the first argument is its name */
                    xx_buf_t *first = &s->item[s->depth - argc];
                    if (first->size) xx_buf_append(&name, first->data, first->size);
                    xx_buf_free(first);
                    memmove(first, first + 1, sizeof(xx_buf_t) * (argc - 1u));
                    --s->depth;
                    --argc;
                } else {
                    put_function(&name, number, command);
                }
                xx_buf_append_char(&name, '(');
                combine(s, argc, name.data ? name.data : "?(", ",", ")");
                xx_buf_free(&name);
                break;
            }
            default: {
                xx_buf_t *it = push(s);
                if (!it) break;
                token_text(&insn, kind, names, it);
                break;
            }
        }
        if (s->bad && status == XXBYTE_STATUS_OK && s->depth >= XLM_MAX_STACK) break;
    }
    if (status == XXBYTE_STATUS_OK && (s->bad || s->depth != 1)) status = s->depth == 0 && size == 0 ? XXBYTE_STATUS_OK : XXBYTE_STATUS_INVALID_INSTRUCTION;
    for (i = 0; i < s->depth; ++i) {
        if (i) xx_buf_append_str(out, " ");
        if (s->item[i].size) xx_buf_append(out, s->item[i].data, s->item[i].size);
        xx_buf_free(&s->item[i]);
    }
    xx_mem_free(s);
    if (!xx_buf_ok(out)) return XXBYTE_STATUS_OUT_OF_MEMORY;
    return status;
}

/* ---- public API ---- */

const char *xxbyte_xlm_function_name(uint32_t number, int command)
{
    if (command) return number < XXBYTE_XLM_CETAB_COUNT ? xxbyte_xlm_cetab[number] : NULL;
    return number < XXBYTE_XLM_FTAB_COUNT ? xxbyte_xlm_ftab[number] : NULL;
}

static int ieq(const char *a, const char *b)
{
    for (; *a && *b; ++a, ++b) {
        char x = *a >= 'a' && *a <= 'z' ? (char)(*a - 32) : *a;
        char y = *b >= 'a' && *b <= 'z' ? (char)(*b - 32) : *b;
        if (x != y) return 0;
    }
    return *a == *b;
}

int32_t xxbyte_xlm_function_from_name(const char *name, int command)
{
    uint32_t i, n = command ? XXBYTE_XLM_CETAB_COUNT : XXBYTE_XLM_FTAB_COUNT;
    const char *const *t = command ? xxbyte_xlm_cetab : xxbyte_xlm_ftab;
    if (!name) return -1;
    for (i = 0; i < n; ++i)
        if (t[i] && ieq(t[i], name)) return (int32_t)i;
    return -1;
}

int xxbyte_xlm_function_params(uint32_t number, uint32_t *min_params, uint32_t *max_params)
{
    if (number >= XXBYTE_XLM_FTAB_COUNT || !xxbyte_xlm_ftab[number] || xxbyte_xlm_ftab_params[number][0] == 255u) return 0;
    if (min_params) *min_params = xxbyte_xlm_ftab_params[number][0];
    if (max_params) *max_params = xxbyte_xlm_ftab_params[number][1];
    return 1;
}

xxbyte_status xxbyte_xlm_choose_entry(const xxbyte_instruction *instruction, uint32_t index, uint32_t *offset)
{
    if (!instruction || !offset || instruction->family != XXBYTE_FAMILY_XLM || instruction->opcode != 0x1904u || !instruction->code ||
        index >= instruction->table_count)
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    *offset = rd16(instruction->code + instruction->table_offset + 2u * index);
    return XXBYTE_STATUS_OK;
}

xxbyte_status xxbyte_xlm_formula(uint32_t mode, const uint8_t *rgce, size_t size, uint32_t row, uint32_t col, const xxbyte_xlm_names *names, char *text,
                                 size_t capacity, size_t *length)
{
    xx_buf_t out;
    xxbyte_status status;
    (void)row;
    (void)col;
    if ((!rgce && size) || (!text && capacity)) return XXBYTE_STATUS_INVALID_ARGUMENT;
    if (mode != XXBYTE_XLM_MODE_BIFF8) return XXBYTE_STATUS_UNSUPPORTED_MODE;
    xx_buf_init(&out);
    status = xxbyte_xlm_formula_buf(rgce, size, names, &out);
    if (length) *length = out.size;
    if (capacity) {
        size_t n = out.size < capacity - 1 ? out.size : capacity - 1;
        if (n) memcpy(text, out.data, n);
        text[n] = 0;
    }
    xx_buf_free(&out);
    return status;
}

const char *xxbyte_xlm_mode_name(uint32_t mode)
{
    return mode == XXBYTE_XLM_MODE_BIFF8 ? "biff8" : NULL;
}

xxbyte_status xxbyte_xlm_mode_from_name(const char *name, uint32_t *mode)
{
    if (!name || !mode) return XXBYTE_STATUS_INVALID_ARGUMENT;
    if (ieq(name, "biff8") || ieq(name, "xlm")) {
        *mode = XXBYTE_XLM_MODE_BIFF8;
        return XXBYTE_STATUS_OK;
    }
    return XXBYTE_STATUS_UNSUPPORTED_MODE;
}

const xxbyte_family_ops xxbyte_xlm_ops = {
    XXBYTE_FAMILY_XLM, XXBYTE_XLM_MODE_DEFAULT, xlm_check_mode, xlm_decode, NULL, xlm_format_operands, NULL, xxbyte_xlm_list_file,
};

#endif
