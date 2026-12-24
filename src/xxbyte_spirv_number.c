/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * SPIR-V literal numbers as spirv-dis prints them (SPIRV-Tools 2026.4,
 * observed as a black box): IEEE binary32/binary64 values that are normal
 * or zero in printf("%.9g") / printf("%.17g") form, everything else (and
 * every 16-bit and smaller format) as a hexadecimal float, "0x1.8p+0".
 * The decimal digits come from the exact binary value (no C library, no
 * locale): the value is expanded exactly with a big integer and rounded to
 * the precision with round-half-even, as glibc's printf does.
 */

#include "xxbyte_spirv_internal.h"

#if XXBYTE_USE_SPIRV

/* 5^1074 * 2^53 < 2^2550: 80 32-bit words, with room to spare. */
#define SPV_BIG_WORDS 84
#define SPV_DIGITS 800

typedef struct spv_big {
    uint32_t w[SPV_BIG_WORDS];
    int n;
} spv_big;

static void big_mul(spv_big *b, uint32_t factor)
{
    uint64_t carry = 0;
    int i;

    for (i = 0; i < b->n; ++i) {
        uint64_t t = (uint64_t)b->w[i] * factor + carry;
        b->w[i] = (uint32_t)t;
        carry = t >> 32;
    }
    if (carry != 0 && b->n < SPV_BIG_WORDS) {
        b->w[b->n++] = (uint32_t)carry;
    }
}

static uint32_t big_div(spv_big *b, uint32_t divisor)
{
    uint64_t rem = 0;
    int i;

    for (i = b->n - 1; i >= 0; --i) {
        uint64_t cur = (rem << 32) | b->w[i];
        b->w[i] = (uint32_t)(cur / divisor);
        rem = cur % divisor;
    }
    while (b->n > 0 && b->w[b->n - 1] == 0) {
        --b->n;
    }
    return (uint32_t)rem;
}

/*
 * The exact decimal digits of mant * 2^exp2 (mant != 0): digits[0..n) with
 * no leading or trailing zeros, value = 0.d0d1... * 10^*point.
 */
static int exact_digits(uint64_t mant, int exp2, char *digits, int *point)
{
    spv_big b;
    char rev[SPV_DIGITS];
    int n = 0, i, scale = 0, lo;

    memset(&b, 0, sizeof(b));
    b.w[0] = (uint32_t)mant;
    b.w[1] = (uint32_t)(mant >> 32);
    b.n = b.w[1] != 0 ? 2 : 1;
    if (exp2 >= 0) {
        for (; exp2 >= 31; exp2 -= 31) {
            big_mul(&b, UINT32_C(1) << 31);
        }
        if (exp2 > 0) {
            big_mul(&b, UINT32_C(1) << exp2);
        }
    } else {
        scale = -exp2; /* value = b * 5^scale / 10^scale */
        for (i = scale; i >= 13; i -= 13) {
            big_mul(&b, UINT32_C(1220703125)); /* 5^13 */
        }
        for (; i > 0; --i) {
            big_mul(&b, 5u);
        }
    }
    while (b.n > 0 && n + 9 <= SPV_DIGITS) {
        uint32_t r = big_div(&b, 1000000000u);
        int k;
        for (k = 0; k < 9; ++k) {
            rev[n++] = (char)('0' + r % 10u);
            r /= 10u;
        }
    }
    while (n > 1 && rev[n - 1] == '0') {
        --n;
    }
    lo = 0;
    while (lo < n - 1 && rev[lo] == '0') {
        ++lo;
    }
    for (i = n - 1; i >= lo; --i) {
        digits[n - 1 - i] = rev[i];
    }
    *point = n - scale;
    return n - lo;
}

/* printf("%.<precision>g") of (-1)^negative * mant * 2^exp2, mant != 0. */
static int format_g(xx_buf_t *out, int negative, uint64_t mant, int exp2, int precision)
{
    char d[SPV_DIGITS + 2];
    int n, point, i, x;

    n = exact_digits(mant, exp2, d, &point);
    if (n > precision) {
        int up = 0;
        if (d[precision] > '5') {
            up = 1;
        } else if (d[precision] == '5') {
            up = n > precision + 1 || ((d[precision - 1] - '0') & 1) != 0;
        }
        n = precision;
        if (up) {
            for (i = n - 1; i >= 0; --i) {
                if (d[i] == '9') {
                    d[i] = '0';
                } else {
                    ++d[i];
                    break;
                }
            }
            if (i < 0) {
                memmove(d + 1, d, (size_t)n);
                d[0] = '1';
                ++point;
            }
        }
        while (n > 1 && d[n - 1] == '0') {
            --n;
        }
    }
    x = point - 1;
    if (negative && !xx_buf_append_char(out, '-')) {
        return 0;
    }
    if (x < -4 || x >= precision) {
        int a = x < 0 ? -x : x;
        xx_buf_append_char(out, d[0]);
        if (n > 1) {
            xx_buf_append_char(out, '.');
            for (i = 1; i < n; ++i) {
                xx_buf_append_char(out, d[i]);
            }
        }
        return xx_buf_appendf(out, "e%c%02d", x < 0 ? '-' : '+', a) ? 1 : 0;
    }
    if (x >= 0) {
        for (i = 0; i <= x; ++i) {
            xx_buf_append_char(out, i < n ? d[i] : '0');
        }
        if (n > x + 1) {
            xx_buf_append_char(out, '.');
            for (i = x + 1; i < n; ++i) {
                xx_buf_append_char(out, d[i]);
            }
        }
    } else {
        xx_buf_append_str(out, "0.");
        for (i = 0; i < -x - 1; ++i) {
            xx_buf_append_char(out, '0');
        }
        for (i = 0; i < n; ++i) {
            xx_buf_append_char(out, d[i]);
        }
    }
    return xx_buf_ok(out);
}

/* nibbles lowercase hex digits of value, leading zeros kept */
static int hex_digits(xx_buf_t *out, uint64_t value, unsigned nibbles)
{
    while (nibbles-- > 0) {
        if (!xx_buf_append_char(out, "0123456789abcdef"[(value >> (4u * nibbles)) & 0xFu])) {
            return 0;
        }
    }
    return 1;
}

/*
 * Hexadecimal float as SPIRV-Tools prints it: the fraction padded to whole
 * nibbles, trailing zero nibbles dropped; a denormal is normalized from the
 * exponent 1 - bias - 1 ("0x1p-149" for the smallest binary32 denormal);
 * infinities and NaNs print with the all-ones exponent ("0x1p+128").
 */
int xxbyte_spirv_hexfloat(xx_buf_t *out, uint64_t bits, unsigned exp_bits, unsigned frac_bits, int has_sign)
{
    unsigned ov = (4u - frac_bits % 4u) % 4u;
    unsigned nibbles = (frac_bits + ov) / 4u;
    uint64_t frac = (bits & ((UINT64_C(1) << frac_bits) - 1u)) << ov;
    uint64_t exp = (bits >> frac_bits) & ((UINT64_C(1) << exp_bits) - 1u);
    int sign = has_sign ? (int)((bits >> (frac_bits + exp_bits)) & 1u) : 0;
    int bias = (1 << (exp_bits - 1u)) - 1;
    int is_zero = exp == 0 && frac == 0;
    int is_denorm = exp == 0 && !is_zero;
    int e = is_zero ? 0 : (int)exp - bias;
    unsigned width = frac_bits + ov;

    if (is_denorm) {
        uint64_t top = UINT64_C(1) << (width - 1u);
        while ((frac & top) == 0) {
            frac <<= 1;
            --e;
        }
        frac = (frac << 1) & ((width >= 64 ? 0 : (UINT64_C(1) << width)) - 1u);
    }
    while (nibbles > 0 && (frac & 0xFu) == 0) {
        frac >>= 4;
        --nibbles;
    }
    if (!xx_buf_appendf(out, "%s0x%c", sign ? "-" : "", is_zero ? '0' : '1')) {
        return 0;
    }
    if (nibbles > 0 && !(xx_buf_append_char(out, '.') && hex_digits(out, frac, nibbles))) {
        return 0;
    }
    return xx_buf_appendf(out, "p%s%d", e >= 0 ? "+" : "", e) ? 1 : 0;
}

int xxbyte_spirv_print_float32(xx_buf_t *out, uint32_t bits)
{
    uint32_t e = (bits >> 23) & 0xFFu, m = bits & 0x7FFFFFu;

    if (e == 0xFFu || (e == 0 && m != 0)) {
        return xxbyte_spirv_hexfloat(out, bits, 8, 23, 1);
    }
    if (e == 0) {
        return xx_buf_append_str(out, (bits >> 31) ? "-0" : "0") ? 1 : 0;
    }
    return format_g(out, (int)(bits >> 31), (uint64_t)(m | 0x800000u), (int)e - 150, 9);
}

int xxbyte_spirv_print_float64(xx_buf_t *out, uint64_t bits)
{
    uint64_t e = (bits >> 52) & 0x7FFu, m = bits & ((UINT64_C(1) << 52) - 1u);

    if (e == 0x7FFu || (e == 0 && m != 0)) {
        return xxbyte_spirv_hexfloat(out, bits, 11, 52, 1);
    }
    if (e == 0) {
        return xx_buf_append_str(out, (bits >> 63) ? "-0" : "0") ? 1 : 0;
    }
    return format_g(out, (int)(bits >> 63), m | (UINT64_C(1) << 52), (int)e - 1075, 17);
}

/* MXInt8EXT: a signed 8-bit integer with 6 fraction bits. */
static int print_mxint8(xx_buf_t *out, uint32_t raw)
{
    int v = (int)(raw & 0xFFu);
    unsigned a, k, ov, nibbles;
    uint32_t frac;

    if (v >= 128) {
        v -= 256;
    }
    if (v == 0) {
        return xx_buf_append_str(out, "0x0p+0") ? 1 : 0;
    }
    a = (unsigned)(v < 0 ? -v : v);
    for (k = 0; (a >> (k + 1)) != 0; ++k) {
    }
    frac = a - (1u << k);
    ov = (4u - k % 4u) % 4u;
    frac <<= ov;
    nibbles = (k + ov) / 4u;
    while (nibbles > 0 && (frac & 0xFu) == 0) {
        frac >>= 4;
        --nibbles;
    }
    if (!xx_buf_appendf(out, "%s0x1", v < 0 ? "-" : "")) {
        return 0;
    }
    if (nibbles > 0 && !(xx_buf_append_char(out, '.') && hex_digits(out, frac, nibbles))) {
        return 0;
    }
    return xx_buf_appendf(out, "p%s%d", (int)k - 6 >= 0 ? "+" : "", (int)k - 6) ? 1 : 0;
}

/* Float8UnsignedE8M0EXT: 2^(e - 127), no zero. */
static int print_e8m0(xx_buf_t *out, uint32_t raw)
{
    int e = (int)(raw & 0xFFu) - 127;
    return xx_buf_appendf(out, "0x1p%s%d", e >= 0 ? "+" : "", e) ? 1 : 0;
}

uint32_t xxbyte_spirv_number_words(uint64_t format)
{
    uint32_t cls = SPV_NUM_CLASS(format), width = SPV_NUM_WIDTH(format);

    switch (cls) {
        case SPV_NUM_UINT:
        case SPV_NUM_SINT:
        case SPV_NUM_FLOAT:
        case SPV_NUM_ENCODED:
            /* as spirv-dis counts them: 32-bit arithmetic, kept to 16 bits
             * (width 0x2000020 takes one word, 0xFFFFFFE1 none) */
            return (((uint32_t)width + 31u) / 32u) & 0xFFFFu;
        default: return 0;
    }
}

/*
 * One OpConstant / OpSpecConstant / OpSwitch literal of the given format
 * (count == xxbyte_spirv_number_words(format), or any count for
 * SPV_NUM_RAW). spirv-dis prints integers of up to 64 bits in decimal
 * (signed types as int32/int64 of the whole word or word pair, without
 * looking at the width), binary16 as a hex float, binary32 and 33..64-bit
 * floats as binary32/binary64, one-word encoded floats by their encoding and
 * two-word ones as binary64; every other width prints nothing at all.
 * SPV_NUM_RAW (no type known) prints each word as 0x%08x, a pair as one
 * 16-digit 0x number, high word first.
 */
int xxbyte_spirv_print_number(xx_buf_t *out, uint64_t format, const uint32_t *words, uint32_t count)
{
    uint32_t cls = SPV_NUM_CLASS(format), width = SPV_NUM_WIDTH(format), i;
    uint64_t v;

    if (cls == SPV_NUM_RAW) {
        if (count == 2) {
            return xx_buf_appendf(out, "0x%08x%08x", (unsigned)words[1], (unsigned)words[0]) ? 1 : 0;
        }
        for (i = 0; i < count; ++i) {
            if (!xx_buf_appendf(out, i ? " 0x%08x" : "0x%08x", (unsigned)words[i])) {
                return 0;
            }
        }
        return 1;
    }
    if (count == 0 || count > 2 || count != xxbyte_spirv_number_words(format)) {
        return 1;
    }
    v = count == 2 ? ((uint64_t)words[1] << 32) | words[0] : words[0];
    switch (cls) {
        case SPV_NUM_UINT: return xx_buf_appendf(out, "%llu", (unsigned long long)v) ? 1 : 0;
        case SPV_NUM_SINT:
            return xx_buf_appendf(out, "%lld", count == 2 ? (long long)(int64_t)v : (long long)(int32_t)(uint32_t)v) ? 1 : 0;
        case SPV_NUM_FLOAT:
        case SPV_NUM_ENCODED:
            if (count == 2) {
                return xxbyte_spirv_print_float64(out, v);
            }
            if (cls == SPV_NUM_FLOAT) {
                if (width == 16u) {
                    return xxbyte_spirv_hexfloat(out, v & 0xFFFFu, 5, 10, 1);
                }
                if (width == 32u) {
                    return xxbyte_spirv_print_float32(out, (uint32_t)v);
                }
                return 1;
            }
            switch (SPV_NUM_ENCODING(format)) {
                case SPV_FP_BFLOAT16: return xxbyte_spirv_hexfloat(out, v & 0xFFFFu, 8, 7, 1);
                case SPV_FP_E4M3: return xxbyte_spirv_hexfloat(out, v & 0xFFu, 4, 3, 1);
                case SPV_FP_E5M2: return xxbyte_spirv_hexfloat(out, v & 0xFFu, 5, 2, 1);
                case SPV_FP_E2M3: return xxbyte_spirv_hexfloat(out, v & 0x3Fu, 2, 3, 1);
                case SPV_FP_E3M2: return xxbyte_spirv_hexfloat(out, v & 0x3Fu, 3, 2, 1);
                case SPV_FP_E2M1: return xxbyte_spirv_hexfloat(out, v & 0xFu, 2, 1, 1);
                case SPV_FP_E8M0: return print_e8m0(out, (uint32_t)v);
                case SPV_FP_MXINT8: return print_mxint8(out, (uint32_t)v);
                default: return 1;
            }
        default: return 1;
    }
}

#endif
