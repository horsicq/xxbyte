/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Python pickle opcodes, protocols 0-5. The opcode set, the argument kinds
 * and the protocol numbers are those of pickletools (CPython 3.14); the
 * argument readers follow what genops accepts: int() and float() of the
 * text lines, codecs.escape_decode for STRING and the GLOBAL/INST/PERSID
 * lines, raw-unicode-escape for UNICODE and UTF-8 with surrogatepass for
 * BINUNICODE.
 */

#include "xxbyte_pickle_internal.h"

#include <xxfclib/memory/xx_memory.h>
#include <xxfclib/rt/xx_rt.h>

#if XXBYTE_USE_PICKLE

#define A(x) XXBYTE_PICKLE_ARG_##x
#define G_CALL XXBYTE_GROUP_CALL
#define G_STOP (XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP)

const xxbyte_pickle_opinfo xxbyte_pickle_ops_table[256] = {
    ['('] = {"MARK", A(NONE), 0, 0},
    [')'] = {"EMPTY_TUPLE", A(NONE), 1, 0},
    ['.'] = {"STOP", A(NONE), 0, G_STOP},
    ['0'] = {"POP", A(NONE), 0, 0},
    ['1'] = {"POP_MARK", A(NONE), 1, 0},
    ['2'] = {"DUP", A(NONE), 0, 0},
    ['B'] = {"BINBYTES", A(BYTES4), 3, 0},
    ['C'] = {"SHORT_BINBYTES", A(BYTES1), 3, 0},
    ['F'] = {"FLOAT", A(FLOATNL), 0, 0},
    ['G'] = {"BINFLOAT", A(FLOAT8), 1, 0},
    ['I'] = {"INT", A(DECIMALNL_SHORT), 0, 0},
    ['J'] = {"BININT", A(INT4), 1, 0},
    ['K'] = {"BININT1", A(UINT1), 1, 0},
    ['L'] = {"LONG", A(DECIMALNL_LONG), 0, 0},
    ['M'] = {"BININT2", A(UINT2), 1, 0},
    ['N'] = {"NONE", A(NONE), 0, 0},
    ['P'] = {"PERSID", A(STRINGNL_NOESCAPE), 0, G_CALL},
    ['Q'] = {"BINPERSID", A(NONE), 1, G_CALL},
    ['R'] = {"REDUCE", A(NONE), 0, G_CALL},
    ['S'] = {"STRING", A(STRINGNL), 0, 0},
    ['T'] = {"BINSTRING", A(STRING4), 1, 0},
    ['U'] = {"SHORT_BINSTRING", A(STRING1), 1, 0},
    ['V'] = {"UNICODE", A(UNICODESTRINGNL), 0, 0},
    ['X'] = {"BINUNICODE", A(UNICODESTRING4), 1, 0},
    [']'] = {"EMPTY_LIST", A(NONE), 1, 0},
    ['a'] = {"APPEND", A(NONE), 0, 0},
    ['b'] = {"BUILD", A(NONE), 0, G_CALL},
    ['c'] = {"GLOBAL", A(STRINGNL_NOESCAPE_PAIR), 0, G_CALL},
    ['d'] = {"DICT", A(NONE), 0, 0},
    ['e'] = {"APPENDS", A(NONE), 1, 0},
    ['g'] = {"GET", A(DECIMALNL_SHORT), 0, 0},
    ['h'] = {"BINGET", A(UINT1), 1, 0},
    ['i'] = {"INST", A(STRINGNL_NOESCAPE_PAIR), 0, G_CALL},
    ['j'] = {"LONG_BINGET", A(UINT4), 1, 0},
    ['l'] = {"LIST", A(NONE), 0, 0},
    ['o'] = {"OBJ", A(NONE), 1, G_CALL},
    ['p'] = {"PUT", A(DECIMALNL_SHORT), 0, 0},
    ['q'] = {"BINPUT", A(UINT1), 1, 0},
    ['r'] = {"LONG_BINPUT", A(UINT4), 1, 0},
    ['s'] = {"SETITEM", A(NONE), 0, 0},
    ['t'] = {"TUPLE", A(NONE), 0, 0},
    ['u'] = {"SETITEMS", A(NONE), 1, 0},
    ['}'] = {"EMPTY_DICT", A(NONE), 1, 0},
    [0x80] = {"PROTO", A(UINT1), 2, 0},
    [0x81] = {"NEWOBJ", A(NONE), 2, G_CALL},
    [0x82] = {"EXT1", A(UINT1), 2, G_CALL},
    [0x83] = {"EXT2", A(UINT2), 2, G_CALL},
    [0x84] = {"EXT4", A(INT4), 2, G_CALL},
    [0x85] = {"TUPLE1", A(NONE), 2, 0},
    [0x86] = {"TUPLE2", A(NONE), 2, 0},
    [0x87] = {"TUPLE3", A(NONE), 2, 0},
    [0x88] = {"NEWTRUE", A(NONE), 2, 0},
    [0x89] = {"NEWFALSE", A(NONE), 2, 0},
    [0x8A] = {"LONG1", A(LONG1), 2, 0},
    [0x8B] = {"LONG4", A(LONG4), 2, 0},
    [0x8C] = {"SHORT_BINUNICODE", A(UNICODESTRING1), 4, 0},
    [0x8D] = {"BINUNICODE8", A(UNICODESTRING8), 4, 0},
    [0x8E] = {"BINBYTES8", A(BYTES8), 4, 0},
    [0x8F] = {"EMPTY_SET", A(NONE), 4, 0},
    [0x90] = {"ADDITEMS", A(NONE), 4, 0},
    [0x91] = {"FROZENSET", A(NONE), 4, 0},
    [0x92] = {"NEWOBJ_EX", A(NONE), 4, G_CALL},
    [0x93] = {"STACK_GLOBAL", A(NONE), 4, G_CALL},
    [0x94] = {"MEMOIZE", A(NONE), 4, 0},
    [0x95] = {"FRAME", A(UINT8), 4, 0},
    [0x96] = {"BYTEARRAY8", A(BYTEARRAY8), 5, 0},
    [0x97] = {"NEXT_BUFFER", A(NONE), 5, 0},
    [0x98] = {"READONLY_BUFFER", A(NONE), 5, 0},
};

#undef A

/* ------------------------------------------------------------------------ */
/* Output that either appends or compares against expected bytes. */

typedef struct pk_sink {
    xx_buf_t *out;
    const uint8_t *cmp;
    size_t cmp_size;
    size_t pos;
    int differ;
} pk_sink;

static void sink_put(pk_sink *s, char c)
{
    if (s->out != NULL) {
        xx_buf_append_char(s->out, c);
        return;
    }
    if (s->pos >= s->cmp_size || s->cmp[s->pos] != (uint8_t)c) s->differ = 1;
    ++s->pos;
}

static void sink_str(pk_sink *s, const char *t)
{
    while (*t) sink_put(s, *t++);
}

static void sink_hex(pk_sink *s, uint32_t v, int digits)
{
    static const char hex[] = "0123456789abcdef";
    while (digits-- > 0) sink_put(s, hex[(v >> (4 * digits)) & 15u]);
}

static int sink_same(const pk_sink *s)
{
    return !s->differ && s->pos == s->cmp_size;
}

static void sink_compare(pk_sink *s, const uint8_t *p, size_t n)
{
    memset(s, 0, sizeof(*s));
    s->cmp = p;
    s->cmp_size = n;
}

/* ------------------------------------------------------------------------ */
/* Byte sources: plain, or Python bytes escapes (codecs.escape_decode). */

typedef struct pk_bytes {
    const uint8_t *p;
    size_t n, i;
    int escaped;
    int pending; /* a byte to deliver next, or -1 */
} pk_bytes;

static void bytes_init(pk_bytes *b, const uint8_t *p, size_t n, int escaped)
{
    b->p = p;
    b->n = n;
    b->i = 0;
    b->escaped = escaped;
    b->pending = -1;
}

static int is_hex(uint8_t c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

static uint32_t hex_value(uint8_t c)
{
    if (c <= '9') return (uint32_t)(c - '0');
    if (c >= 'a') return (uint32_t)(c - 'a' + 10);
    return (uint32_t)(c - 'A' + 10);
}

/* 1: *out is the next byte; 0: end; -1: invalid escape. */
static int bytes_next(pk_bytes *b, uint32_t *out)
{
    uint8_t c;
    if (b->pending >= 0) {
        *out = (uint32_t)b->pending;
        b->pending = -1;
        return 1;
    }
    for (;;) {
        if (b->i >= b->n) return 0;
        c = b->p[b->i++];
        if (!b->escaped || c != '\\') {
            *out = c;
            return 1;
        }
        if (b->i >= b->n) return -1; /* Trailing \ in string */
        c = b->p[b->i++];
        switch (c) {
            case '\n': continue;
            case '\\':
            case '\'':
            case '"': *out = c; return 1;
            case 'b': *out = 8; return 1;
            case 'f': *out = 12; return 1;
            case 't': *out = 9; return 1;
            case 'n': *out = 10; return 1;
            case 'r': *out = 13; return 1;
            case 'v': *out = 11; return 1;
            case 'a': *out = 7; return 1;
            case 'x':
                if (b->i + 2 > b->n || !is_hex(b->p[b->i]) || !is_hex(b->p[b->i + 1])) return -1;
                *out = hex_value(b->p[b->i]) * 16u + hex_value(b->p[b->i + 1]);
                b->i += 2;
                return 1;
            default:
                if (c >= '0' && c <= '7') {
                    uint32_t v = (uint32_t)(c - '0');
                    if (b->i < b->n && b->p[b->i] >= '0' && b->p[b->i] <= '7') {
                        v = v * 8u + (uint32_t)(b->p[b->i++] - '0');
                        if (b->i < b->n && b->p[b->i] >= '0' && b->p[b->i] <= '7') v = v * 8u + (uint32_t)(b->p[b->i++] - '0');
                    }
                    *out = v & 0xFFu; /* > 0o377: a DeprecationWarning, the low byte */
                    return 1;
                }
                b->pending = c; /* unknown escape: kept as written */
                *out = '\\';
                return 1;
        }
    }
}

/* ------------------------------------------------------------------------ */
/* Text: code points of a string operand. */

typedef struct pk_text {
    unsigned kind;
    pk_bytes src;
    uint32_t pending; /* raw-unicode-escape: a character after a backslash */
    int has_pending;
} pk_text;

static void text_init(pk_text *t, unsigned kind, const uint8_t *p, size_t n)
{
    t->kind = kind;
    bytes_init(&t->src, p, n, kind == XXBYTE_PICKLE_TEXT_STRINGNL || kind == XXBYTE_PICKLE_TEXT_NAME);
    t->pending = 0;
    t->has_pending = 0;
}

/* UTF-8 from the byte source; surrogates allowed when lax. */
static int utf8_next(pk_bytes *src, int lax, uint32_t *cp)
{
    uint32_t b0, b, c;
    int r = bytes_next(src, &b0), need, i;
    uint32_t lo = 0x80, hi = 0xBF;
    if (r <= 0) return r;
    if (b0 < 0x80) {
        *cp = b0;
        return 1;
    }
    if (b0 >= 0xC2 && b0 <= 0xDF) {
        need = 1;
        c = b0 & 0x1F;
    } else if (b0 >= 0xE0 && b0 <= 0xEF) {
        need = 2;
        c = b0 & 0x0F;
        if (b0 == 0xE0) lo = 0xA0;
        if (b0 == 0xED && !lax) hi = 0x9F;
    } else if (b0 >= 0xF0 && b0 <= 0xF4) {
        need = 3;
        c = b0 & 0x07;
        if (b0 == 0xF0) lo = 0x90;
        if (b0 == 0xF4) hi = 0x8F;
    } else {
        return -1;
    }
    for (i = 0; i < need; ++i) {
        if (bytes_next(src, &b) <= 0) return -1;
        if (b < lo || b > hi) return -1;
        lo = 0x80;
        hi = 0xBF;
        c = (c << 6) | (b & 0x3F);
    }
    *cp = c;
    return 1;
}

/* 1: *cp; 0: end; -1: invalid. */
static int text_next(pk_text *t, uint32_t *cp)
{
    switch (t->kind) {
        case XXBYTE_PICKLE_TEXT_NAME: return utf8_next(&t->src, 0, cp);
        case XXBYTE_PICKLE_TEXT_UTF8: return utf8_next(&t->src, 1, cp);
        case XXBYTE_PICKLE_TEXT_RAW_UNICODE: {
            pk_bytes *s = &t->src;
            uint8_t c;
            int count;
            uint32_t v = 0;
            if (t->has_pending) {
                t->has_pending = 0;
                *cp = t->pending;
                return 1;
            }
            if (s->i >= s->n) return 0;
            c = s->p[s->i++];
            if (c != '\\' || s->i >= s->n) {
                *cp = c;
                return 1;
            }
            c = s->p[s->i];
            if (c != 'u' && c != 'U') {
                /* the backslash, then the next character as it is */
                ++s->i;
                t->pending = c;
                t->has_pending = 1;
                *cp = '\\';
                return 1;
            }
            ++s->i;
            count = c == 'u' ? 4 : 8;
            while (count--) {
                if (s->i >= s->n || !is_hex(s->p[s->i])) return -1;
                v = (v << 4) | hex_value(s->p[s->i++]);
            }
            if (v > 0x10FFFFu) return -1;
            *cp = v;
            return 1;
        }
        default: return bytes_next(&t->src, cp);
    }
}

static int text_valid(unsigned kind, const uint8_t *p, size_t n)
{
    pk_text t;
    uint32_t cp;
    int r;
    text_init(&t, kind, p, n);
    while ((r = text_next(&t, &cp)) > 0) {
    }
    return r == 0;
}

static int is_bytes_kind(unsigned kind)
{
    return kind == XXBYTE_PICKLE_TEXT_BINARY || kind == XXBYTE_PICKLE_TEXT_RAW;
}

/* Decimal text of v in buf[24]; returns the start. */
static const char *put_u64(char *buf, uint64_t v)
{
    char *p = buf + 23;
    *p = 0;
    do {
        *--p = (char)('0' + v % 10u);
        v /= 10u;
    } while (v);
    return p;
}

/* Python ascii() of a str, or repr() of bytes. limit: see put_operands. */
static void put_literal(pk_sink *s, unsigned kind, const uint8_t *p, size_t n, size_t limit)
{
    pk_text t;
    uint32_t cp;
    int squote = 0, dquote = 0, bytes = is_bytes_kind(kind);
    char quote;
    size_t shown = 0, cut = (limit != 0 && n > limit) ? 64u : (size_t)-1;
    text_init(&t, kind, p, n);
    while (text_next(&t, &cp) > 0 && shown < cut) {
        if (cp == '\'') squote = 1;
        else if (cp == '"') dquote = 1;
        ++shown;
    }
    quote = (squote && !dquote) ? '"' : '\'';
    if (bytes) sink_put(s, 'b');
    sink_put(s, quote);
    shown = 0;
    text_init(&t, kind, p, n);
    while (shown < cut && text_next(&t, &cp) > 0) {
        ++shown;
        if (cp == (uint32_t)quote || cp == '\\') {
            sink_put(s, '\\');
            sink_put(s, (char)cp);
        } else if (cp == '\t') sink_str(s, "\\t");
        else if (cp == '\n') sink_str(s, "\\n");
        else if (cp == '\r') sink_str(s, "\\r");
        else if (cp < 0x20 || (cp >= 0x7F && cp <= 0xFF)) {
            sink_str(s, "\\x");
            sink_hex(s, cp, 2);
        } else if (cp < 0x7F) sink_put(s, (char)cp);
        else if (cp <= 0xFFFF) {
            sink_str(s, "\\u");
            sink_hex(s, cp, 4);
        } else {
            sink_str(s, "\\U");
            sink_hex(s, cp, 8);
        }
    }
    sink_put(s, quote);
    if (shown == cut) {
        char tail[24];
        sink_str(s, "...(");
        sink_str(s, put_u64(tail, n));
        sink_str(s, " bytes)");
    }
}

int xxbyte_pickle_put_literal(xx_buf_t *out, unsigned kind, const uint8_t *p, size_t n, size_t limit)
{
    pk_sink s;
    memset(&s, 0, sizeof(s));
    s.out = out;
    put_literal(&s, kind, p, n, limit);
    return xx_buf_ok(out);
}

static void put_utf8(pk_sink *s, uint32_t c)
{
    if (c < 0x80) sink_put(s, (char)c);
    else if (c < 0x800) {
        sink_put(s, (char)(0xC0 | (c >> 6)));
        sink_put(s, (char)(0x80 | (c & 0x3F)));
    } else if (c < 0x10000) {
        sink_put(s, (char)(0xE0 | (c >> 12)));
        sink_put(s, (char)(0x80 | ((c >> 6) & 0x3F)));
        sink_put(s, (char)(0x80 | (c & 0x3F)));
    } else {
        sink_put(s, (char)(0xF0 | (c >> 18)));
        sink_put(s, (char)(0x80 | ((c >> 12) & 0x3F)));
        sink_put(s, (char)(0x80 | ((c >> 6) & 0x3F)));
        sink_put(s, (char)(0x80 | (c & 0x3F)));
    }
}

int xxbyte_pickle_text_utf8(xx_buf_t *out, unsigned kind, const uint8_t *p, size_t n)
{
    pk_sink s;
    pk_text t;
    uint32_t cp;
    int r;
    memset(&s, 0, sizeof(s));
    s.out = out;
    text_init(&t, kind, p, n);
    while ((r = text_next(&t, &cp)) > 0) {
        if (is_bytes_kind(kind)) sink_put(&s, (char)cp);
        else put_utf8(&s, cp);
    }
    return r == 0 && xx_buf_ok(out);
}

/* ------------------------------------------------------------------------ */
/* int() of a line (base 10) */

static int py_space(uint8_t c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == 0x0B || c == 0x0C;
}

typedef struct pk_decimal {
    int negative;
    size_t digits; /* significant digits, without leading zeros */
} pk_decimal;

/* Validates as int(bytes) does and writes the normalized decimal to s (may be NULL). */
static int decimal_parse(const uint8_t *p, size_t n, pk_decimal *d, pk_sink *s)
{
    size_t i = 0, end = n, count = 0, start;
    int negative = 0, prev_digit = 0, any = 0;
    while (i < end && py_space(p[i])) ++i;
    while (end > i && py_space(p[end - 1])) --end;
    if (i < end && (p[i] == '+' || p[i] == '-')) negative = p[i++] == '-';
    if (i >= end || !(p[i] >= '0' && p[i] <= '9')) return 0;
    start = i;
    for (; i < end; ++i) {
        if (p[i] >= '0' && p[i] <= '9') {
            ++count;
            prev_digit = 1;
        } else if (p[i] == '_' && prev_digit && i + 1 < end && p[i + 1] >= '0' && p[i + 1] <= '9') {
            prev_digit = 0;
        } else {
            return 0;
        }
    }
    if (count > XXBYTE_PICKLE_MAX_STR_DIGITS) return 0;
    /* significant digits */
    d->digits = 0;
    for (i = start; i < end; ++i) {
        if (p[i] == '_') continue;
        if (!any && p[i] == '0') continue;
        any = 1;
        ++d->digits;
    }
    d->negative = negative && any;
    if (s != NULL) {
        if (d->negative) sink_put(s, '-');
        if (!any) sink_put(s, '0');
        any = 0;
        for (i = start; i < end; ++i) {
            if (p[i] == '_') continue;
            if (!any && p[i] == '0') continue;
            any = 1;
            sink_put(s, (char)p[i]);
        }
    }
    return 1;
}

/* The value of a valid line when it fits 64 bits. */
static int decimal_value(const uint8_t *p, size_t n, const pk_decimal *d, int64_t *value)
{
    uint64_t v = 0;
    size_t i;
    int any = 0;
    if (d->digits > 19) return 0;
    for (i = 0; i < n; ++i) {
        if (p[i] >= '0' && p[i] <= '9') {
            uint32_t digit = (uint32_t)(p[i] - '0');
            if (!any && digit == 0) continue;
            any = 1;
            if (v > (UINT64_MAX - digit) / 10u) return 0;
            v = v * 10u + digit;
        }
    }
    if (d->negative) {
        if (v > (uint64_t)INT64_MAX + 1u) return 0;
        *value = (int64_t)(0 - v);
    } else {
        if (v > (uint64_t)INT64_MAX) return 0;
        *value = (int64_t)v;
    }
    return 1;
}

int xxbyte_pickle_decimal_text(xx_buf_t *out, const uint8_t *p, size_t n)
{
    pk_sink s;
    pk_decimal d;
    memset(&s, 0, sizeof(s));
    s.out = out;
    if (!decimal_parse(p, n, &d, &s)) return 0;
    return xx_buf_ok(out);
}

/* ------------------------------------------------------------------------ */
/* float() of a line */

static int ieq_n(const uint8_t *p, size_t n, const char *word)
{
    size_t i;
    if (strlen(word) != n) return 0;
    for (i = 0; i < n; ++i) {
        uint8_t c = p[i];
        if (c >= 'A' && c <= 'Z') c = (uint8_t)(c + 32);
        if (c != (uint8_t)word[i]) return 0;
    }
    return 1;
}

static double make_inf(int negative)
{
    union {
        uint64_t u;
        double d;
    } v;
    v.u = UINT64_C(0x7FF0000000000000) | (negative ? UINT64_C(0x8000000000000000) : 0);
    return v.d;
}

static uint64_t double_bits(double d)
{
    uint64_t u;
    memcpy(&u, &d, sizeof(u));
    return u;
}

static double bits_double(uint64_t u)
{
    double d;
    memcpy(&d, &u, sizeof(d));
    return d;
}

/* float(bytes): 1 and *bits on success. */
static int float_parse(const uint8_t *p, size_t n, uint64_t *bits)
{
    size_t i = 0, end = n, k, mant_digits = 0, len;
    int negative = 0;
    char *clean;
    size_t cn = 0;
    uint8_t prev = 0;
    long long exponent = 0;
    int have_exp = 0, exp_negative = 0;
    double d;
    /* underscores: only between digits */
    for (k = 0; k < n; ++k) {
        if (p[k] == '_') {
            if (!(prev >= '0' && prev <= '9')) return 0;
        } else if (prev == '_' && !(p[k] >= '0' && p[k] <= '9')) return 0;
        prev = p[k];
    }
    if (prev == '_') return 0;
    while (i < end && py_space(p[i])) ++i;
    while (end > i && py_space(p[end - 1])) --end;
    if (i >= end) return 0;
    clean = (char *)xx_mem_alloc(end - i + 32);
    if (clean == NULL) return 0;
    for (k = i; k < end; ++k)
        if (p[k] != '_') clean[cn++] = (char)p[k];
    clean[cn] = 0;
    k = 0;
    if (clean[k] == '+' || clean[k] == '-') negative = clean[k++] == '-';
    len = cn - k;
    if (ieq_n((const uint8_t *)clean + k, len, "inf") || ieq_n((const uint8_t *)clean + k, len, "infinity")) {
        *bits = double_bits(make_inf(negative));
        xx_mem_free(clean);
        return 1;
    }
    if (ieq_n((const uint8_t *)clean + k, len, "nan")) {
        *bits = negative ? UINT64_C(0xFFF8000000000000) : UINT64_C(0x7FF8000000000000);
        xx_mem_free(clean);
        return 1;
    }
    /* digits [. digits] [e [sign] digits] */
    {
        size_t m = k, mant_end, e;
        while (m < cn && clean[m] >= '0' && clean[m] <= '9') {
            ++m;
            ++mant_digits;
        }
        if (m < cn && clean[m] == '.') {
            ++m;
            while (m < cn && clean[m] >= '0' && clean[m] <= '9') {
                ++m;
                ++mant_digits;
            }
        }
        if (mant_digits == 0) {
            xx_mem_free(clean);
            return 0;
        }
        mant_end = m;
        if (m < cn && (clean[m] == 'e' || clean[m] == 'E')) {
            e = m + 1;
            if (e < cn && (clean[e] == '+' || clean[e] == '-')) exp_negative = clean[e++] == '-';
            if (e >= cn || !(clean[e] >= '0' && clean[e] <= '9')) {
                xx_mem_free(clean);
                return 0;
            }
            while (e < cn && clean[e] >= '0' && clean[e] <= '9') {
                if (exponent < 1000000000LL) exponent = exponent * 10 + (clean[e] - '0');
                ++e;
            }
            have_exp = 1;
            m = e;
        }
        if (m != cn) {
            xx_mem_free(clean);
            return 0;
        }
        /* The leading digit's decimal exponent is within exponent +- the
         * mantissa length, so clamping keeps the result (inf or 0 beyond). */
        if (have_exp) {
            long long bound = (long long)(mant_end - k) + 400;
            if (exp_negative) exponent = -exponent;
            char digits[24];
            const char *e_text;
            if (exponent > bound) exponent = bound;
            if (exponent < -bound) exponent = -bound;
            e_text = put_u64(digits, (uint64_t)(exponent < 0 ? -exponent : exponent));
            clean[mant_end] = 'e';
            clean[mant_end + 1] = exponent < 0 ? '-' : '+';
            memcpy(clean + mant_end + 2, e_text, strlen(e_text) + 1);
        }
    }
    {
        const char *stop = NULL;
        d = xx_rt_strtod(clean + k, &stop);
        if (stop == NULL || *stop != 0) {
            xx_mem_free(clean);
            return 0;
        }
    }
    xx_mem_free(clean);
    *bits = double_bits(d) | (negative ? UINT64_C(0x8000000000000000) : 0);
    return 1;
}

/* repr(float) */
static int float_repr(xx_buf_t *out, uint64_t bits)
{
    xxbyte_fmt fmt;
    size_t start = out->size, i;
    int plain = 1;
    memset(&fmt, 0, sizeof(fmt));
    fmt.out = out;
    if (!xxbyte_fmt_double(&fmt, bits_double(bits))) return 0;
    for (i = start; i < out->size; ++i) {
        char c = out->data[i];
        if (!(c == '-' || (c >= '0' && c <= '9'))) plain = 0;
    }
    if (plain && !xx_buf_append_str(out, ".0")) return 0;
    return xx_buf_ok(out);
}

/* ------------------------------------------------------------------------ */
/* LONG1 / LONG4 payloads: little-endian two's complement */

static int long_minimal(const uint8_t *p, size_t n)
{
    if (n == 0) return 1;
    if (n == 1) return p[0] != 0; /* 0 is the empty payload */
    if (p[n - 1] == 0x00 && (p[n - 2] & 0x80) == 0) return 0;
    if (p[n - 1] == 0xFF && (p[n - 2] & 0x80) != 0) return 0;
    return 1;
}

static int64_t long_small(const uint8_t *p, size_t n)
{
    uint64_t v = 0;
    size_t i;
    if (n == 0) return 0;
    for (i = 0; i < n; ++i) v |= (uint64_t)p[i] << (8 * i);
    if (n < 8 && (p[n - 1] & 0x80)) v |= UINT64_MAX << (8 * n);
    return (int64_t)v;
}

/* Decimal when repr() could print it (4300 digits), else hex() form. */
static int long_text(xx_buf_t *out, const uint8_t *p, size_t n)
{
    int negative = n != 0 && (p[n - 1] & 0x80) != 0;
    size_t words = (n + 3) / 4, i, used;
    uint32_t *w;
    size_t bits;
    if (n <= 8) return xx_buf_appendf(out, "%lld", (long long)long_small(p, n)) ? 1 : 0;
    w = (uint32_t *)xx_mem_calloc(words + 1, sizeof(uint32_t));
    if (w == NULL) return 0;
    for (i = 0; i < n; ++i) w[i / 4] |= (uint32_t)p[i] << (8 * (i % 4));
    if (n % 4 != 0 && negative) w[words - 1] |= UINT32_MAX << (8 * (n % 4));
    if (negative) {
        uint64_t carry = 1;
        for (i = 0; i < words; ++i) {
            uint64_t v = (uint64_t)(uint32_t)~w[i] + carry;
            w[i] = (uint32_t)v;
            carry = v >> 32;
        }
    }
    used = words;
    while (used > 0 && w[used - 1] == 0) --used;
    if (used == 0) {
        xx_mem_free(w);
        return xx_buf_append_char(out, '0') ? 1 : 0;
    }
    bits = used ? (used - 1) * 32u : 0;
    if (used) {
        uint32_t top = w[used - 1];
        while (top) {
            ++bits;
            top >>= 1;
        }
    }
    if (negative && !xx_buf_append_char(out, '-')) {
        xx_mem_free(w);
        return 0;
    }
    /* 4300 digits hold at most 14284 bits */
    if (bits <= 14300u) {
        char *digits = (char *)xx_mem_alloc(used * 10u + 16u);
        size_t nd = 0, live = used;
        if (digits == NULL) {
            xx_mem_free(w);
            return 0;
        }
        while (live > 0) {
            uint64_t rem = 0;
            int k;
            for (i = live; i-- > 0;) {
                uint64_t cur = (rem << 32) | w[i];
                w[i] = (uint32_t)(cur / 1000000000u);
                rem = cur % 1000000000u;
            }
            while (live > 0 && w[live - 1] == 0) --live;
            for (k = 0; k < 9; ++k) {
                digits[nd++] = (char)('0' + rem % 10u);
                rem /= 10u;
                if (live == 0 && rem == 0) break;
            }
        }
        while (nd > 1 && digits[nd - 1] == '0') --nd;
        if (nd <= XXBYTE_PICKLE_MAX_STR_DIGITS) {
            while (nd > 0) xx_buf_append_char(out, digits[--nd]);
            xx_mem_free(digits);
            xx_mem_free(w);
            return xx_buf_ok(out);
        }
        xx_mem_free(digits);
        /* digits were consumed: rebuild */
        memset(w, 0, (words + 1) * sizeof(uint32_t));
        for (i = 0; i < n; ++i) w[i / 4] |= (uint32_t)p[i] << (8 * (i % 4));
        if (n % 4 != 0 && negative) w[words - 1] |= UINT32_MAX << (8 * (n % 4));
        if (negative) {
            uint64_t carry = 1;
            for (i = 0; i < words; ++i) {
                uint64_t v = (uint64_t)(uint32_t)~w[i] + carry;
                w[i] = (uint32_t)v;
                carry = v >> 32;
            }
        }
    }
    xx_buf_append_str(out, "0x");
    for (i = used; i-- > 0;) xx_buf_appendf(out, i + 1 == used ? "%x" : "%08x", w[i]);
    xx_mem_free(w);
    return xx_buf_ok(out);
}

/* ------------------------------------------------------------------------ */
/* Canonical encodings: the bytes that read back as the printed value. */

/* STRING: the ascii() literal itself. */
static int stringnl_canonical(const uint8_t *line, size_t n)
{
    pk_sink s;
    if (n < 2) return 0;
    sink_compare(&s, line, n);
    put_literal(&s, XXBYTE_PICKLE_TEXT_STRINGNL, line + 1, n - 2, 0);
    return sink_same(&s);
}

/* GLOBAL, INST, PERSID: the UTF-8 with backslash and newline escaped. */
static int name_canonical(const uint8_t *line, size_t n)
{
    pk_sink s;
    pk_bytes b;
    uint32_t c;
    sink_compare(&s, line, n);
    bytes_init(&b, line, n, 1);
    while (bytes_next(&b, &c) > 0) {
        if (c == '\\') sink_str(&s, "\\\\");
        else if (c == '\n') sink_str(&s, "\\n");
        else sink_put(&s, (char)c);
    }
    return sink_same(&s);
}

/* UNICODE: what pickle's save_str writes for protocol 0. */
static int unicodenl_canonical(const uint8_t *line, size_t n)
{
    pk_sink s;
    pk_text t;
    uint32_t cp;
    sink_compare(&s, line, n);
    text_init(&t, XXBYTE_PICKLE_TEXT_RAW_UNICODE, line, n);
    while (text_next(&t, &cp) > 0) {
        if (cp == '\\' || cp == 0 || cp == '\n' || cp == '\r' || cp == 0x1A) {
            sink_str(&s, "\\u");
            sink_hex(&s, cp, 4);
        } else if (cp < 0x100) sink_put(&s, (char)cp);
        else if (cp < 0x10000) {
            sink_str(&s, "\\u");
            sink_hex(&s, cp, 4);
        } else {
            sink_str(&s, "\\U");
            sink_hex(&s, cp, 8);
        }
    }
    return sink_same(&s);
}

static int float_canonical(const uint8_t *line, size_t n, uint64_t bits)
{
    xx_buf_t b;
    int same;
    xx_buf_init(&b);
    if (!float_repr(&b, bits)) {
        xx_buf_free(&b);
        return -1;
    }
    same = b.size == n && memcmp(b.data, line, n) == 0;
    xx_buf_free(&b);
    return same;
}

/* ------------------------------------------------------------------------ */
/* Decoder */

static uint64_t rd_le(const uint8_t *p, unsigned n)
{
    uint64_t v = 0;
    unsigned i;
    for (i = 0; i < n; ++i) v |= (uint64_t)p[i] << (8 * i);
    return v;
}

static xxbyte_operand *add_op(xxbyte_instruction *insn, uint8_t type, uint8_t kind, uint16_t flags, uint32_t size, int64_t value)
{
    xxbyte_operand *o = &insn->operands[insn->operand_count++];
    o->type = type;
    o->kind = kind;
    o->flags = flags;
    o->size = size;
    o->value = value;
    o->extra = 0;
    return o;
}

/* A newline-terminated line at code[at..]; *len excludes the newline. */
static int find_line(const uint8_t *code, size_t size, size_t at, size_t *len)
{
    const uint8_t *nl;
    if (at > size) return 0;
    nl = (const uint8_t *)memchr(code + at, '\n', size - at);
    if (nl == NULL) return 0;
    *len = (size_t)(nl - (code + at));
    return 1;
}

static int is_memo_op(uint8_t code)
{
    return code == 'p' || code == 'g' || code == 'q' || code == 'r' || code == 'h' || code == 'j';
}

xxbyte_status xxbyte_pickle_decode_one(uint32_t mode, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn, uint64_t *full_size)
{
    const xxbyte_pickle_opinfo *info;
    uint8_t op;
    uint64_t total = 1;
    (void)address;
    if (full_size) *full_size = 0;
    if (code_size == 0) return XXBYTE_STATUS_END_OF_INPUT;
    op = code[0];
    info = &xxbyte_pickle_ops_table[op];
    if (info->name == NULL || info->proto > mode) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    insn->opcode = op;
    insn->id = op;
    insn->mnemonic = info->name;
    insn->group = info->group;
    switch ((xxbyte_pickle_arg)info->arg) {
        case XXBYTE_PICKLE_ARG_NONE: break;
        case XXBYTE_PICKLE_ARG_UINT1:
        case XXBYTE_PICKLE_ARG_UINT2:
        case XXBYTE_PICKLE_ARG_INT4:
        case XXBYTE_PICKLE_ARG_UINT4:
        case XXBYTE_PICKLE_ARG_UINT8: {
            unsigned w = info->arg == XXBYTE_PICKLE_ARG_UINT1 ? 1u : info->arg == XXBYTE_PICKLE_ARG_UINT2 ? 2u : info->arg == XXBYTE_PICKLE_ARG_UINT8 ? 8u : 4u;
            uint64_t v;
            uint8_t type = XXBYTE_OPERAND_IMMEDIATE, kind = 0;
            uint16_t flags = 0;
            if (code_size < 1u + w) return XXBYTE_STATUS_TRUNCATED;
            v = rd_le(code + 1, w);
            if (info->arg == XXBYTE_PICKLE_ARG_INT4) {
                v = (uint64_t)(int64_t)(int32_t)(uint32_t)v;
                flags = XXBYTE_OPERAND_FLAG_SIGNED;
            }
            if (is_memo_op(op)) {
                type = XXBYTE_OPERAND_INDEX;
                kind = XXBYTE_PICKLE_INDEX_MEMO;
            } else if (op >= 0x82 && op <= 0x84) {
                type = XXBYTE_OPERAND_INDEX;
                kind = XXBYTE_PICKLE_INDEX_EXTENSION;
            }
            add_op(insn, type, kind, flags, w, (int64_t)v);
            total = 1u + w;
            break;
        }
        case XXBYTE_PICKLE_ARG_DECIMALNL_SHORT:
        case XXBYTE_PICKLE_ARG_DECIMALNL_LONG: {
            size_t len, body;
            pk_decimal d;
            pk_sink s;
            int canonical;
            int64_t value = 0;
            if (!find_line(code, code_size, 1, &len)) return XXBYTE_STATUS_TRUNCATED;
            total = 2u + len;
            if (info->arg == XXBYTE_PICKLE_ARG_DECIMALNL_SHORT && len == 2 && code[1] == '0' && (code[2] == '0' || code[2] == '1')) {
                add_op(insn, is_memo_op(op) ? XXBYTE_OPERAND_INDEX : XXBYTE_OPERAND_IMMEDIATE, is_memo_op(op) ? XXBYTE_PICKLE_INDEX_MEMO : 0,
                       XXBYTE_PICKLE_OPERAND_FLAG_BOOL, 2, code[2] == '1');
                break;
            }
            body = len;
            if (info->arg == XXBYTE_PICKLE_ARG_DECIMALNL_LONG && body > 0 && code[body] == 'L') --body;
            sink_compare(&s, code + 1, len);
            if (!decimal_parse(code + 1, body, &d, &s)) return XXBYTE_STATUS_INVALID_INSTRUCTION;
            if (info->arg == XXBYTE_PICKLE_ARG_DECIMALNL_LONG) sink_put(&s, 'L');
            canonical = sink_same(&s);
            /* "00"/"01" with other spacing still print as 0/1, but read
             * back as False/True: only the raw text keeps them */
            if (decimal_value(code + 1, body, &d, &value)) {
                add_op(insn, is_memo_op(op) ? XXBYTE_OPERAND_INDEX : XXBYTE_OPERAND_IMMEDIATE, is_memo_op(op) ? XXBYTE_PICKLE_INDEX_MEMO : 0,
                       XXBYTE_OPERAND_FLAG_SIGNED, (uint32_t)len, value);
            } else {
                add_op(insn, XXBYTE_OPERAND_BYTES, XXBYTE_PICKLE_TEXT_DECIMAL, 0, (uint32_t)body, 1);
            }
            if (!canonical) add_op(insn, XXBYTE_OPERAND_BYTES, XXBYTE_PICKLE_TEXT_RAW, 0, (uint32_t)len, 1);
            break;
        }
        case XXBYTE_PICKLE_ARG_FLOATNL: {
            size_t len;
            uint64_t bits = 0;
            int canonical;
            if (!find_line(code, code_size, 1, &len)) return XXBYTE_STATUS_TRUNCATED;
            total = 2u + len;
            if (!float_parse(code + 1, len, &bits)) return XXBYTE_STATUS_INVALID_INSTRUCTION;
            canonical = float_canonical(code + 1, len, bits);
            if (canonical < 0) return XXBYTE_STATUS_OUT_OF_MEMORY;
            add_op(insn, XXBYTE_OPERAND_FLOAT, 0, 0, 8, (int64_t)bits);
            if (!canonical) add_op(insn, XXBYTE_OPERAND_BYTES, XXBYTE_PICKLE_TEXT_RAW, 0, (uint32_t)len, 1);
            break;
        }
        case XXBYTE_PICKLE_ARG_FLOAT8: {
            uint64_t bits = 0;
            unsigned i;
            if (code_size < 9) return XXBYTE_STATUS_TRUNCATED;
            for (i = 0; i < 8; ++i) bits = (bits << 8) | code[1 + i];
            total = 9;
            add_op(insn, XXBYTE_OPERAND_FLOAT, 0, 0, 8, (int64_t)bits);
            if ((bits & UINT64_C(0x7FF0000000000000)) == UINT64_C(0x7FF0000000000000) && (bits & UINT64_C(0x000FFFFFFFFFFFFF)) != 0 &&
                bits != UINT64_C(0x7FF8000000000000))
                add_op(insn, XXBYTE_OPERAND_BYTES, XXBYTE_PICKLE_TEXT_RAW, 0, 8, 1);
            break;
        }
        case XXBYTE_PICKLE_ARG_STRINGNL: {
            size_t len;
            if (!find_line(code, code_size, 1, &len)) return XXBYTE_STATUS_TRUNCATED;
            total = 2u + len;
            /* quotes at both ends ("'" alone counts as both) */
            if (len == 0 || (code[1] != '\'' && code[1] != '"') || code[len] != code[1]) return XXBYTE_STATUS_INVALID_INSTRUCTION;
            if (len == 1) {
                add_op(insn, XXBYTE_OPERAND_BYTES, XXBYTE_PICKLE_TEXT_STRINGNL, 0, 0, 2);
            } else {
                if (!text_valid(XXBYTE_PICKLE_TEXT_STRINGNL, code + 2, len - 2)) return XXBYTE_STATUS_INVALID_INSTRUCTION;
                add_op(insn, XXBYTE_OPERAND_BYTES, XXBYTE_PICKLE_TEXT_STRINGNL, 0, (uint32_t)(len - 2), 2);
            }
            if (len == 1 || !stringnl_canonical(code + 1, len)) add_op(insn, XXBYTE_OPERAND_BYTES, XXBYTE_PICKLE_TEXT_RAW, 0, (uint32_t)len, 1);
            break;
        }
        case XXBYTE_PICKLE_ARG_STRINGNL_NOESCAPE:
        case XXBYTE_PICKLE_ARG_STRINGNL_NOESCAPE_PAIR: {
            size_t len, len2 = 0, at2;
            int canonical;
            if (!find_line(code, code_size, 1, &len)) return XXBYTE_STATUS_TRUNCATED;
            if (!text_valid(XXBYTE_PICKLE_TEXT_NAME, code + 1, len)) return XXBYTE_STATUS_INVALID_INSTRUCTION;
            total = 2u + len;
            canonical = name_canonical(code + 1, len);
            add_op(insn, XXBYTE_OPERAND_BYTES, XXBYTE_PICKLE_TEXT_NAME, 0, (uint32_t)len, 1);
            if (info->arg == XXBYTE_PICKLE_ARG_STRINGNL_NOESCAPE_PAIR) {
                at2 = 2u + len;
                if (!find_line(code, code_size, at2, &len2)) return XXBYTE_STATUS_TRUNCATED;
                if (!text_valid(XXBYTE_PICKLE_TEXT_NAME, code + at2, len2)) return XXBYTE_STATUS_INVALID_INSTRUCTION;
                if (!name_canonical(code + at2, len2)) canonical = 0;
                add_op(insn, XXBYTE_OPERAND_BYTES, XXBYTE_PICKLE_TEXT_NAME, 0, (uint32_t)len2, (int64_t)at2);
                total = at2 + len2 + 1u;
            }
            if (total - 1u > UINT32_MAX) return XXBYTE_STATUS_LIMIT_REACHED;
            if (!canonical) add_op(insn, XXBYTE_OPERAND_BYTES, XXBYTE_PICKLE_TEXT_RAW, 0, (uint32_t)(total - 2u), 1);
            break;
        }
        case XXBYTE_PICKLE_ARG_UNICODESTRINGNL: {
            size_t len;
            if (!find_line(code, code_size, 1, &len)) return XXBYTE_STATUS_TRUNCATED;
            total = 2u + len;
            if (!text_valid(XXBYTE_PICKLE_TEXT_RAW_UNICODE, code + 1, len)) return XXBYTE_STATUS_INVALID_INSTRUCTION;
            add_op(insn, XXBYTE_OPERAND_BYTES, XXBYTE_PICKLE_TEXT_RAW_UNICODE, 0, (uint32_t)len, 1);
            if (!unicodenl_canonical(code + 1, len)) add_op(insn, XXBYTE_OPERAND_BYTES, XXBYTE_PICKLE_TEXT_RAW, 0, (uint32_t)len, 1);
            break;
        }
        case XXBYTE_PICKLE_ARG_STRING1:
        case XXBYTE_PICKLE_ARG_STRING4:
        case XXBYTE_PICKLE_ARG_BYTES1:
        case XXBYTE_PICKLE_ARG_BYTES4:
        case XXBYTE_PICKLE_ARG_BYTES8:
        case XXBYTE_PICKLE_ARG_BYTEARRAY8:
        case XXBYTE_PICKLE_ARG_UNICODESTRING1:
        case XXBYTE_PICKLE_ARG_UNICODESTRING4:
        case XXBYTE_PICKLE_ARG_UNICODESTRING8:
        case XXBYTE_PICKLE_ARG_LONG1:
        case XXBYTE_PICKLE_ARG_LONG4: {
            unsigned w;
            uint64_t n;
            unsigned kind;
            switch ((xxbyte_pickle_arg)info->arg) {
                case XXBYTE_PICKLE_ARG_STRING1:
                case XXBYTE_PICKLE_ARG_BYTES1:
                case XXBYTE_PICKLE_ARG_UNICODESTRING1:
                case XXBYTE_PICKLE_ARG_LONG1: w = 1; break;
                case XXBYTE_PICKLE_ARG_BYTES8:
                case XXBYTE_PICKLE_ARG_BYTEARRAY8:
                case XXBYTE_PICKLE_ARG_UNICODESTRING8: w = 8; break;
                default: w = 4; break;
            }
            switch ((xxbyte_pickle_arg)info->arg) {
                case XXBYTE_PICKLE_ARG_STRING1:
                case XXBYTE_PICKLE_ARG_STRING4: kind = XXBYTE_PICKLE_TEXT_LATIN1; break;
                case XXBYTE_PICKLE_ARG_UNICODESTRING1:
                case XXBYTE_PICKLE_ARG_UNICODESTRING4:
                case XXBYTE_PICKLE_ARG_UNICODESTRING8: kind = XXBYTE_PICKLE_TEXT_UTF8; break;
                case XXBYTE_PICKLE_ARG_LONG1:
                case XXBYTE_PICKLE_ARG_LONG4: kind = XXBYTE_PICKLE_TEXT_LONG; break;
                default: kind = XXBYTE_PICKLE_TEXT_BINARY; break;
            }
            if (code_size < 1u + w) return XXBYTE_STATUS_TRUNCATED;
            n = rd_le(code + 1, w);
            /* signed int4 counts: BINSTRING, LONG4 */
            if ((info->arg == XXBYTE_PICKLE_ARG_STRING4 || info->arg == XXBYTE_PICKLE_ARG_LONG4) && (n & 0x80000000u))
                return XXBYTE_STATUS_INVALID_INSTRUCTION;
            /* bytes8 counts over sys.maxsize */
            if (w == 8 && n > (uint64_t)INT64_MAX) return XXBYTE_STATUS_INVALID_INSTRUCTION;
            if (n > (uint64_t)(code_size - 1u - w)) return XXBYTE_STATUS_TRUNCATED;
            total = 1u + w + n;
            if (total > UINT32_MAX) {
                if (full_size) *full_size = total;
                if (kind == XXBYTE_PICKLE_TEXT_UTF8 && !text_valid(kind, code + 1 + w, (size_t)n)) return XXBYTE_STATUS_INVALID_INSTRUCTION;
                return XXBYTE_STATUS_LIMIT_REACHED;
            }
            if (kind == XXBYTE_PICKLE_TEXT_UTF8 && !text_valid(kind, code + 1 + w, (size_t)n)) return XXBYTE_STATUS_INVALID_INSTRUCTION;
            if (kind == XXBYTE_PICKLE_TEXT_LONG) {
                if (n <= 8) add_op(insn, XXBYTE_OPERAND_IMMEDIATE, 0, XXBYTE_OPERAND_FLAG_SIGNED, (uint32_t)n, long_small(code + 1 + w, (size_t)n));
                else add_op(insn, XXBYTE_OPERAND_BYTES, (uint8_t)kind, 0, (uint32_t)n, 1 + w);
                if (!long_minimal(code + 1 + w, (size_t)n)) add_op(insn, XXBYTE_OPERAND_BYTES, XXBYTE_PICKLE_TEXT_RAW, 0, (uint32_t)n, 1 + w);
            } else {
                add_op(insn, XXBYTE_OPERAND_BYTES, (uint8_t)kind, 0, (uint32_t)n, 1 + w);
            }
            break;
        }
    }
    if (total > UINT32_MAX) {
        if (full_size) *full_size = total;
        insn->operand_count = 0;
        return XXBYTE_STATUS_LIMIT_REACHED;
    }
    insn->size = (uint32_t)total;
    if (full_size) *full_size = total;
    return XXBYTE_STATUS_OK;
}

/* ------------------------------------------------------------------------ */
/* Formatter */

int xxbyte_pickle_put_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt, size_t limit)
{
    uint32_t i;
    for (i = 0; i < insn->operand_count; ++i) {
        const xxbyte_operand *o = &insn->operands[i];
        if (!xxbyte_fmt_str(fmt, i == 0 ? " " : ", ")) return 0;
        switch (o->type) {
            case XXBYTE_OPERAND_IMMEDIATE:
            case XXBYTE_OPERAND_INDEX:
                if (o->type == XXBYTE_OPERAND_INDEX) {
                    int r = xxbyte_fmt_resolve(fmt, insn, i);
                    if (r < 0) return 0;
                    if (r > 0) break;
                }
                if (o->flags & XXBYTE_PICKLE_OPERAND_FLAG_BOOL) {
                    if (!xxbyte_fmt_str(fmt, o->value ? "True" : "False")) return 0;
                } else if (o->flags & XXBYTE_OPERAND_FLAG_SIGNED) {
                    if (!xxbyte_fmt_printf(fmt, "%lld", (long long)o->value)) return 0;
                } else if (!xxbyte_fmt_printf(fmt, "%llu", (unsigned long long)(uint64_t)o->value)) return 0;
                break;
            case XXBYTE_OPERAND_FLOAT:
                if (!float_repr(fmt->out, (uint64_t)o->value)) return 0;
                break;
            case XXBYTE_OPERAND_BYTES: {
                const uint8_t *p = insn->code + o->value;
                switch (o->kind) {
                    case XXBYTE_PICKLE_TEXT_DECIMAL:
                        if (!xxbyte_pickle_decimal_text(fmt->out, p, o->size)) return 0;
                        break;
                    case XXBYTE_PICKLE_TEXT_LONG:
                        if (!long_text(fmt->out, p, o->size)) return 0;
                        break;
                    case XXBYTE_PICKLE_TEXT_RAW:
                        if (!xxbyte_fmt_str(fmt, "raw=") || !xxbyte_pickle_put_literal(fmt->out, o->kind, p, o->size, 0)) return 0;
                        break;
                    default:
                        if (!xxbyte_pickle_put_literal(fmt->out, o->kind, p, o->size, limit)) return 0;
                        break;
                }
                break;
            }
            default: return 0;
        }
    }
    return xx_buf_ok(fmt->out);
}

static int pickle_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    return xxbyte_pickle_put_operands(insn, fmt, 0);
}

static xxbyte_status pickle_check_mode(uint32_t mode)
{
    return mode <= XXBYTE_PICKLE_MODE_PROTOCOL_5 ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static xxbyte_status pickle_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    xxbyte_status st;
    (void)context;
    st = xxbyte_pickle_decode_one(mode, code, code_size, address, insn, NULL);
    return st;
}

/* ------------------------------------------------------------------------ */
/* Public helpers */

const char *xxbyte_pickle_opcode_name(uint32_t opcode)
{
    return opcode < 256 ? xxbyte_pickle_ops_table[opcode].name : NULL;
}

int xxbyte_pickle_opcode_info(uint32_t opcode, xxbyte_pickle_arg *arg, uint32_t *protocol)
{
    if (opcode >= 256 || xxbyte_pickle_ops_table[opcode].name == NULL) return 0;
    if (arg) *arg = (xxbyte_pickle_arg)xxbyte_pickle_ops_table[opcode].arg;
    if (protocol) *protocol = xxbyte_pickle_ops_table[opcode].proto;
    return 1;
}

static int ieq(const char *a, const char *b)
{
    for (; *a && *b; ++a, ++b) {
        char x = *a, y = *b;
        if (x >= 'a' && x <= 'z') x = (char)(x - 32);
        if (y >= 'a' && y <= 'z') y = (char)(y - 32);
        if (x != y) return 0;
    }
    return *a == *b;
}

int32_t xxbyte_pickle_opcode_from_name(const char *name)
{
    int i;
    if (name == NULL) return -1;
    for (i = 0; i < 256; ++i)
        if (xxbyte_pickle_ops_table[i].name && ieq(name, xxbyte_pickle_ops_table[i].name)) return i;
    return -1;
}

xxbyte_status xxbyte_pickle_operand_string(const xxbyte_instruction *instruction, uint32_t operand_index, uint8_t *buffer, size_t capacity, size_t *length)
{
    const xxbyte_operand *o;
    xx_buf_t b;
    if (instruction == NULL || length == NULL || (buffer == NULL && capacity != 0) || instruction->family != XXBYTE_FAMILY_PICKLE ||
        operand_index >= instruction->operand_count || instruction->code == NULL)
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    o = &instruction->operands[operand_index];
    if (o->type != XXBYTE_OPERAND_BYTES || o->kind == XXBYTE_PICKLE_TEXT_DECIMAL || o->kind == XXBYTE_PICKLE_TEXT_LONG) return XXBYTE_STATUS_INVALID_ARGUMENT;
    xx_buf_init(&b);
    if (!xxbyte_pickle_text_utf8(&b, o->kind, instruction->code + o->value, o->size)) {
        int oom = !xx_buf_ok(&b);
        xx_buf_free(&b);
        return oom ? XXBYTE_STATUS_OUT_OF_MEMORY : XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    *length = b.size;
    if (capacity) memcpy(buffer, b.data ? b.data : "", b.size < capacity ? b.size : capacity);
    xx_buf_free(&b);
    return XXBYTE_STATUS_OK;
}

static const char *const mode_names[6] = {"protocol0", "protocol1", "protocol2", "protocol3", "protocol4", "protocol5"};

const char *xxbyte_pickle_mode_name(uint32_t mode)
{
    return mode <= 5 ? mode_names[mode] : NULL;
}

xxbyte_status xxbyte_pickle_mode_from_name(const char *name, uint32_t *mode)
{
    uint32_t m;
    const char *digit = NULL;
    if (name == NULL || mode == NULL) return XXBYTE_STATUS_INVALID_ARGUMENT;
    if (ieq(name, "pickle")) {
        *mode = XXBYTE_PICKLE_MODE_DEFAULT;
        return XXBYTE_STATUS_OK;
    }
    if (strlen(name) == 1) digit = name;
    else if (strlen(name) == 7) {
        char head[7];
        memcpy(head, name, 6);
        head[6] = 0;
        if (ieq(head, "pickle")) digit = name + 6;
    } else if (strlen(name) == 9) {
        for (m = 0; m < 6; ++m)
            if (ieq(name, mode_names[m])) {
                *mode = m;
                return XXBYTE_STATUS_OK;
            }
    }
    if (digit && *digit >= '0' && *digit <= '5') {
        *mode = (uint32_t)(*digit - '0');
        return XXBYTE_STATUS_OK;
    }
    return XXBYTE_STATUS_UNSUPPORTED_MODE;
}

const xxbyte_family_ops xxbyte_pickle_ops = {
    XXBYTE_FAMILY_PICKLE, XXBYTE_PICKLE_MODE_DEFAULT, pickle_check_mode, pickle_decode, NULL, pickle_format_operands, NULL, xxbyte_pickle_list_file,
};

#endif
