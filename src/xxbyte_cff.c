/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * CFF Type 2 / CFF2 charstrings: one token per decode (a number, or an
 * operator with the mask bytes of hintmask and cntrmask).
 */

#include "xxbyte_cff_internal.h"

#include <string.h>

#if XXBYTE_USE_CFF

static int cff_mode_ok(uint32_t mode)
{
    return mode == XXBYTE_CFF_MODE_CFF || mode == XXBYTE_CFF_MODE_CFF2;
}

const cff_opdef *xxbyte_cff_operator(uint32_t mode, uint32_t opcode)
{
    uint32_t index = 0;
    const cff_opdef *def;

    if (opcode < 32) {
        index = xxbyte_cff_one_byte[opcode];
    } else if ((opcode & 0xFF00u) == 0x0C00u) {
        index = xxbyte_cff_escape[opcode & 0xFFu];
    }
    if (index == 0 || !cff_mode_ok(mode)) {
        return NULL;
    }
    def = &xxbyte_cff_operators[index - 1];
    return (def->modes & (mode == XXBYTE_CFF_MODE_CFF ? 1u : 2u)) != 0 ? def : NULL;
}

static void add(xxbyte_instruction *insn, uint8_t type, uint16_t flags, uint32_t size, int64_t value)
{
    xxbyte_operand *op = &insn->operands[insn->operand_count++];
    op->type = type;
    op->flags = flags;
    op->size = size;
    op->value = value;
}

xxbyte_status xxbyte_cff_decode_insn(uint32_t mode, const xxbyte_cff_context *context, const uint8_t *code, size_t size, uint64_t address,
                                     xxbyte_instruction *insn)
{
    uint32_t b0;
    const cff_opdef *def;

    (void)address;
    if (size == 0) {
        return XXBYTE_STATUS_END_OF_INPUT;
    }
    b0 = code[0];
    insn->opcode = b0;
    if (b0 >= 32 && b0 <= 246) {
        insn->size = 1;
        insn->id = CFF_ID_INT;
        insn->mnemonic = "int";
        add(insn, XXBYTE_OPERAND_IMMEDIATE, XXBYTE_OPERAND_FLAG_SIGNED, 1, (int64_t)b0 - 139);
        return XXBYTE_STATUS_OK;
    }
    if (b0 >= 247 && b0 <= 254) {
        int64_t v;
        if (size < 2) {
            return XXBYTE_STATUS_TRUNCATED;
        }
        v = b0 <= 250 ? ((int64_t)b0 - 247) * 256 + code[1] + 108 : -((int64_t)b0 - 251) * 256 - code[1] - 108;
        insn->size = 2;
        insn->id = CFF_ID_INT;
        insn->mnemonic = "int";
        add(insn, XXBYTE_OPERAND_IMMEDIATE, XXBYTE_OPERAND_FLAG_SIGNED, 2, v);
        return XXBYTE_STATUS_OK;
    }
    if (b0 == 28) {
        if (size < 3) {
            return XXBYTE_STATUS_TRUNCATED;
        }
        insn->size = 3;
        insn->id = CFF_ID_SHORTINT;
        insn->mnemonic = "shortint";
        add(insn, XXBYTE_OPERAND_IMMEDIATE, XXBYTE_OPERAND_FLAG_SIGNED, 2, (int64_t)(int16_t)(uint16_t)(((uint32_t)code[1] << 8) | code[2]));
        return XXBYTE_STATUS_OK;
    }
    if (b0 == 255) {
        uint32_t raw;
        if (size < 5) {
            return XXBYTE_STATUS_TRUNCATED;
        }
        raw = ((uint32_t)code[1] << 24) | ((uint32_t)code[2] << 16) | ((uint32_t)code[3] << 8) | code[4];
        insn->size = 5;
        insn->id = CFF_ID_FIXED;
        insn->mnemonic = "fixed";
        add(insn, XXBYTE_OPERAND_IMMEDIATE, XXBYTE_OPERAND_FLAG_SIGNED | XXBYTE_CFF_OPERAND_FLAG_FIXED, 4, (int64_t)(int32_t)raw);
        return XXBYTE_STATUS_OK;
    }
    if (b0 == 12) {
        if (size < 2) {
            return XXBYTE_STATUS_TRUNCATED;
        }
        def = xxbyte_cff_operator(mode, 0x0C00u | code[1]);
        if (def == NULL) {
            return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
        insn->opcode = 0x0C00u | code[1];
        insn->size = 2;
    } else {
        def = xxbyte_cff_operator(mode, b0);
        if (def == NULL) {
            return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
        insn->size = 1;
        if (b0 == 19 || b0 == 20) {
            uint32_t n = context != NULL ? context->mask_bytes : 0;
            if (size - 1 < n) {
                return XXBYTE_STATUS_TRUNCATED;
            }
            insn->size = 1 + n;
            if (n != 0) {
                add(insn, XXBYTE_OPERAND_BYTES, 0, n, 1);
            }
        }
    }
    insn->id = def->id;
    insn->mnemonic = def->name;
    insn->group = def->group;
    return XXBYTE_STATUS_OK;
}

static xxbyte_status cff_check_mode(uint32_t mode)
{
    return cff_mode_ok(mode) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static xxbyte_status cff_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    return xxbyte_cff_decode_insn(mode, (const xxbyte_cff_context *)context, code, code_size, address, insn);
}

/* ---- 16.16 text ---- */

/* x = num / 2^shift (num < 2^49), rounded to digits decimals, half to
 * even, as "%.Nf" prints an exact binary value; returns the length. */
static size_t exact_fixed(uint64_t num, unsigned shift, unsigned digits, char *out)
{
    static const uint64_t pow10[9] = {1, 10, 100, 1000, 10000, 100000, 1000000, 10000000, 100000000};
    uint64_t mask = (UINT64_C(1) << shift) - 1, whole = num >> shift, scaled = (num & mask) * pow10[digits];
    uint64_t q = scaled >> shift, rem = scaled & mask, half = UINT64_C(1) << (shift - 1);
    size_t n;
    unsigned i;
    char tmp[24];

    if (rem > half || (rem == half && (q & 1u))) {
        ++q;
        if (q == pow10[digits]) {
            q = 0;
            ++whole;
        }
    }
    n = 0;
    do {
        tmp[n++] = (char)('0' + whole % 10);
        whole /= 10;
    } while (whole);
    for (i = 0; i < n; ++i) {
        out[i] = tmp[n - 1 - i];
    }
    if (digits) {
        out[n++] = '.';
        for (i = digits; i-- > 0;) {
            out[n + i] = (char)('0' + q % 10);
            q /= 10;
        }
        n += digits;
    }
    out[n] = 0;
    return n;
}

size_t xxbyte_cff_format_fixed(int32_t fixed, char *buffer, size_t buffer_size)
{
    char text[32], lo[24], hi[24];
    size_t n = 0, len;
    uint64_t a = fixed < 0 ? (uint64_t)(-(int64_t)fixed) : (uint64_t)fixed;

    if (fixed == 0) {
        memcpy(text, "0.0", 4);
        n = 3;
    } else {
        if (fixed < 0) {
            text[n++] = '-';
        }
        if ((a & 0xFFFFu) == 0) {
            /* an integer: its digits and ".0" */
            uint64_t whole = a >> 16;
            char tmp[24];
            size_t k = 0;
            do {
                tmp[k++] = (char)('0' + whole % 10);
                whole /= 10;
            } while (whole);
            while (k) {
                text[n++] = tmp[--k];
            }
            memcpy(text + n, ".0", 3);
            n += 2;
        } else {
            /* the first decimal where value - 2^-17 and value + 2^-17
             * differ at 8 decimals gives the number of decimals */
            size_t i, period, l1 = exact_fixed(2 * a - 1, 17, 8, lo), l2 = exact_fixed(2 * a + 1, 17, 8, hi);
            (void)l2;
            for (i = 0; i < l1 && lo[i] == hi[i]; ++i) {
            }
            for (period = 0; lo[period] != '.'; ++period) {
            }
            n += exact_fixed(a, 16, (unsigned)(i - period), text + n);
        }
    }
    len = n;
    if (buffer != NULL && buffer_size != 0) {
        size_t copy = len < buffer_size ? len : buffer_size - 1;
        memcpy(buffer, text, copy);
        buffer[copy] = 0;
    }
    return len;
}

#define FIXED_DIGITS 600

xxbyte_status xxbyte_cff_parse_fixed(const char *text, int32_t *fixed)
{
    uint8_t d[FIXED_DIGITS + 8];
    size_t n = 0, i;
    long frac = 0, exp = 0, places;
    int neg = 0, any = 0, dot = 0;
    const char *s = text;
    uint64_t q = 0;
    int above = 0, tie = 1, nonzero = 0;

    if (text == NULL || fixed == NULL) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    if (*s == '+' || *s == '-') {
        neg = *s++ == '-';
    }
    for (;; ++s) {
        if (*s >= '0' && *s <= '9') {
            any = 1;
            if (n == 0 && *s == '0') {
                if (dot) {
                    ++frac;
                }
                continue;
            }
            if (n >= FIXED_DIGITS) {
                return XXBYTE_STATUS_INVALID_ARGUMENT;
            }
            d[n++] = (uint8_t)(*s - '0');
            if (dot) {
                ++frac;
            }
        } else if (*s == '.' && !dot) {
            dot = 1;
        } else {
            break;
        }
    }
    if (!any) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    if (*s == 'e' || *s == 'E') {
        int eneg = 0, edigits = 0;
        ++s;
        if (*s == '+' || *s == '-') {
            eneg = *s++ == '-';
        }
        for (; *s >= '0' && *s <= '9'; ++s, ++edigits) {
            if (exp < 100000) {
                exp = exp * 10 + (*s - '0');
            }
        }
        if (!edigits) {
            return XXBYTE_STATUS_INVALID_ARGUMENT;
        }
        if (eneg) {
            exp = -exp;
        }
    }
    if (*s != 0) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    if (n == 0) {
        *fixed = 0;
        return XXBYTE_STATUS_OK;
    }
    /* value = digits * 10^-places */
    places = frac - exp;
    if (places < 0) {
        if ((long)n - places > 12) {
            return XXBYTE_STATUS_INVALID_ARGUMENT;
        }
        while (places < 0) {
            d[n++] = 0;
            ++places;
        }
    }
    if (places > FIXED_DIGITS) {
        /* below 10^-600: rounds to 0 */
        *fixed = 0;
        return XXBYTE_STATUS_OK;
    }
    /* digits * 65536 */
    {
        uint32_t carry = 0;
        for (i = n; i-- > 0;) {
            uint32_t v = (uint32_t)d[i] * 65536u + carry;
            d[i] = (uint8_t)(v % 10);
            carry = v / 10;
        }
        while (carry) {
            if (n >= sizeof(d)) {
                return XXBYTE_STATUS_INVALID_ARGUMENT;
            }
            memmove(d + 1, d, n);
            d[0] = (uint8_t)(carry % 10);
            carry /= 10;
            ++n;
        }
    }
    /* integer part: the digits before the last `places` */
    for (i = 0; (long)i < (long)n - places; ++i) {
        if (q > UINT64_C(0xFFFFFFFF)) {
            return XXBYTE_STATUS_INVALID_ARGUMENT;
        }
        q = q * 10 + d[i];
    }
    /* fraction against one half */
    if ((long)n - places >= 0 && places > 0) {
        size_t first = (size_t)((long)n - places);
        for (i = first; i < n; ++i) {
            if (d[i] != 0) {
                nonzero = 1;
            }
        }
        if (d[first] > 5) {
            above = 1;
            tie = 0;
        } else if (d[first] < 5) {
            tie = 0;
        } else {
            for (i = first + 1; i < n; ++i) {
                if (d[i] != 0) {
                    above = 1;
                    tie = 0;
                    break;
                }
            }
        }
    } else if (places > 0) {
        /* fewer digits than places: the fraction is below 0.1 */
        nonzero = 1;
        tie = 0;
    } else {
        tie = 0;
    }
    (void)nonzero;
    if (neg) {
        uint64_t m = q + (above ? 1u : 0u);
        if (m > UINT64_C(0x80000000)) {
            return XXBYTE_STATUS_INVALID_ARGUMENT;
        }
        *fixed = (int32_t)(-(int64_t)m);
    } else {
        uint64_t m = q + ((above || tie) ? 1u : 0u);
        if (m > UINT64_C(0x7FFFFFFF)) {
            return XXBYTE_STATUS_INVALID_ARGUMENT;
        }
        *fixed = (int32_t)m;
    }
    return XXBYTE_STATUS_OK;
}

/* ---- formatting ---- */

static int cff_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    const xxbyte_operand *op;

    if (insn->operand_count == 0) {
        return 1;
    }
    op = &insn->operands[0];
    if (op->type == XXBYTE_OPERAND_BYTES) {
        uint32_t i;
        if (!xxbyte_fmt_char(fmt, ' ')) {
            return 0;
        }
        for (i = 0; i < op->size; ++i) {
            uint8_t b = insn->code[op->value + i];
            int bit;
            for (bit = 7; bit >= 0; --bit) {
                if (!xxbyte_fmt_char(fmt, (b >> bit) & 1 ? '1' : '0')) {
                    return 0;
                }
            }
        }
        return 1;
    }
    if ((op->flags & XXBYTE_CFF_OPERAND_FLAG_FIXED) != 0) {
        char text[32];
        xxbyte_cff_format_fixed((int32_t)op->value, text, sizeof(text));
        return xxbyte_fmt_char(fmt, ' ') && xxbyte_fmt_str(fmt, text);
    }
    return xxbyte_fmt_printf(fmt, " %lld", (long long)op->value);
}

const xxbyte_family_ops xxbyte_cff_ops = {
    XXBYTE_FAMILY_CFF, XXBYTE_CFF_MODE_DEFAULT, cff_check_mode, cff_decode, NULL, cff_format_operands, NULL, xxbyte_cff_list_file,
};

const char *xxbyte_cff_operator_name(uint32_t mode, uint32_t opcode)
{
    const cff_opdef *def = xxbyte_cff_operator(mode, opcode);
    return def != NULL ? def->name : NULL;
}

int32_t xxbyte_cff_opcode_from_name(uint32_t mode, const char *name)
{
    uint32_t i;

    if (name == NULL || !cff_mode_ok(mode)) {
        return -1;
    }
    for (i = 0; i < CFF_OPERATOR_COUNT; ++i) {
        const cff_opdef *def = &xxbyte_cff_operators[i];
        const char *a = def->name, *b = name;
        if ((def->modes & (mode == XXBYTE_CFF_MODE_CFF ? 1u : 2u)) == 0) {
            continue;
        }
        for (; *a && *b; ++a, ++b) {
            char c = *b;
            if (c >= 'A' && c <= 'Z') {
                c = (char)(c - 'A' + 'a');
            }
            if (c != *a) {
                break;
            }
        }
        if (*a == 0 && *b == 0) {
            return (int32_t)def->opcode;
        }
    }
    return -1;
}

#else
typedef int xxbyte_cff_disabled;
#endif
