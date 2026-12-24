/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Bitcoin Script: one opcode (with its push data) per instruction, the
 * script analysis (templates, sigops, push rules) after Bitcoin Core's
 * definitions (MIT; facts only), and the opcode names of
 * src/xxbyte_btcscript_tables.c.
 */

#include "xxbyte_btcscript_internal.h"

#if XXBYTE_USE_BTCSCRIPT

static const xxbyte_btcscript_opinfo *bs_table(uint32_t mode)
{
    return mode == XXBYTE_BTCSCRIPT_MODE_TAPSCRIPT ? xxbyte_btcscript_tapscript : xxbyte_btcscript_base;
}

const char *xxbyte_btcscript_opcode_name(uint32_t mode, uint8_t opcode)
{
    return mode <= XXBYTE_BTCSCRIPT_MODE_TAPSCRIPT ? bs_table(mode)[opcode].name : NULL;
}

uint32_t xxbyte_btcscript_opcode_flags(uint32_t mode, uint8_t opcode)
{
    return mode <= XXBYTE_BTCSCRIPT_MODE_TAPSCRIPT ? bs_table(mode)[opcode].flags : 0u;
}

static int bs_ieq(const char *a, const char *b)
{
    for (; *a != '\0' && *b != '\0'; ++a, ++b) {
        char x = *a >= 'a' && *a <= 'z' ? (char)(*a - 'a' + 'A') : *a;
        char y = *b >= 'a' && *b <= 'z' ? (char)(*b - 'a' + 'A') : *b;
        if (x != y) {
            return 0;
        }
    }
    return *a == '\0' && *b == '\0';
}

/* "PREFIX<decimal>" with the number in lo..hi. */
static int bs_numbered(const char *name, const char *prefix, unsigned lo, unsigned hi, unsigned *value)
{
    size_t n = strlen(prefix), i;
    unsigned v = 0;

    for (i = 0; i < n; ++i) {
        char c = name[i] >= 'a' && name[i] <= 'z' ? (char)(name[i] - 'a' + 'A') : name[i];
        if (c != prefix[i]) {
            return 0;
        }
    }
    if (name[n] == '\0' || (name[n] == '0' && name[n + 1] != '\0')) {
        return 0;
    }
    for (i = n; name[i] != '\0'; ++i) {
        if (name[i] < '0' || name[i] > '9' || i - n > 3) {
            return 0;
        }
        v = v * 10u + (unsigned)(name[i] - '0');
    }
    if (v < lo || v > hi) {
        return 0;
    }
    *value = v;
    return 1;
}

int xxbyte_btcscript_opcode_from_name(uint32_t mode, const char *name, uint8_t *opcode)
{
    static const struct {
        const char *name;
        uint8_t op;
    } aliases[] = {
        {"OP_FALSE", 0x00}, {"OP_TRUE", 0x51}, {"OP_NOP2", 0xB1}, {"OP_NOP3", 0xB2}, {"OP_CLTV", 0xB1}, {"OP_CSV", 0xB2},
    };
    unsigned v;
    size_t i;

    if (name == NULL || opcode == NULL || mode > XXBYTE_BTCSCRIPT_MODE_TAPSCRIPT) {
        return 0;
    }
    for (i = 0; i < 256; ++i) {
        if (bs_ieq(name, bs_table(mode)[i].name)) {
            *opcode = (uint8_t)i;
            return 1;
        }
    }
    for (i = 0; i < sizeof(aliases) / sizeof(aliases[0]); ++i) {
        if (bs_ieq(name, aliases[i].name)) {
            *opcode = aliases[i].op;
            return 1;
        }
    }
    if (bs_numbered(name, "OP_UNKNOWN", 0, 255, &v)) {
        *opcode = (uint8_t)v;
        return 1;
    }
    if (mode == XXBYTE_BTCSCRIPT_MODE_TAPSCRIPT) {
        for (i = 0; i < 256; ++i) {
            if (bs_ieq(name, xxbyte_btcscript_base[i].name)) {
                *opcode = (uint8_t)i;
                return 1;
            }
        }
    }
    return 0;
}

const char *xxbyte_btcscript_mode_name(uint32_t mode)
{
    return mode == XXBYTE_BTCSCRIPT_MODE_BASE ? "base" : mode == XXBYTE_BTCSCRIPT_MODE_TAPSCRIPT ? "tapscript" : NULL;
}

xxbyte_status xxbyte_btcscript_mode_from_name(const char *name, uint32_t *mode)
{
    static const char *const base[] = {"base", "legacy", "segwit", "p2sh", "p2wsh"};
    size_t i;

    if (name == NULL || mode == NULL) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    for (i = 0; i < sizeof(base) / sizeof(base[0]); ++i) {
        if (bs_ieq(name, base[i])) {
            *mode = XXBYTE_BTCSCRIPT_MODE_BASE;
            return XXBYTE_STATUS_OK;
        }
    }
    if (bs_ieq(name, "tapscript") || bs_ieq(name, "tapleaf")) {
        *mode = XXBYTE_BTCSCRIPT_MODE_TAPSCRIPT;
        return XXBYTE_STATUS_OK;
    }
    return XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static xxbyte_status bs_check_mode(uint32_t mode)
{
    return mode <= XXBYTE_BTCSCRIPT_MODE_TAPSCRIPT ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

/* One opcode: header size and data length, or TRUNCATED. */
static xxbyte_status bs_op(const uint8_t *code, size_t size, uint32_t *header, uint64_t *length)
{
    uint8_t op = code[0];

    *header = 1;
    *length = 0;
    if (op <= 0x4Bu) {
        *length = op;
    } else if (op == XXBYTE_BTCSCRIPT_OP_PUSHDATA1) {
        if (size < 2) {
            return XXBYTE_STATUS_TRUNCATED;
        }
        *header = 2;
        *length = code[1];
    } else if (op == XXBYTE_BTCSCRIPT_OP_PUSHDATA2) {
        if (size < 3) {
            return XXBYTE_STATUS_TRUNCATED;
        }
        *header = 3;
        *length = xxbyte_u16le(code + 1);
    } else if (op == XXBYTE_BTCSCRIPT_OP_PUSHDATA4) {
        if (size < 5) {
            return XXBYTE_STATUS_TRUNCATED;
        }
        *header = 5;
        *length = xxbyte_u32le(code + 1);
    }
    if (*length > size - *header) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    return XXBYTE_STATUS_OK;
}

static xxbyte_status bs_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    const xxbyte_btcscript_opinfo *info = &bs_table(mode)[code[0]];
    uint32_t header = 1;
    uint64_t length = 0;
    xxbyte_status status;
    uint8_t op = code[0];
    xxbyte_operand *o;

    (void)context;
    (void)address;
    status = bs_op(code, code_size, &header, &length);
    if (status != XXBYTE_STATUS_OK) {
        return status;
    }
    if (length > 0xFFFFFFFFu - header) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    insn->size = header + (uint32_t)length;
    insn->opcode = op;
    insn->id = (uint32_t)op + 1u;
    insn->mnemonic = info->name;
    insn->group = info->group;
    if (op >= XXBYTE_BTCSCRIPT_OP_PUSHDATA1 && op <= XXBYTE_BTCSCRIPT_OP_PUSHDATA4) {
        (void)xxbyte_add_operand(insn, XXBYTE_OPERAND_IMMEDIATE, header - 1u, (int64_t)length);
    }
    if (op >= 1 && op <= XXBYTE_BTCSCRIPT_OP_PUSHDATA4) {
        (void)xxbyte_add_operand(insn, XXBYTE_OPERAND_BYTES, (uint32_t)length, (int64_t)header);
    } else if ((info->flags & XXBYTE_BTCSCRIPT_OPF_NUMBER) != 0) {
        o = xxbyte_add_operand(insn, XXBYTE_OPERAND_IMMEDIATE, 0, op == XXBYTE_BTCSCRIPT_OP_1NEGATE ? -1 : (int64_t)(op - 0x50u));
        o->flags |= XXBYTE_OPERAND_FLAG_IMPLICIT | XXBYTE_OPERAND_FLAG_SIGNED;
    }
    return XXBYTE_STATUS_OK;
}

static int bs_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    static const char digits[] = "0123456789abcdef";
    uint32_t i;
    const xxbyte_operand *data = NULL;

    for (i = 0; i < insn->operand_count; ++i) {
        if (insn->operands[i].type == XXBYTE_OPERAND_BYTES) {
            data = &insn->operands[i];
        }
    }
    if (data == NULL || data->size == 0) {
        return 1;
    }
    if (insn->code == NULL || !xxbyte_fmt_char(fmt, ' ')) {
        return 0;
    }
    for (i = 0; i < data->size; ++i) {
        uint8_t b = insn->code[(size_t)data->value + i];
        if (!xxbyte_fmt_char(fmt, digits[b >> 4]) || !xxbyte_fmt_char(fmt, digits[b & 15u])) {
            return 0;
        }
    }
    return 1;
}

/* Core CheckMinimalPush. */
static int bs_minimal(uint8_t op, const uint8_t *data, uint64_t length)
{
    if (length == 0) {
        return op == XXBYTE_BTCSCRIPT_OP_0;
    }
    if (length == 1 && data[0] >= 1 && data[0] <= 16) {
        return 0;
    }
    if (length == 1 && data[0] == 0x81) {
        return 0;
    }
    if (length <= 75) {
        return op == length;
    }
    if (length <= 255) {
        return op == XXBYTE_BTCSCRIPT_OP_PUSHDATA1;
    }
    if (length <= 65535) {
        return op == XXBYTE_BTCSCRIPT_OP_PUSHDATA2;
    }
    return 1;
}

/* Core CPubKey::ValidSize. */
static int bs_key_size(const uint8_t *data, uint64_t length)
{
    if (length == 0) {
        return 0;
    }
    if (data[0] == 2 || data[0] == 3) {
        return length == 33;
    }
    if (data[0] == 4 || data[0] == 6 || data[0] == 7) {
        return length == 65;
    }
    return 0;
}

/* Core GetScriptNumber: OP_1..OP_16, or a minimal push of a minimal
 * CScriptNum of up to 4 bytes, in lo..hi. */
static int bs_script_number(uint8_t op, const uint8_t *data, uint64_t length, int64_t lo, int64_t hi, int64_t *value)
{
    int64_t v = 0;
    uint64_t i;

    if (op >= XXBYTE_BTCSCRIPT_OP_1 && op <= XXBYTE_BTCSCRIPT_OP_16) {
        v = op - 0x50;
    } else if (op <= XXBYTE_BTCSCRIPT_OP_PUSHDATA4) {
        if (!bs_minimal(op, data, length) || length > 4) {
            return 0;
        }
        if (length > 0 && (data[length - 1] & 0x7Fu) == 0 && (length <= 1 || (data[length - 2] & 0x80u) == 0)) {
            return 0;
        }
        for (i = 0; i < length; ++i) {
            v |= (int64_t)data[i] << (8u * i);
        }
        if (length > 0 && (data[length - 1] & 0x80u) != 0) {
            v = -(v & ~((int64_t)0x80 << (8u * (length - 1))));
        }
    } else {
        return 0;
    }
    if (v < lo || v > hi) {
        return 0;
    }
    *value = v;
    return 1;
}

static int bs_multisig(const uint8_t *s, size_t size, uint32_t *required, uint32_t *keys)
{
    size_t at = 0;
    uint32_t header = 1;
    uint64_t length = 0;
    int64_t m = 0, n = 0;
    uint32_t count = 0;

    if (size < 1 || s[size - 1] != XXBYTE_BTCSCRIPT_OP_CHECKMULTISIG) {
        return 0;
    }
    if (bs_op(s, size, &header, &length) != XXBYTE_STATUS_OK || !bs_script_number(s[0], s + header, length, 1, 20, &m)) {
        return 0;
    }
    at = header + (size_t)length;
    for (;;) {
        if (at >= size || bs_op(s + at, size - at, &header, &length) != XXBYTE_STATUS_OK) {
            return 0;
        }
        if (s[at] > XXBYTE_BTCSCRIPT_OP_PUSHDATA4 || !bs_key_size(s + at + header, length)) {
            break;
        }
        ++count;
        at += header + (size_t)length;
    }
    if (!bs_script_number(s[at], s + at + header, length, m, 20, &n) || count != (uint32_t)n) {
        return 0;
    }
    at += header + (size_t)length;
    if (at + 1 != size) {
        return 0;
    }
    *required = (uint32_t)m;
    *keys = (uint32_t)n;
    return 1;
}

const char *xxbyte_btcscript_type_name(xxbyte_btcscript_type type)
{
    static const char *const names[] = {"NONSTANDARD", "P2PK", "P2PKH", "P2SH", "MULTISIG", "NULL_DATA", "P2WPKH", "P2WSH", "P2TR", "P2A", "WITNESS_UNKNOWN"};
    return (unsigned)type < sizeof(names) / sizeof(names[0]) ? names[type] : names[0];
}

/* Core IsPushOnly from offset at. */
static int bs_push_only(const uint8_t *s, size_t size, size_t at)
{
    while (at < size) {
        uint32_t header;
        uint64_t length;
        if (bs_op(s + at, size - at, &header, &length) != XXBYTE_STATUS_OK || s[at] > XXBYTE_BTCSCRIPT_OP_16) {
            return 0;
        }
        at += header + (size_t)length;
    }
    return 1;
}

xxbyte_status xxbyte_btcscript_analyze(uint32_t mode, const uint8_t *s, size_t size, xxbyte_btcscript_info *info)
{
    size_t at = 0;
    uint8_t last = 0xFF;
    int have_last = 0;

    if (info == NULL || (s == NULL && size != 0)) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    memset(info, 0, sizeof(*info));
    info->witness_version = -1;
    if (bs_check_mode(mode) != XXBYTE_STATUS_OK) {
        info->status = XXBYTE_STATUS_UNSUPPORTED_MODE;
        return info->status;
    }
    info->push_only = 1;
    info->minimal_pushes = 1;
    info->status = XXBYTE_STATUS_OK;
    while (at < size) {
        uint32_t header;
        uint64_t length;
        uint8_t op = s[at];
        uint32_t flags = bs_table(mode)[op].flags;
        if (bs_op(s + at, size - at, &header, &length) != XXBYTE_STATUS_OK) {
            info->status = XXBYTE_STATUS_TRUNCATED;
            info->push_only = 0;
            info->minimal_pushes = 0;
            break;
        }
        ++info->op_count;
        if (op > XXBYTE_BTCSCRIPT_OP_16) {
            info->push_only = 0;
            ++info->counted_ops;
        }
        if (op <= XXBYTE_BTCSCRIPT_OP_PUSHDATA4 && !bs_minimal(op, s + at + header, length)) {
            info->minimal_pushes = 0;
        }
        if (op == XXBYTE_BTCSCRIPT_OP_CHECKSIG || op == XXBYTE_BTCSCRIPT_OP_CHECKSIG + 1u) {
            ++info->sigops;
            ++info->sigops_accurate;
        } else if (op == XXBYTE_BTCSCRIPT_OP_CHECKMULTISIG || op == XXBYTE_BTCSCRIPT_OP_CHECKMULTISIG + 1u) {
            info->sigops += 20;
            info->sigops_accurate += have_last && last >= XXBYTE_BTCSCRIPT_OP_1 && last <= XXBYTE_BTCSCRIPT_OP_16 ? (uint32_t)(last - 0x50u) : 20u;
        }
        if ((flags & XXBYTE_BTCSCRIPT_OPF_SUCCESS) != 0) {
            ++info->success_count;
        }
        if ((flags & (XXBYTE_BTCSCRIPT_OPF_DISABLED | XXBYTE_BTCSCRIPT_OPF_ALWAYS_FAIL)) != 0) {
            ++info->disabled_count;
        }
        last = op;
        have_last = 1;
        at += header + (size_t)length;
    }
    info->end = at;
    info->unspendable = (size > 0 && s[0] == XXBYTE_BTCSCRIPT_OP_RETURN) || size > XXBYTE_BTCSCRIPT_MAX_SIZE;
    if (size >= 4 && size <= 42 && (s[0] == 0 || (s[0] >= XXBYTE_BTCSCRIPT_OP_1 && s[0] <= XXBYTE_BTCSCRIPT_OP_16)) && (size_t)s[1] + 2u == size) {
        info->witness_version = s[0] == 0 ? 0 : s[0] - 0x50;
        info->witness_program_size = s[1];
    }
    if (size == 23 && s[0] == 0xA9 && s[1] == 0x14 && s[22] == 0x87) {
        info->type = XXBYTE_BTCSCRIPT_P2SH;
    } else if (info->witness_version >= 0) {
        uint32_t n = info->witness_program_size;
        if (info->witness_version == 0 && n == 20) {
            info->type = XXBYTE_BTCSCRIPT_P2WPKH;
        } else if (info->witness_version == 0 && n == 32) {
            info->type = XXBYTE_BTCSCRIPT_P2WSH;
        } else if (info->witness_version == 1 && n == 32) {
            info->type = XXBYTE_BTCSCRIPT_P2TR;
        } else if (info->witness_version == 1 && n == 2 && s[2] == 0x4E && s[3] == 0x73) {
            info->type = XXBYTE_BTCSCRIPT_P2A;
        } else if (info->witness_version != 0) {
            info->type = XXBYTE_BTCSCRIPT_WITNESS_UNKNOWN;
        }
    } else if (size >= 1 && s[0] == XXBYTE_BTCSCRIPT_OP_RETURN && bs_push_only(s, size, 1)) {
        info->type = XXBYTE_BTCSCRIPT_NULL_DATA;
    } else if ((size == 67 && s[0] == 65 && s[66] == XXBYTE_BTCSCRIPT_OP_CHECKSIG && bs_key_size(s + 1, 65)) ||
               (size == 35 && s[0] == 33 && s[34] == XXBYTE_BTCSCRIPT_OP_CHECKSIG && bs_key_size(s + 1, 33))) {
        info->type = XXBYTE_BTCSCRIPT_P2PK;
    } else if (size == 25 && s[0] == 0x76 && s[1] == 0xA9 && s[2] == 0x14 && s[23] == 0x88 && s[24] == 0xAC) {
        info->type = XXBYTE_BTCSCRIPT_P2PKH;
    } else if (bs_multisig(s, size, &info->multisig_required, &info->multisig_keys)) {
        info->type = XXBYTE_BTCSCRIPT_MULTISIG;
    }
    return info->status;
}

static int bs_space(uint8_t c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

static int bs_hex(uint8_t c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

xxbyte_status xxbyte_btcscript_parse_hex(const uint8_t *text, size_t size, uint8_t *script, size_t capacity, size_t *script_size)
{
    size_t i = 0, digits = 0, n = 0;
    int high = -1;

    if (script_size != NULL) {
        *script_size = 0;
    }
    if ((text == NULL && size != 0) || (script == NULL && capacity != 0) || script_size == NULL) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    while (i < size && bs_space(text[i])) {
        ++i;
    }
    if (size - i >= 2 && text[i] == '0' && (text[i + 1] == 'x' || text[i + 1] == 'X')) {
        i += 2;
    }
    for (; i < size; ++i) {
        int v;
        if (bs_space(text[i])) {
            continue;
        }
        v = bs_hex(text[i]);
        if (v < 0) {
            return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
        ++digits;
        if (high < 0) {
            high = v;
            continue;
        }
        if (script != NULL) {
            if (n >= capacity) {
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
            script[n] = (uint8_t)((high << 4) | v);
        }
        ++n;
        high = -1;
    }
    if (digits == 0 || high >= 0) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    *script_size = n;
    return XXBYTE_STATUS_OK;
}

const xxbyte_family_ops xxbyte_btcscript_ops = {
    XXBYTE_FAMILY_BTCSCRIPT, XXBYTE_BTCSCRIPT_MODE_DEFAULT, bs_check_mode, bs_decode, NULL, bs_format_operands, NULL, xxbyte_btcscript_list_file,
};

#endif
