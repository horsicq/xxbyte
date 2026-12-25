/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Open Firmware FCode (IEEE Std 1275-1994): one token with its inline
 * operands per instruction. Token names: src/xxbyte_fcode_tables.c.
 */

#include "xxbyte_fcode_internal.h"

#if XXBYTE_USE_FCODE

static const xxbyte_fcode_tokinfo *fc_find(uint32_t fcode)
{
    uint32_t lo = 0, hi = xxbyte_fcode_token_total;

    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2u;
        if (xxbyte_fcode_tokens[mid].fcode == fcode) {
            return &xxbyte_fcode_tokens[mid];
        }
        if (xxbyte_fcode_tokens[mid].fcode < fcode) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return NULL;
}

const char *xxbyte_fcode_token_name(uint32_t fcode)
{
    const xxbyte_fcode_tokinfo *info = fc_find(fcode);
    return info != NULL ? info->name : NULL;
}

static int fc_ieq(const char *a, const char *b)
{
    for (; *a != '\0' && *b != '\0'; ++a, ++b) {
        char x = *a >= 'A' && *a <= 'Z' ? (char)(*a - 'A' + 'a') : *a;
        char y = *b >= 'A' && *b <= 'Z' ? (char)(*b - 'A' + 'a') : *b;
        if (x != y) {
            return 0;
        }
    }
    return *a == '\0' && *b == '\0';
}

int xxbyte_fcode_token_from_name(const char *name, uint32_t *fcode)
{
    uint32_t i;

    if (name == NULL || fcode == NULL) {
        return 0;
    }
    for (i = 0; i < xxbyte_fcode_token_total; ++i) {
        if (fc_ieq(name, xxbyte_fcode_tokens[i].name)) {
            *fcode = xxbyte_fcode_tokens[i].fcode;
            return 1;
        }
    }
    if (fc_ieq(name, "memory-test-issue")) {
        *fcode = 0x122u;
        return 1;
    }
    return 0;
}

uint32_t xxbyte_fcode_token_flags(uint32_t fcode)
{
    const xxbyte_fcode_tokinfo *info = fc_find(fcode);

    if (fcode > XXBYTE_FCODE_LAST) {
        return 0;
    }
    if (info != NULL) {
        return info->flags;
    }
    if (fcode >= 1u && fcode <= 0x0Fu) {
        return XXBYTE_FCODE_TOKF_RESERVED | XXBYTE_FCODE_TOKF_UNENCODABLE;
    }
    if (fcode >= XXBYTE_FCODE_FIRST_PROGRAM_DEFINED) {
        return XXBYTE_FCODE_TOKF_PROGRAM;
    }
    return fcode >= 0x600u ? XXBYTE_FCODE_TOKF_VENDOR : XXBYTE_FCODE_TOKF_RESERVED;
}

xxbyte_fcode_operands xxbyte_fcode_token_operands(uint32_t fcode)
{
    const xxbyte_fcode_tokinfo *info = fc_find(fcode);
    return info != NULL ? (xxbyte_fcode_operands)info->operands : XXBYTE_FCODE_OPERANDS_NONE;
}

uint32_t xxbyte_fcode_token_count(void)
{
    return xxbyte_fcode_token_total;
}

uint32_t xxbyte_fcode_token_at(uint32_t index)
{
    return index < xxbyte_fcode_token_total ? xxbyte_fcode_tokens[index].fcode : XXBYTE_FCODE_LAST + 1u;
}

uint32_t xxbyte_fcode_next_mode(uint32_t mode, uint32_t fcode)
{
    if ((fcode >= XXBYTE_FCODE_START0 && fcode <= XXBYTE_FCODE_START4) || fcode == XXBYTE_FCODE_OFFSET16) {
        return XXBYTE_FCODE_MODE_OFFSET16;
    }
    return fcode == XXBYTE_FCODE_VERSION1 ? XXBYTE_FCODE_MODE_OFFSET8 : mode;
}

const char *xxbyte_fcode_mode_name(uint32_t mode)
{
    return mode == XXBYTE_FCODE_MODE_OFFSET16 ? "offset16" : mode == XXBYTE_FCODE_MODE_OFFSET8 ? "offset8" : NULL;
}

xxbyte_status xxbyte_fcode_mode_from_name(const char *name, uint32_t *mode)
{
    if (name == NULL || mode == NULL) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    if (fc_ieq(name, "offset16") || fc_ieq(name, "16")) {
        *mode = XXBYTE_FCODE_MODE_OFFSET16;
        return XXBYTE_STATUS_OK;
    }
    if (fc_ieq(name, "offset8") || fc_ieq(name, "8")) {
        *mode = XXBYTE_FCODE_MODE_OFFSET8;
        return XXBYTE_STATUS_OK;
    }
    return XXBYTE_STATUS_UNSUPPORTED_MODE;
}

uint32_t xxbyte_fcode_checksum(const uint8_t *data, size_t size)
{
    uint32_t sum = 0;
    size_t i;

    if (data == NULL) {
        return 0;
    }
    for (i = 0; i < size; ++i) {
        sum = (sum + data[i]) & 0xFFFFu;
    }
    return sum;
}

static int fc_is_start(uint8_t b)
{
    return (b >= XXBYTE_FCODE_START0 && b <= XXBYTE_FCODE_START4) || b == XXBYTE_FCODE_VERSION1;
}

xxbyte_status xxbyte_fcode_read_header(const uint8_t *data, size_t size, xxbyte_fcode_header *header)
{
    if (header == NULL || (data == NULL && size != 0)) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    memset(header, 0, sizeof(*header));
    if (size == 0) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    if (!fc_is_start(data[0])) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    if (size < XXBYTE_FCODE_HEADER_SIZE) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    header->start = data[0];
    header->format = data[1];
    header->checksum = xxbyte_u16be(data + 2);
    header->length = xxbyte_u32be(data + 4);
    header->length_ok = header->length >= XXBYTE_FCODE_HEADER_SIZE && header->length <= size;
    if (header->length >= XXBYTE_FCODE_HEADER_SIZE) {
        uint64_t body = (uint64_t)header->length - XXBYTE_FCODE_HEADER_SIZE;
        if (body > size - XXBYTE_FCODE_HEADER_SIZE) {
            body = size - XXBYTE_FCODE_HEADER_SIZE;
        }
        header->body_size = (uint32_t)body;
    }
    header->computed_checksum = xxbyte_fcode_checksum(data + XXBYTE_FCODE_HEADER_SIZE, header->body_size);
    header->checksum_ok = header->length_ok && header->computed_checksum == header->checksum;
    return XXBYTE_STATUS_OK;
}

static xxbyte_status fc_check_mode(uint32_t mode)
{
    return mode <= XXBYTE_FCODE_MODE_OFFSET8 ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

/* A token at code[0]: its FCode number and size (1 or 2). */
static xxbyte_status fc_token(const uint8_t *code, size_t size, uint32_t *fcode, uint32_t *length)
{
    if (size == 0) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    if (code[0] >= 0x01u && code[0] <= 0x0Fu) {
        if (size < 2) {
            return XXBYTE_STATUS_TRUNCATED;
        }
        *fcode = ((uint32_t)code[0] << 8) | code[1];
        *length = 2;
        return XXBYTE_STATUS_OK;
    }
    *fcode = code[0];
    *length = 1;
    return XXBYTE_STATUS_OK;
}

static xxbyte_status fc_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    const xxbyte_fcode_tokinfo *info;
    uint32_t fcode = 0, at = 0, other = 0, length = 0;
    xxbyte_status status;
    xxbyte_operand *o;

    (void)context;
    status = fc_token(code, code_size, &fcode, &at);
    if (status != XXBYTE_STATUS_OK) {
        return status;
    }
    info = fc_find(fcode);
    insn->opcode = fcode;
    insn->id = fcode + 1u;
    if (info == NULL) {
        insn->mnemonic = "token";
        insn->group = fcode >= XXBYTE_FCODE_FIRST_PROGRAM_DEFINED ? XXBYTE_GROUP_CALL : XXBYTE_GROUP_NONE;
        o = xxbyte_add_index(insn, (xxbyte_index_kind)XXBYTE_FCODE_INDEX_TOKEN, at, (int64_t)fcode);
        o->flags |= XXBYTE_OPERAND_FLAG_IMPLICIT;
        insn->size = at;
        return XXBYTE_STATUS_OK;
    }
    insn->mnemonic = info->name;
    insn->group = info->group;
    switch ((xxbyte_fcode_operands)info->operands) {
        case XXBYTE_FCODE_OPERANDS_NONE:
            break;
        case XXBYTE_FCODE_OPERANDS_LITERAL:
            if (code_size - at < 4) {
                return XXBYTE_STATUS_TRUNCATED;
            }
            (void)xxbyte_add_operand(insn, XXBYTE_OPERAND_IMMEDIATE, 4, (int64_t)xxbyte_u32be(code + at));
            at += 4;
            break;
        case XXBYTE_FCODE_OPERANDS_TOKEN:
            status = fc_token(code + at, code_size - at, &other, &length);
            if (status != XXBYTE_STATUS_OK) {
                return status;
            }
            (void)xxbyte_add_index(insn, (xxbyte_index_kind)XXBYTE_FCODE_INDEX_TOKEN, length, (int64_t)other);
            at += length;
            break;
        case XXBYTE_FCODE_OPERANDS_STRING:
        case XXBYTE_FCODE_OPERANDS_NAMED_TOKEN:
            if (code_size - at < 1 || code_size - at - 1u < code[at]) {
                return XXBYTE_STATUS_TRUNCATED;
            }
            (void)xxbyte_add_operand(insn, XXBYTE_OPERAND_BYTES, code[at], (int64_t)at + 1);
            at += 1u + code[at];
            if (info->operands == XXBYTE_FCODE_OPERANDS_STRING) {
                break;
            }
            /* fall through */
        case XXBYTE_FCODE_OPERANDS_NEW_TOKEN:
            /* the new FCode number is read as b(') reads one: a token */
            status = fc_token(code + at, code_size - at, &other, &length);
            if (status != XXBYTE_STATUS_OK) {
                return status;
            }
            (void)xxbyte_add_index(insn, (xxbyte_index_kind)XXBYTE_FCODE_INDEX_TOKEN, length, (int64_t)other);
            at += length;
            break;
        case XXBYTE_FCODE_OPERANDS_OFFSET: {
            int64_t offset;
            uint32_t width = mode == XXBYTE_FCODE_MODE_OFFSET8 ? 1u : 2u;
            if (code_size - at < width) {
                return XXBYTE_STATUS_TRUNCATED;
            }
            offset = width == 1 ? (int64_t)(int8_t)code[at] : (int64_t)(int16_t)xxbyte_u16be(code + at);
            o = xxbyte_add_operand(insn, XXBYTE_OPERAND_BRANCH, width, (int64_t)(address + at + (uint64_t)offset));
            o->extra = width == 1 ? code[at] : xxbyte_u16be(code + at);
            at += width;
            break;
        }
        case XXBYTE_FCODE_OPERANDS_HEADER:
            if (code_size < XXBYTE_FCODE_HEADER_SIZE) {
                return XXBYTE_STATUS_TRUNCATED;
            }
            (void)xxbyte_add_operand(insn, XXBYTE_OPERAND_IMMEDIATE, 1, code[1]);
            (void)xxbyte_add_operand(insn, XXBYTE_OPERAND_IMMEDIATE, 2, xxbyte_u16be(code + 2));
            (void)xxbyte_add_operand(insn, XXBYTE_OPERAND_IMMEDIATE, 4, (int64_t)xxbyte_u32be(code + 4));
            at = XXBYTE_FCODE_HEADER_SIZE;
            break;
    }
    insn->size = at;
    return XXBYTE_STATUS_OK;
}

static int fc_string(const xxbyte_instruction *insn, const xxbyte_operand *o, xxbyte_fmt *fmt)
{
    static const char digits[] = "0123456789abcdef";
    uint32_t i;

    if (insn->code == NULL || !xxbyte_fmt_char(fmt, '"')) {
        return 0;
    }
    for (i = 0; i < o->size; ++i) {
        uint8_t c = insn->code[(size_t)o->value + i];
        if (c == '"' || c == '\\') {
            if (!xxbyte_fmt_char(fmt, '\\') || !xxbyte_fmt_char(fmt, (char)c)) {
                return 0;
            }
        } else if (c >= 0x20u && c <= 0x7Eu) {
            if (!xxbyte_fmt_char(fmt, (char)c)) {
                return 0;
            }
        } else if (!xxbyte_fmt_str(fmt, "\\x") || !xxbyte_fmt_char(fmt, digits[c >> 4]) || !xxbyte_fmt_char(fmt, digits[c & 15u])) {
            return 0;
        }
    }
    return xxbyte_fmt_char(fmt, '"');
}

static int fc_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    uint32_t i;

    for (i = 0; i < insn->operand_count; ++i) {
        const xxbyte_operand *o = &insn->operands[i];
        int resolved;

        if (!xxbyte_fmt_str(fmt, i == 0 ? " " : ", ")) {
            return 0;
        }
        switch (o->type) {
            case XXBYTE_OPERAND_BYTES:
                if (!fc_string(insn, o, fmt)) {
                    return 0;
                }
                break;
            case XXBYTE_OPERAND_INDEX:
            case XXBYTE_OPERAND_BRANCH:
                resolved = xxbyte_fmt_resolve(fmt, insn, i);
                if (resolved < 0) {
                    return 0;
                }
                if (resolved > 0) {
                    break;
                }
                if (o->type == XXBYTE_OPERAND_BRANCH) {
                    if (!xxbyte_fmt_printf(fmt, "0x%llx", (unsigned long long)o->value)) {
                        return 0;
                    }
                } else if (!xxbyte_fmt_printf(fmt, "0x%03x", (unsigned)o->value)) {
                    return 0;
                }
                break;
            default:
                if (!xxbyte_fmt_printf(fmt, o->size == 1 ? "0x%02x" : o->size == 2 ? "0x%04x" : "0x%08x", (unsigned)o->value)) {
                    return 0;
                }
                break;
        }
    }
    return 1;
}

const xxbyte_family_ops xxbyte_fcode_ops = {
    XXBYTE_FAMILY_FCODE, XXBYTE_FCODE_MODE_DEFAULT, fc_check_mode, fc_decode, NULL, fc_format_operands, NULL, xxbyte_fcode_list_file,
};

#endif
