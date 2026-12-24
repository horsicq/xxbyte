/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Director Lingo bytecode (Lscr handlers). One instruction per bytecode;
 * the opcode numbers, names and operand reads follow ProjectorRays
 * (github.com/ProjectorRays/ProjectorRays, MPL-2.0), which was read for
 * the facts and run as the oracle; no code was taken from it.
 */

#include "xxbyte_lingo_internal.h"

#if XXBYTE_USE_LINGO

#include <string.h>

/* ---- opcode table ---- */

static const char *const lingo_names[0x80] = {
    [0x01] = "ret",           [0x02] = "retfactory",      [0x03] = "pushzero",     [0x04] = "mul",          [0x05] = "add",
    [0x06] = "sub",           [0x07] = "div",             [0x08] = "mod",          [0x09] = "inv",          [0x0A] = "joinstr",
    [0x0B] = "joinpadstr",    [0x0C] = "lt",              [0x0D] = "lteq",         [0x0E] = "nteq",         [0x0F] = "eq",
    [0x10] = "gt",            [0x11] = "gteq",            [0x12] = "and",          [0x13] = "or",           [0x14] = "not",
    [0x15] = "containsstr",   [0x16] = "contains0str",    [0x17] = "getchunk",     [0x18] = "hilitechunk",  [0x19] = "ontospr",
    [0x1A] = "intospr",       [0x1B] = "getfield",        [0x1C] = "starttell",    [0x1D] = "endtell",      [0x1E] = "pushlist",
    [0x1F] = "pushproplist",  [0x21] = "swap",            [0x41] = "pushint8",     [0x42] = "pusharglistnoret",
    [0x43] = "pusharglist",   [0x44] = "pushcons",        [0x45] = "pushsymb",     [0x46] = "pushvarref",   [0x48] = "getglobal2",
    [0x49] = "getglobal",     [0x4A] = "getprop",         [0x4B] = "getparam",     [0x4C] = "getlocal",     [0x4E] = "setglobal2",
    [0x4F] = "setglobal",     [0x50] = "setprop",         [0x51] = "setparam",     [0x52] = "setlocal",     [0x53] = "jmp",
    [0x54] = "endrepeat",     [0x55] = "jmpifz",          [0x56] = "localcall",    [0x57] = "extcall",      [0x58] = "objcallv4",
    [0x59] = "put",           [0x5A] = "putchunk",        [0x5B] = "deletechunk",  [0x5C] = "get",          [0x5D] = "set",
    [0x5F] = "getmovieprop",  [0x60] = "setmovieprop",    [0x61] = "getobjprop",   [0x62] = "setobjprop",   [0x63] = "tellcall",
    [0x64] = "peek",          [0x65] = "pop",             [0x66] = "thebuiltin",   [0x67] = "objcall",      [0x6D] = "pushchunkvarref",
    [0x6E] = "pushint16",     [0x6F] = "pushint32",       [0x70] = "getchainedprop", [0x71] = "pushfloat32", [0x72] = "gettoplevelprop",
    [0x73] = "newobj",
};

/* "unkXX" for the opcodes without a name */
static const char lingo_unk[0x80][6] = {
#define U4(x) "unk" #x "0", "unk" #x "1", "unk" #x "2", "unk" #x "3", "unk" #x "4", "unk" #x "5", "unk" #x "6", "unk" #x "7", \
              "unk" #x "8", "unk" #x "9", "unk" #x "A", "unk" #x "B", "unk" #x "C", "unk" #x "D", "unk" #x "E", "unk" #x "F"
    U4(0), U4(1), U4(2), U4(3), U4(4), U4(5), U4(6), U4(7)
#undef U4
};

const char *xxbyte_lingo_opcode_name(uint32_t op)
{
    if (op >= 0x80u) return NULL;
    return lingo_names[op] ? lingo_names[op] : lingo_unk[op];
}

static int lower_eq(const char *a, const char *b)
{
    for (; *a && *b; ++a, ++b) {
        char x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
        if (x != y) return 0;
    }
    return !*a && !*b;
}

int32_t xxbyte_lingo_opcode_from_name(const char *name)
{
    uint32_t op;
    if (!name) return -1;
    for (op = 0; op < 0x80u; ++op)
        if (lower_eq(name, xxbyte_lingo_opcode_name(op))) return (int32_t)op;
    return -1;
}

/* ---- operand reads ---- */

static int op_signed(uint32_t op, uint32_t width)
{
    if (width == 4) return 1;
    if (width == 2) return op == XXBYTE_LINGO_PUSHINT8 || op == XXBYTE_LINGO_PUSHINT16;
    return width == 1 && op == XXBYTE_LINGO_PUSHINT8;
}

int xxbyte_lingo_operand_signed(uint32_t op, uint32_t width)
{
    return op >= 0x40u && op < 0x80u && (width == 1 || width == 2 || width == 4) && op_signed(op, width);
}

static int fits(uint32_t op, uint32_t width, int64_t v)
{
    if (width == 4) return v >= INT32_MIN && v <= INT32_MAX;
    if (op_signed(op, width)) return width == 1 ? v >= -128 && v <= 127 : v >= -32768 && v <= 32767;
    return v >= 0 && v <= (width == 1 ? 0xFF : 0xFFFF);
}

uint32_t xxbyte_lingo_default_width(uint32_t op, int64_t value)
{
    if (op < 0x40u || op >= 0x80u || (!fits(op, 4, value) && !fits(op, 2, value))) return 0;
    if (op == XXBYTE_LINGO_JMP || op == XXBYTE_LINGO_JMPIFZ) return fits(op, 2, value) ? 2 : 4;
    if (op == XXBYTE_LINGO_PUSHFLOAT32) return 4;
    if (op == 0x40u) return fits(op, 2, value) ? 2 : 4; /* the 1-byte form prints without its operand */
    if (fits(op, 1, value)) return 1;
    return fits(op, 2, value) ? 2 : 4;
}

static uint8_t operand_type(uint32_t op, uint8_t *kind)
{
    *kind = XXBYTE_INDEX_NONE;
    switch (op) {
        case XXBYTE_LINGO_JMP:
        case XXBYTE_LINGO_JMPIFZ:
        case XXBYTE_LINGO_ENDREPEAT: return XXBYTE_OPERAND_BRANCH;
        case XXBYTE_LINGO_PUSHFLOAT32: return XXBYTE_OPERAND_FLOAT;
        case XXBYTE_LINGO_PUSHCONS: *kind = XXBYTE_INDEX_CONSTANT; return XXBYTE_OPERAND_INDEX;
        case XXBYTE_LINGO_GETPARAM:
        case XXBYTE_LINGO_SETPARAM: *kind = XXBYTE_INDEX_ARGUMENT; return XXBYTE_OPERAND_INDEX;
        case XXBYTE_LINGO_GETLOCAL:
        case XXBYTE_LINGO_SETLOCAL: *kind = XXBYTE_INDEX_LOCAL; return XXBYTE_OPERAND_INDEX;
        case XXBYTE_LINGO_LOCALCALL: *kind = XXBYTE_INDEX_FUNCTION; return XXBYTE_OPERAND_INDEX;
        case XXBYTE_LINGO_PUSHSYMB:
        case XXBYTE_LINGO_PUSHVARREF:
        case XXBYTE_LINGO_GETGLOBAL2:
        case XXBYTE_LINGO_GETGLOBAL:
        case XXBYTE_LINGO_GETPROP:
        case XXBYTE_LINGO_SETGLOBAL2:
        case XXBYTE_LINGO_SETGLOBAL:
        case XXBYTE_LINGO_SETPROP:
        case XXBYTE_LINGO_EXTCALL:
        case XXBYTE_LINGO_TELLCALL:
        case XXBYTE_LINGO_GETMOVIEPROP:
        case XXBYTE_LINGO_SETMOVIEPROP:
        case XXBYTE_LINGO_GETOBJPROP:
        case XXBYTE_LINGO_SETOBJPROP:
        case XXBYTE_LINGO_THEBUILTIN:
        case XXBYTE_LINGO_OBJCALL:
        case XXBYTE_LINGO_GETCHAINEDPROP:
        case XXBYTE_LINGO_GETTOPLEVELPROP:
        case XXBYTE_LINGO_NEWOBJ: *kind = XXBYTE_LINGO_INDEX_NAME; return XXBYTE_OPERAND_INDEX;
        default: return XXBYTE_OPERAND_IMMEDIATE;
    }
}

static uint32_t op_group(uint32_t op)
{
    switch (op) {
        case XXBYTE_LINGO_RET:
        case XXBYTE_LINGO_RETFACTORY: return XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP;
        case XXBYTE_LINGO_JMP:
        case XXBYTE_LINGO_ENDREPEAT: return XXBYTE_GROUP_JUMP | XXBYTE_GROUP_STOP;
        case XXBYTE_LINGO_JMPIFZ: return XXBYTE_GROUP_CONDITIONAL;
        case XXBYTE_LINGO_LOCALCALL:
        case XXBYTE_LINGO_EXTCALL:
        case XXBYTE_LINGO_OBJCALL:
        case XXBYTE_LINGO_OBJCALLV4:
        case XXBYTE_LINGO_TELLCALL: return XXBYTE_GROUP_CALL;
        default: return XXBYTE_GROUP_NONE;
    }
}

xxbyte_status xxbyte_lingo_decode_one(const uint8_t *code, size_t size, uint64_t address, xxbyte_instruction *insn)
{
    uint32_t raw, op, width;
    int64_t obj;
    xxbyte_operand *o;
    if (!size) return XXBYTE_STATUS_END_OF_INPUT;
    raw = code[0];
    op = raw >= 0x40u ? 0x40u + raw % 0x40u : raw;
    width = raw >= 0xC0u ? 4u : raw >= 0x80u ? 2u : raw >= 0x40u ? 1u : 0u;
    if (size < 1u + width) return XXBYTE_STATUS_TRUNCATED;
    insn->size = 1u + width;
    insn->opcode = raw;
    insn->id = XXBYTE_LINGO_ID(op);
    insn->mnemonic = xxbyte_lingo_opcode_name(op);
    insn->group = op_group(op);
    insn->operand_count = 0;
    if (!width) return XXBYTE_STATUS_OK;
    if (width == 4) obj = (int32_t)(((uint32_t)code[1] << 24) | ((uint32_t)code[2] << 16) | ((uint32_t)code[3] << 8) | code[4]);
    else if (width == 2) obj = op_signed(op, 2) ? (int64_t)(int16_t)(((uint32_t)code[1] << 8) | code[2]) : (int64_t)(((uint32_t)code[1] << 8) | code[2]);
    else obj = op_signed(op, 1) ? (int64_t)(int8_t)code[1] : (int64_t)code[1];
    o = &insn->operands[0];
    insn->operand_count = 1;
    o->type = operand_type(op, &o->kind);
    o->size = width;
    o->extra = width;
    o->flags = op_signed(op, width) ? XXBYTE_OPERAND_FLAG_SIGNED : 0;
    if (o->type == XXBYTE_OPERAND_BRANCH) {
        o->flags = 0;
        /* wraps (uint64_t), like the other families' branch targets */
        o->value = (int64_t)(op == XXBYTE_LINGO_ENDREPEAT ? address - (uint64_t)obj : address + (uint64_t)obj);
    } else if (o->type == XXBYTE_OPERAND_FLOAT) {
        o->flags = 0;
        o->size = 4;
        o->value = (int64_t)(uint32_t)obj;
    } else {
        o->value = obj;
    }
    return XXBYTE_STATUS_OK;
}

/* The operand as encoded (obj), from the decoded operand. */
static int64_t raw_operand(const xxbyte_instruction *insn)
{
    const xxbyte_operand *o = &insn->operands[0];
    uint32_t op = insn->id - 0x100u;
    if (o->type == XXBYTE_OPERAND_BRANCH)
        return (int64_t)(op == XXBYTE_LINGO_ENDREPEAT ? insn->address - (uint64_t)o->value : (uint64_t)o->value - insn->address);
    if (o->type == XXBYTE_OPERAND_FLOAT && o->extra != 4) return (int64_t)(uint32_t)o->value;
    if (o->type == XXBYTE_OPERAND_FLOAT) return (int32_t)(uint32_t)o->value;
    return o->value;
}

/* ---- float text: ProjectorRays' floatToString (std::fixed with the
 * fewest decimals, 1 to 17, that read back as the same double), computed
 * exactly with decimal digits ---- */

#define LG_INT 41
#define LG_FRAC 224
#define LG_N (LG_INT + LG_FRAC)

typedef struct lg_dec {
    uint8_t d[LG_N]; /* d[0] most significant; d[LG_INT] the first decimal */
} lg_dec;

static void dec_set(lg_dec *a, uint32_t v)
{
    int i = LG_INT - 1;
    memset(a, 0, sizeof(*a));
    while (v) {
        a->d[i--] = (uint8_t)(v % 10u);
        v /= 10u;
    }
}

static void dec_mul2(lg_dec *a)
{
    int i, c = 0;
    for (i = LG_N - 1; i >= 0; --i) {
        int t = a->d[i] * 2 + c;
        a->d[i] = (uint8_t)(t % 10);
        c = t / 10;
    }
}

static void dec_div2(lg_dec *a)
{
    int i, r = 0;
    for (i = 0; i < LG_N; ++i) {
        int t = r * 10 + a->d[i];
        a->d[i] = (uint8_t)(t / 2);
        r = t % 2;
    }
}

static void dec_pow2(lg_dec *a, int e)
{
    dec_set(a, 1);
    for (; e > 0; --e) dec_mul2(a);
    for (; e < 0; ++e) dec_div2(a);
}

/* a -= b, a >= b */
static void dec_sub(lg_dec *a, const lg_dec *b)
{
    int i, borrow = 0;
    for (i = LG_N - 1; i >= 0; --i) {
        int t = a->d[i] - b->d[i] - borrow;
        borrow = t < 0;
        a->d[i] = (uint8_t)(t < 0 ? t + 10 : t);
    }
}

/* x rounded to p decimals, ties to even (printf on an exact value) */
static void dec_round(lg_dec *r, const lg_dec *x, int p)
{
    int k = LG_INT + p, i, up = 0;
    *r = *x;
    if (r->d[k] > 5) up = 1;
    else if (r->d[k] == 5) {
        for (i = k + 1; i < LG_N && !r->d[i]; ++i) {
        }
        up = i < LG_N ? 1 : (r->d[k - 1] & 1);
    }
    memset(r->d + k, 0, (size_t)(LG_N - k));
    for (i = k - 1; up && i >= 0; --i) {
        if (r->d[i] == 9) r->d[i] = 0;
        else {
            r->d[i]++;
            up = 0;
        }
    }
}

static void dec_text(xx_buf_t *out, int negative, const lg_dec *a, int p)
{
    int i = 0;
    if (negative) xx_buf_append_char(out, '-');
    while (i < LG_INT - 1 && !a->d[i]) ++i;
    for (; i < LG_INT; ++i) xx_buf_append_char(out, (char)('0' + a->d[i]));
    xx_buf_append_char(out, '.');
    for (i = 0; i < p; ++i) xx_buf_append_char(out, (char)('0' + a->d[LG_INT + i]));
}

static int bit_length(uint32_t v)
{
    int n = 0;
    while (v) {
        ++n;
        v >>= 1;
    }
    return n;
}

/* Appends the float text; returns 1 when it reads back as the value
 * (always for exact). */
static int float_text(xx_buf_t *out, uint32_t bits, int exact)
{
    int negative = (bits >> 31) != 0, e8 = (int)((bits >> 23) & 0xFFu), p, e, e2, pow2;
    uint32_t mant = bits & 0x7FFFFFu, m;
    lg_dec x, r, up, down, diff;
    if (e8 == 0xFF) {
        if (!mant) return xx_buf_append_str(out, negative ? "-inf" : "inf"), 1;
        if (!exact || (bits & 0x7FFFFFFFu) == 0x7FC00000u) return xx_buf_append_str(out, negative ? "-nan" : "nan"), 1;
        return xx_buf_appendf(out, "0x%08X", (unsigned)bits), 1;
    }
    if (e8 == 0 && mant == 0) return xx_buf_append_str(out, negative ? "-0.0" : "0.0"), 1;
    m = e8 ? mant | 0x800000u : mant;
    e = e8 ? e8 - 150 : -149;
    e2 = e8 ? e8 - 127 : bit_length(mant) - 1 - 149;
    pow2 = (m & (m - 1u)) == 0;
    dec_set(&x, m);
    if (e > 0) {
        int i;
        for (i = 0; i < e; ++i) dec_mul2(&x);
    } else {
        int i;
        for (i = 0; i < -e; ++i) dec_div2(&x);
    }
    /* the double nearest a text is x when it is within half the gap to
     * the neighbouring doubles (ties go to x: its significand is even) */
    dec_pow2(&up, e2 - 53);
    dec_pow2(&down, pow2 ? e2 - 54 : e2 - 53);
    for (p = 1; p <= 17; ++p) {
        int c;
        dec_round(&r, &x, p);
        c = memcmp(r.d, x.d, LG_N);
        if (c >= 0) {
            diff = r;
            dec_sub(&diff, &x);
            if (memcmp(diff.d, up.d, LG_N) > 0) continue;
        } else {
            diff = x;
            dec_sub(&diff, &r);
            if (memcmp(diff.d, down.d, LG_N) > 0) continue;
        }
        dec_text(out, negative, &r, p);
        return 1;
    }
    if (exact) {
        xxbyte_fmt fmt;
        float f;
        memcpy(&f, &bits, sizeof(f));
        fmt.out = out;
        fmt.flags = 0;
        fmt.resolver = NULL;
        fmt.context = NULL;
        xxbyte_fmt_float(&fmt, f);
        return 1;
    }
    /* nothing reads back: the 17-decimal text without its trailing zeros */
    dec_round(&r, &x, 17);
    for (p = 17; p > 1 && !r.d[LG_INT + p - 1]; --p) {
    }
    dec_text(out, negative, &r, p);
    return 0;
}

size_t xxbyte_lingo_float_text(uint32_t bits, int exact, char *buffer, size_t buffer_size)
{
    xx_buf_t text;
    size_t length = 0;
    if (buffer && buffer_size) buffer[0] = 0;
    if (!buffer && buffer_size) return 0;
    xx_buf_init(&text);
    float_text(&text, bits, exact);
    if (xx_buf_ok(&text)) {
        length = text.size;
        if (buffer_size) {
            size_t copy = length < buffer_size ? length : buffer_size - 1;
            memcpy(buffer, text.data, copy);
            buffer[copy] = 0;
        }
    }
    xx_buf_free(&text);
    return length;
}

/* ---- text ---- */

static int lingo_operands(const xxbyte_instruction *insn, int exact, const xxbyte_fmt *fmt, xx_buf_t *out)
{
    const xxbyte_operand *o = &insn->operands[0];
    uint32_t op = insn->id - 0x100u, width;
    int64_t obj;
    if (!insn->operand_count) return 1;
    obj = raw_operand(insn);
    width = (uint32_t)o->extra;
    if (exact && xxbyte_lingo_default_width(op, obj) != width) xx_buf_appendf(out, ".%u", (unsigned)width);
    if (!exact && insn->opcode == 0x40u) return 1; /* ProjectorRays prints no operand for that byte */
    xx_buf_append_char(out, ' ');
    if (fmt && (o->type == XXBYTE_OPERAND_INDEX || o->type == XXBYTE_OPERAND_BRANCH)) {
        xxbyte_fmt f = *fmt;
        int r;
        f.out = out;
        r = xxbyte_fmt_resolve(&f, insn, 0);
        if (r < 0) return 0;
        if (r > 0) return 1;
    }
    switch (o->type) {
        case XXBYTE_OPERAND_BRANCH:
            if (exact) xx_buf_appendf(out, "[%3lld]", (long long)o->value);
            else xx_buf_appendf(out, "[%3d]", (int)(int32_t)(uint32_t)(uint64_t)o->value);
            break;
        case XXBYTE_OPERAND_FLOAT: float_text(out, (uint32_t)o->value, exact); break;
        default: xx_buf_appendf(out, "%lld", (long long)o->value); break;
    }
    return xx_buf_ok(out);
}

int xxbyte_lingo_text(const xxbyte_instruction *insn, int exact, xx_buf_t *out)
{
    xx_buf_append_str(out, insn->mnemonic);
    return lingo_operands(insn, exact, NULL, out);
}

static int lingo_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    return lingo_operands(insn, (fmt->flags & XXBYTE_FORMAT_EXACT) != 0, fmt, fmt->out);
}

/* ---- modes ---- */

static const struct {
    uint32_t mode;
    const char *name, *alias;
} lingo_modes[] = {
    {200, "200", "d2"},    {300, "300", "d3"},    {310, "310", "d3.1"},    {400, "400", "d4"},   {404, "404", "d4.0.4"},
    {500, "500", "d5"},    {600, "600", "d6"},    {700, "700", "d7"},      {800, "800", "d8"},   {850, "850", "d8.5"},
    {1000, "1000", "d10"}, {1100, "1100", "d11"}, {1150, "1150", "d11.5"}, {1200, "1200", "d12"},
};

int xxbyte_lingo_mode_valid(uint32_t mode)
{
    size_t i;
    for (i = 0; i < sizeof(lingo_modes) / sizeof(lingo_modes[0]); ++i)
        if (lingo_modes[i].mode == mode) return 1;
    return 0;
}

const char *xxbyte_lingo_mode_name(uint32_t mode)
{
    size_t i;
    for (i = 0; i < sizeof(lingo_modes) / sizeof(lingo_modes[0]); ++i)
        if (lingo_modes[i].mode == mode) return lingo_modes[i].name;
    return NULL;
}

xxbyte_status xxbyte_lingo_mode_from_name(const char *name, uint32_t *mode)
{
    size_t i;
    if (!name || !mode) return XXBYTE_STATUS_INVALID_ARGUMENT;
    for (i = 0; i < sizeof(lingo_modes) / sizeof(lingo_modes[0]); ++i) {
        if (lower_eq(name, lingo_modes[i].name) || lower_eq(name, lingo_modes[i].alias)) {
            *mode = lingo_modes[i].mode;
            return XXBYTE_STATUS_OK;
        }
    }
    return XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static xxbyte_status lingo_check_mode(uint32_t mode)
{
    return xxbyte_lingo_mode_valid(mode) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static xxbyte_status lingo_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    (void)mode;
    (void)context;
    return xxbyte_lingo_decode_one(code, code_size, address, insn);
}

const xxbyte_family_ops xxbyte_lingo_ops = {
    XXBYTE_FAMILY_LINGO, XXBYTE_LINGO_MODE_DEFAULT, lingo_check_mode, lingo_decode, NULL, lingo_format_operands, NULL, xxbyte_lingo_list_file,
};

#endif
