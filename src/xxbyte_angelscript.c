/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * AngelScript bytecode (2.39.0): the in-memory asDWORD encoding and the
 * encoding of saved-bytecode streams. The opcode set and argument kinds
 * are facts from the AngelScript SDK (angelscript.h asBCInfo, as_restore.cpp
 * asCWriter::WriteByteCode / WriteEncodedInt64; zlib licence, Andreas
 * Jonsson); no SDK code is used.
 */

#include "xxbyte_angelscript_internal.h"

#if XXBYTE_USE_ANGELSCRIPT

#include <ctype.h>
#include <math.h>

#define AS_MAX_TABLE 65536u

int xxbyte_as_mode_valid(uint32_t mode)
{
    return mode == XXBYTE_ANGELSCRIPT_MODE_STREAM || mode == (XXBYTE_ANGELSCRIPT_MODE_STREAM | XXBYTE_ANGELSCRIPT_MODE_STRIPPED) ||
           mode == XXBYTE_ANGELSCRIPT_MODE_MEM32 || mode == XXBYTE_ANGELSCRIPT_MODE_MEM64;
}

static xxbyte_status as_check_mode(uint32_t mode)
{
    return xxbyte_as_mode_valid(mode) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static size_t as_unit_size(uint32_t mode)
{
    return XXBYTE_AS_IS_STREAM(mode) ? 1u : 4u;
}

/* ---- encoded integers ---- */

static uint32_t enc_length(uint64_t magnitude)
{
    if (magnitude < (1u << 6)) return 1;
    if (magnitude < (1u << 13)) return 2;
    if (magnitude < (1u << 20)) return 3;
    if (magnitude < (1u << 27)) return 4;
    if (magnitude < ((uint64_t)1 << 34)) return 5;
    if (magnitude < ((uint64_t)1 << 41)) return 6;
    if (magnitude < ((uint64_t)1 << 48)) return 7;
    return 9;
}

xxbyte_status xxbyte_angelscript_read_encoded(const uint8_t *data, size_t size, int strict, int64_t *value, uint32_t *length)
{
    uint32_t b, n, i;
    uint64_t m;
    int negative;

    if (data == NULL || value == NULL || length == NULL) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    if (size == 0) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    b = data[0];
    negative = (b & 0x80u) != 0;
    b &= 0x7Fu;
    if (b == 0x7Fu) {
        n = 9;
        m = 0;
    } else if ((b & 0x7Eu) == 0x7Eu) {
        n = 7;
        m = b & 0x01u;
    } else if ((b & 0x7Cu) == 0x7Cu) {
        n = 6;
        m = b & 0x03u;
    } else if ((b & 0x78u) == 0x78u) {
        n = 5;
        m = b & 0x07u;
    } else if ((b & 0x70u) == 0x70u) {
        n = 4;
        m = b & 0x0Fu;
    } else if ((b & 0x60u) == 0x60u) {
        n = 3;
        m = b & 0x1Fu;
    } else if ((b & 0x40u) == 0x40u) {
        n = 2;
        m = b & 0x3Fu;
    } else {
        n = 1;
        m = b;
    }
    if (size < n) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    for (i = 1; i < n; ++i) {
        m = (m << 8) | data[i];
    }
    if (strict && negative && m == 0 && n == 1) {
        /* the writer's form of INT64_MIN (it negates the value first); the
         * engine's reader turns it into 0 */
        *value = INT64_MIN;
        *length = 1;
        return XXBYTE_STATUS_OK;
    }
    if (strict && (enc_length(m) != n || (negative && m == 0) || m > (uint64_t)INT64_MAX)) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    *value = negative ? (int64_t)(0 - m) : (int64_t)m;
    *length = n;
    return XXBYTE_STATUS_OK;
}

uint32_t xxbyte_angelscript_write_encoded(int64_t value, uint8_t *out)
{
    uint32_t sign = value < 0 ? 0x80u : 0u;
    uint64_t m = value < 0 ? 0 - (uint64_t)value : (uint64_t)value;
    uint32_t n, i;
    static const uint8_t form[10] = {0, 0x00, 0x40, 0x60, 0x70, 0x78, 0x7C, 0x7E, 0, 0x7F};

    if (out == NULL) {
        return 0;
    }
    if (m > (uint64_t)INT64_MAX) {
        /* INT64_MIN: the engine writes 0x80, which reads back as 0 */
        out[0] = 0x80;
        return 1;
    }
    n = enc_length(m);
    if (n == 9) {
        out[0] = (uint8_t)(0x7Fu | sign);
    } else {
        out[0] = (uint8_t)(form[n] | sign | (uint32_t)(m >> (8u * (n - 1u))));
    }
    for (i = 1; i < n; ++i) {
        out[i] = (uint8_t)(m >> (8u * (n - 1u - i)));
    }
    return n;
}

/* ---- tables ---- */

const char *xxbyte_angelscript_opcode_name(uint32_t opcode)
{
    return opcode < XXBYTE_ANGELSCRIPT_OPCODE_COUNT ? xxbyte_as_ops[opcode].name : NULL;
}

int32_t xxbyte_angelscript_opcode_from_name(const char *name)
{
    uint32_t i;

    if (name == NULL) {
        return -1;
    }
    for (i = 0; i < XXBYTE_ANGELSCRIPT_OPCODE_COUNT; ++i) {
        const char *a = name, *b = xxbyte_as_ops[i].name;
        while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
            ++a;
            ++b;
        }
        if (*a == 0 && *b == 0) {
            return (int32_t)i;
        }
    }
    return -1;
}

static uint32_t mem_size(const xxbyte_as_op *op, uint32_t ptr)
{
    uint32_t i, words = 0, big = 0;

    for (i = 0; i < op->count; ++i) {
        if (op->width[i] == 2) {
            ++words;
        } else {
            big += op->width[i] ? op->width[i] : ptr;
        }
    }
    return (words <= 1 ? 4u : 8u) + big;
}

xxbyte_status xxbyte_angelscript_opcode_layout(uint32_t opcode, xxbyte_angelscript_layout *layout)
{
    const xxbyte_as_op *op;
    uint32_t i;

    if (layout == NULL) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    memset(layout, 0, sizeof(*layout));
    if (opcode >= XXBYTE_ANGELSCRIPT_OPCODE_COUNT) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    op = &xxbyte_as_ops[opcode];
    layout->name = op->name;
    layout->count = op->count;
    for (i = 0; i < op->count; ++i) {
        layout->width[i] = op->width[i];
        layout->role[i] = op->role[i];
    }
    layout->mem_size[0] = mem_size(op, 4);
    layout->mem_size[1] = mem_size(op, 8);
    return XXBYTE_STATUS_OK;
}

const char *xxbyte_angelscript_mode_name(uint32_t mode)
{
    switch (mode) {
        case XXBYTE_ANGELSCRIPT_MODE_STREAM: return "stream";
        case XXBYTE_ANGELSCRIPT_MODE_STREAM | XXBYTE_ANGELSCRIPT_MODE_STRIPPED: return "stream-stripped";
        case XXBYTE_ANGELSCRIPT_MODE_MEM32: return "mem32";
        case XXBYTE_ANGELSCRIPT_MODE_MEM64: return "mem64";
        default: return NULL;
    }
}

xxbyte_status xxbyte_angelscript_mode_from_name(const char *name, uint32_t *mode)
{
    static const uint32_t modes[4] = {XXBYTE_ANGELSCRIPT_MODE_STREAM, XXBYTE_ANGELSCRIPT_MODE_STREAM | XXBYTE_ANGELSCRIPT_MODE_STRIPPED,
                                      XXBYTE_ANGELSCRIPT_MODE_MEM32, XXBYTE_ANGELSCRIPT_MODE_MEM64};
    uint32_t i;

    if (name == NULL || mode == NULL) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    for (i = 0; i < 4; ++i) {
        const char *a = name, *b = xxbyte_angelscript_mode_name(modes[i]);
        while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
            ++a;
            ++b;
        }
        if (*a == 0 && *b == 0) {
            *mode = modes[i];
            return XXBYTE_STATUS_OK;
        }
    }
    return XXBYTE_STATUS_UNSUPPORTED_MODE;
}

/* ---- decoding ---- */

static uint64_t rd_le(const uint8_t *p, uint32_t n)
{
    uint64_t v = 0;
    while (n--) {
        v = (v << 8) | p[n];
    }
    return v;
}

static void add_operand(xxbyte_instruction *insn, const xxbyte_as_op *op, uint32_t index, uint32_t mode, int64_t raw, uint32_t size)
{
    xxbyte_operand *o = &insn->operands[insn->operand_count++];
    int stream = XXBYTE_AS_IS_STREAM(mode);
    uint32_t width = op->width[index];

    o->size = size;
    o->extra = 0;
    switch (op->role[index]) {
        case XXBYTE_ANGELSCRIPT_ROLE_VAR:
            o->type = XXBYTE_OPERAND_INDEX;
            o->kind = XXBYTE_INDEX_VARIABLE;
            o->flags = XXBYTE_OPERAND_FLAG_SIGNED;
            o->value = raw;
            break;
        case XXBYTE_ANGELSCRIPT_ROLE_INT:
            o->type = XXBYTE_OPERAND_IMMEDIATE;
            o->flags = XXBYTE_OPERAND_FLAG_SIGNED;
            o->value = raw;
            break;
        case XXBYTE_ANGELSCRIPT_ROLE_UINT:
        case XXBYTE_ANGELSCRIPT_ROLE_HEX:
            o->type = XXBYTE_OPERAND_IMMEDIATE;
            o->value = width == 8 ? raw : (int64_t)(uint32_t)raw;
            break;
        case XXBYTE_ANGELSCRIPT_ROLE_FLOAT:
            o->type = XXBYTE_OPERAND_FLOAT;
            o->value = (int64_t)(uint32_t)raw;
            o->size = 4;
            break;
        case XXBYTE_ANGELSCRIPT_ROLE_BRANCH:
            if (stream) {
                o->type = XXBYTE_OPERAND_IMMEDIATE;
                o->flags = XXBYTE_OPERAND_FLAG_SIGNED | XXBYTE_ANGELSCRIPT_OPERAND_FLAG_RELATIVE;
                o->value = raw;
            } else {
                o->type = XXBYTE_OPERAND_BRANCH;
                o->value = (int64_t)(insn->address + 4u * (uint64_t)(2 + (int64_t)raw));
                o->extra = (uint64_t)raw;
            }
            break;
        case XXBYTE_ANGELSCRIPT_ROLE_FUNCTION:
            o->type = XXBYTE_OPERAND_INDEX;
            o->kind = XXBYTE_INDEX_FUNCTION;
            o->value = raw;
            break;
        case XXBYTE_ANGELSCRIPT_ROLE_IMPORT:
            o->type = XXBYTE_OPERAND_INDEX;
            o->kind = XXBYTE_INDEX_IMPORT;
            o->value = raw;
            break;
        case XXBYTE_ANGELSCRIPT_ROLE_TYPEID:
            o->type = XXBYTE_OPERAND_INDEX;
            o->kind = XXBYTE_ANGELSCRIPT_INDEX_TYPEID;
            o->value = raw;
            break;
        case XXBYTE_ANGELSCRIPT_ROLE_PROPERTY:
            if (stream) {
                o->type = XXBYTE_OPERAND_INDEX;
                o->kind = XXBYTE_ANGELSCRIPT_INDEX_PROPERTY;
            } else {
                o->type = XXBYTE_OPERAND_IMMEDIATE;
                o->flags = XXBYTE_OPERAND_FLAG_SIGNED;
            }
            o->value = raw;
            break;
        case XXBYTE_ANGELSCRIPT_ROLE_FUNCPTR:
        case XXBYTE_ANGELSCRIPT_ROLE_TYPE:
        case XXBYTE_ANGELSCRIPT_ROLE_GLOBAL:
        case XXBYTE_ANGELSCRIPT_ROLE_POINTER:
        default:
            if (!stream || op->role[index] == XXBYTE_ANGELSCRIPT_ROLE_POINTER) {
                o->type = XXBYTE_OPERAND_IMMEDIATE;
                o->flags = stream ? 0 : XXBYTE_ANGELSCRIPT_OPERAND_FLAG_POINTER;
                o->value = raw;
            } else if (op->role[index] == XXBYTE_ANGELSCRIPT_ROLE_GLOBAL) {
                o->type = XXBYTE_OPERAND_INDEX;
                o->kind = ((uint64_t)raw & 1u) ? XXBYTE_INDEX_GLOBAL : XXBYTE_INDEX_STRING;
                o->value = (int64_t)((uint64_t)raw >> 1);
                o->extra = (uint64_t)raw;
            } else {
                o->type = XXBYTE_OPERAND_INDEX;
                o->kind = op->role[index] == XXBYTE_ANGELSCRIPT_ROLE_TYPE ? XXBYTE_INDEX_TYPE : XXBYTE_INDEX_FUNCTION;
                o->value = raw;
            }
            break;
    }
}

static void set_group(xxbyte_instruction *insn, uint32_t opcode)
{
    switch (opcode) {
        case 9: case 61: case 62: case 139: case 176: case 200:
            insn->group = XXBYTE_GROUP_CALL;
            break;
        case 10:
            insn->group = XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP;
            break;
        case 11:
            insn->group = XXBYTE_GROUP_JUMP | XXBYTE_GROUP_STOP;
            break;
        case 12: case 13: case 14: case 15: case 16: case 17: case 187: case 188:
            insn->group = XXBYTE_GROUP_CONDITIONAL;
            break;
        case 57:
            insn->group = XXBYTE_GROUP_SWITCH | XXBYTE_GROUP_JUMP | XXBYTE_GROUP_STOP;
            break;
        default:
            break;
    }
}

static xxbyte_status decode_stream(const uint8_t *code, size_t size, xxbyte_instruction *insn, uint32_t mode)
{
    const xxbyte_as_op *op = &xxbyte_as_ops[code[0]];
    size_t at = 1;
    uint32_t i;

    for (i = 0; i < op->count; ++i) {
        int64_t v;
        uint32_t n;
        xxbyte_status st = xxbyte_angelscript_read_encoded(code + at, size - at, 1, &v, &n);
        if (st != XXBYTE_STATUS_OK) {
            return st;
        }
        if ((op->width[i] == 2 && (v < -32768 || v > 32767)) || (op->width[i] == 4 && (v < INT32_MIN || v > INT32_MAX))) {
            return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
        add_operand(insn, op, i, mode, v, n);
        at += n;
    }
    insn->size = (uint32_t)at;
    return XXBYTE_STATUS_OK;
}

static xxbyte_status decode_mem(const uint8_t *code, size_t size, xxbyte_instruction *insn, uint32_t mode)
{
    const xxbyte_as_op *op = &xxbyte_as_ops[code[0]];
    uint32_t ptr = mode == XXBYTE_ANGELSCRIPT_MODE_MEM64 ? 8u : 4u;
    uint32_t total = mem_size(op, ptr);
    uint32_t i, words = 0, at, pad;

    if (size < total) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    for (i = 0; i < op->count; ++i) {
        words += op->width[i] == 2;
    }
    pad = code[1];
    if (words == 0) {
        pad |= (uint32_t)rd_le(code + 2, 2) << 8;
    } else if (words == 2) {
        pad |= (uint32_t)rd_le(code + 6, 2) << 8;
    }
    at = words <= 1 ? 4u : 8u;
    for (i = 0; i < op->count; ++i) {
        int64_t v;
        uint32_t width = op->width[i] ? op->width[i] : ptr;
        if (width == 2) {
            v = (int16_t)rd_le(code + 2 + 2 * i, 2);
        } else {
            uint64_t u = rd_le(code + at, width);
            v = width == 4 ? (int64_t)(int32_t)(uint32_t)u : (int64_t)u;
            if (width == 4 && op->width[i] == 0) {
                v = (int64_t)(uint32_t)u; /* 32-bit pointer */
            }
            at += width;
        }
        add_operand(insn, op, i, mode, v, width);
    }
    if (pad != 0) {
        xxbyte_operand *o = &insn->operands[insn->operand_count++];
        o->type = XXBYTE_OPERAND_IMMEDIATE;
        o->flags = XXBYTE_ANGELSCRIPT_OPERAND_FLAG_PAD;
        o->size = 0;
        o->value = pad;
    }
    insn->size = total;
    return XXBYTE_STATUS_OK;
}

/* Counts the JMP instructions that follow a JMPP. */
static void scan_table(uint32_t mode, const uint8_t *code, size_t size, xxbyte_instruction *insn)
{
    size_t at = insn->size;
    uint32_t count = 0;

    while (at < size && count < AS_MAX_TABLE && code[at] == XXBYTE_AS_OP_JMP) {
        xxbyte_instruction jmp;
        memset(&jmp, 0, sizeof(jmp));
        jmp.address = insn->address + at;
        if ((XXBYTE_AS_IS_STREAM(mode) ? decode_stream(code + at, size - at, &jmp, mode) : decode_mem(code + at, size - at, &jmp, mode)) != XXBYTE_STATUS_OK ||
            jmp.operand_count != 1) {
            break; /* a padded or damaged JMP ends the table */
        }
        at += jmp.size;
        ++count;
    }
    insn->table_count = count;
    insn->table_offset = insn->size;
}

xxbyte_status xxbyte_as_decode(uint32_t mode, const uint8_t *code, size_t size, uint64_t address, xxbyte_instruction *insn)
{
    uint32_t opcode = code[0];
    xxbyte_status st;

    if (opcode >= XXBYTE_ANGELSCRIPT_OPCODE_COUNT) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    insn->address = address;
    insn->opcode = opcode;
    insn->id = opcode + 1u;
    insn->mnemonic = xxbyte_as_ops[opcode].name;
    st = XXBYTE_AS_IS_STREAM(mode) ? decode_stream(code, size, insn, mode) : decode_mem(code, size, insn, mode);
    if (st != XXBYTE_STATUS_OK) {
        return st;
    }
    set_group(insn, opcode);
    if (opcode == XXBYTE_AS_OP_JMPP) {
        scan_table(mode, code, size, insn);
    }
    return XXBYTE_STATUS_OK;
}

static xxbyte_status as_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    (void)context;
    return xxbyte_as_decode(mode, code, code_size, address, insn);
}

static xxbyte_status as_switch_entry(const xxbyte_instruction *insn, uint32_t index, int64_t *key, int64_t *target)
{
    const uint8_t *p = insn->code + insn->table_offset;
    uint32_t i;
    xxbyte_instruction jmp;

    if (insn->opcode != XXBYTE_AS_OP_JMPP || index >= insn->table_count) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    for (i = 0;; ++i) {
        memset(&jmp, 0, sizeof(jmp));
        jmp.address = insn->address + (uint64_t)(p - insn->code);
        /* the entries were validated by the decode that set table_count */
        if ((XXBYTE_AS_IS_STREAM(insn->mode) ? decode_stream(p, 16, &jmp, insn->mode) : decode_mem(p, 8, &jmp, insn->mode)) != XXBYTE_STATUS_OK) {
            return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
        if (i == index) {
            break;
        }
        p += jmp.size;
    }
    *key = (int64_t)index;
    *target = XXBYTE_AS_IS_STREAM(insn->mode) ? (int64_t)index + 2 + jmp.operands[0].value : jmp.operands[0].value;
    return XXBYTE_STATUS_OK;
}

/* ---- formatting ---- */

static int fmt_float(xxbyte_fmt *fmt, uint32_t bits)
{
    float f;

    memcpy(&f, &bits, sizeof(f));
    if (isnan(f)) {
        return xxbyte_fmt_printf(fmt, "0x%08X", bits);
    }
    return xxbyte_fmt_float(fmt, f);
}

static int fmt_operand(const xxbyte_instruction *insn, const xxbyte_operand *o, xxbyte_fmt *fmt)
{
    if (o->flags & XXBYTE_ANGELSCRIPT_OPERAND_FLAG_PAD) {
        return xxbyte_fmt_printf(fmt, "[pad 0x%06X]", (unsigned)o->value);
    }
    switch (o->type) {
        case XXBYTE_OPERAND_FLOAT: return fmt_float(fmt, (uint32_t)o->value);
        case XXBYTE_OPERAND_BRANCH: return xxbyte_fmt_printf(fmt, "0x%llX", (unsigned long long)o->value);
        case XXBYTE_OPERAND_INDEX:
            switch (o->kind) {
                case XXBYTE_INDEX_VARIABLE: return xxbyte_fmt_printf(fmt, "v%lld", (long long)o->value);
                case XXBYTE_INDEX_GLOBAL: return xxbyte_fmt_printf(fmt, "g%llu", (unsigned long long)o->value);
                case XXBYTE_INDEX_STRING: return xxbyte_fmt_printf(fmt, "s%llu", (unsigned long long)o->value);
                default: return xxbyte_fmt_printf(fmt, "%lld", (long long)o->value);
            }
        case XXBYTE_OPERAND_IMMEDIATE:
        default:
            if (o->flags & XXBYTE_ANGELSCRIPT_OPERAND_FLAG_RELATIVE) {
                return xxbyte_fmt_printf(fmt, o->value < 0 ? "%lld" : "+%lld", (long long)o->value);
            }
            if (o->flags & XXBYTE_ANGELSCRIPT_OPERAND_FLAG_POINTER) {
                return xxbyte_fmt_printf(fmt, "0x%llX", (unsigned long long)o->value);
            }
            {
                /* the role decides between decimal and hexadecimal */
                uint32_t index = (uint32_t)(o - insn->operands);
                uint8_t role = index < xxbyte_as_ops[insn->opcode].count ? xxbyte_as_ops[insn->opcode].role[index] : 0;
                if (role == XXBYTE_ANGELSCRIPT_ROLE_HEX || role == XXBYTE_ANGELSCRIPT_ROLE_POINTER) {
                    return xxbyte_fmt_printf(fmt, "0x%llX", (unsigned long long)o->value);
                }
                if (o->flags & XXBYTE_OPERAND_FLAG_SIGNED) {
                    return xxbyte_fmt_printf(fmt, "%lld", (long long)o->value);
                }
                return xxbyte_fmt_printf(fmt, "%llu", (unsigned long long)o->value);
            }
    }
}

static int as_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    uint32_t i;

    for (i = 0; i < insn->operand_count; ++i) {
        const xxbyte_operand *o = &insn->operands[i];
        if (!xxbyte_fmt_str(fmt, (o->flags & XXBYTE_ANGELSCRIPT_OPERAND_FLAG_PAD) ? " " : i == 0 ? " " : ", ") || !fmt_operand(insn, o, fmt)) {
            return 0;
        }
    }
    return 1;
}

const xxbyte_family_ops xxbyte_angelscript_ops = {
    XXBYTE_FAMILY_ANGELSCRIPT, XXBYTE_ANGELSCRIPT_MODE_DEFAULT, as_check_mode, as_decode, as_switch_entry, as_format_operands, as_unit_size, xxbyte_as_list_file,
};

#endif
