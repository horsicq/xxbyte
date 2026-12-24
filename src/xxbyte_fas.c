/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * AutoLISP FAS VM instructions (see xxbyte_fas.h). Spec-only: written from
 * what is publicly known about the FAS format, from memory; no AutoCAD
 * software, no FAS file and no code of any other disassembler was used.
 * tools/fas/fas_ref.py is an independent second implementation of the same
 * description, compared against this one on generated streams.
 */

#include "xxbyte_fas_internal.h"

#if XXBYTE_USE_FAS

#include <string.h>

typedef struct fas_opinfo {
    const char *name;
    const char *shape;
    uint16_t group;
    uint8_t medium; /* 1: confidence medium, 0: low */
} fas_opinfo;

#define C XXBYTE_GROUP_CONDITIONAL
#define J (XXBYTE_GROUP_JUMP | XXBYTE_GROUP_STOP)

static const fas_opinfo fas_ops[XXBYTE_FAS_OPCODE_COUNT] = {
    [0x01] = {"push_nil", "", 0, 1},
    [0x02] = {"push_t", "", 0, 1},
    [0x03] = {"getval", "v", 0, 1},
    [0x06] = {"setq", "v", 0, 1},
    [0x09] = {"push", "v", 0, 1},
    [0x0A] = {"pop", "", 0, 1},
    [0x0B] = {"dup", "", 0, 0},
    [0x0D] = {"brf", "j", C, 1},
    [0x0E] = {"brt", "j", C, 0},
    [0x0F] = {"jmp", "j", J, 1},
    [0x10] = {"and_brf", "j", C, 0},
    [0x11] = {"or_brt", "j", C, 0},
    [0x14] = {"entry", "wbbb", 0, 0},
    [0x16] = {"ret", "", XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP, 1},
    [0x19] = {"clear", "L", 0, 0},
    [0x23] = {"null", "", 0, 0},
    [0x24] = {"atom", "", 0, 0},
    [0x2A] = {"car", "", 0, 0},
    [0x2B] = {"cdr", "", 0, 0},
    [0x2C] = {"cons", "", 0, 0},
    [0x32] = {"push_int", "c", 0, 1},
    [0x33] = {"push_int32", "d", 0, 1},
    [0x34] = {"call", "bvb", XXBYTE_GROUP_CALL, 1},
    [0x35] = {"call_builtin", "bvb", XXBYTE_GROUP_CALL, 1},
    [0x39] = {"list", "b", 0, 0},
    [0x3A] = {"defun", "vE", 0, 0},
    [0x3B] = {"push_real", "r", 0, 0},
    [0x55] = {"push_str", "s", 0, 0},
    [0x56] = {"push_symname", "y", 0, 0},
    [0x57] = {"jmp32", "J", J, 1},
    [0x5C] = {"ld_local", "l", 0, 0},
    [0x5D] = {"st_local", "l", 0, 0},
    [0x67] = {"brf32", "J", C, 0},
    [0x68] = {"brt32", "J", C, 0},
};

#undef C
#undef J

static uint32_t rd16(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8;
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static xxbyte_status fas_check_mode(uint32_t mode)
{
    return mode == XXBYTE_FAS_MODE_FAS ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static xxbyte_status fas_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    const fas_opinfo *info = &fas_ops[code[0]];
    const char *s;
    size_t pos = 1;
    (void)mode;
    (void)context;
    if (!info->name) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    insn->opcode = code[0];
    insn->id = (uint32_t)code[0] + 1u;
    insn->mnemonic = info->name;
    insn->group = info->group;
    for (s = info->shape; *s; ++s) {
        xxbyte_operand *o = &insn->operands[insn->operand_count++];
        size_t need;
        switch (*s) {
            case 'b': case 'c': need = 1; break;
            case 'w': case 'v': case 'l': case 'j': case 's': case 'y': case 'L': need = 2; break;
            case 'r': need = 8; break;
            default: need = 4; break;
        }
        if (code_size - pos < need) return XXBYTE_STATUS_TRUNCATED;
        o->size = (uint32_t)need;
        switch (*s) {
            case 'b':
                o->type = XXBYTE_OPERAND_IMMEDIATE;
                o->value = code[pos];
                break;
            case 'c':
                o->type = XXBYTE_OPERAND_IMMEDIATE;
                o->flags = XXBYTE_OPERAND_FLAG_SIGNED;
                o->value = (int8_t)code[pos];
                break;
            case 'w':
                o->type = XXBYTE_OPERAND_IMMEDIATE;
                o->value = rd16(code + pos);
                break;
            case 'd':
                o->type = XXBYTE_OPERAND_IMMEDIATE;
                o->flags = XXBYTE_OPERAND_FLAG_SIGNED;
                o->value = (int32_t)rd32(code + pos);
                break;
            case 'v':
                o->type = XXBYTE_OPERAND_INDEX;
                o->kind = XXBYTE_FAS_INDEX_VAR;
                o->flags = XXBYTE_FAS_OPERAND_FLAG_SYMBOL;
                o->value = rd16(code + pos);
                break;
            case 'l':
                o->type = XXBYTE_OPERAND_INDEX;
                o->kind = XXBYTE_INDEX_LOCAL;
                o->value = rd16(code + pos);
                break;
            case 'j':
            case 'J': {
                int64_t off = *s == 'j' ? (int64_t)(int16_t)rd16(code + pos) : (int64_t)(int32_t)rd32(code + pos);
                o->type = XXBYTE_OPERAND_BRANCH;
                o->flags = XXBYTE_OPERAND_FLAG_SIGNED;
                o->extra = (uint64_t)off;
                /* the target is relative to the next instruction; operands
                 * of branches are last, so pos + need is the size */
                o->value = (int64_t)(address + pos + need + (uint64_t)off); /* wraps, as uint64_t */
                break;
            }
            case 'E':
                o->type = XXBYTE_OPERAND_BRANCH;
                o->flags = XXBYTE_FAS_OPERAND_FLAG_ENTRY;
                o->value = rd32(code + pos);
                break;
            case 'r':
                o->type = XXBYTE_OPERAND_FLOAT;
                o->value = (int64_t)((uint64_t)rd32(code + pos) | (uint64_t)rd32(code + pos + 4) << 32);
                break;
            case 's':
            case 'y': {
                uint32_t n = rd16(code + pos);
                if (code_size - pos - 2 < n) return XXBYTE_STATUS_TRUNCATED;
                o->type = XXBYTE_OPERAND_BYTES;
                o->flags = *s == 's' ? XXBYTE_FAS_OPERAND_FLAG_STRING : XXBYTE_FAS_OPERAND_FLAG_SYMNAME;
                o->value = (int64_t)(pos + 2);
                o->size = n;
                need = 2u + n;
                break;
            }
            default: { /* 'L' */
                uint32_t n = rd16(code + pos);
                if ((code_size - pos - 2) / 2 < n) return XXBYTE_STATUS_TRUNCATED;
                o->type = XXBYTE_OPERAND_IMMEDIATE;
                o->value = n;
                insn->table_count = n;
                insn->table_offset = (uint32_t)(pos + 2);
                need = 2u + 2u * (size_t)n;
                break;
            }
        }
        pos += need;
    }
    insn->size = (uint32_t)pos;
    return XXBYTE_STATUS_OK;
}

xxbyte_status xxbyte_fas_table_entry(const xxbyte_instruction *instruction, uint32_t index, uint32_t *local)
{
    if (!instruction || instruction->family != XXBYTE_FAMILY_FAS || !instruction->code || index >= instruction->table_count) return XXBYTE_STATUS_INVALID_ARGUMENT;
    if (local) *local = rd16(instruction->code + instruction->table_offset + 2u * (size_t)index);
    return XXBYTE_STATUS_OK;
}

/* ---- text ---- */

int xxbyte_fas_put_string(xx_buf_t *out, const uint8_t *s, size_t n)
{
    size_t i;
    if (!xx_buf_append_char(out, '"')) return 0;
    for (i = 0; i < n; ++i) {
        uint8_t c = s[i];
        int ok;
        if (c == '"' || c == '\\') ok = xx_buf_append_char(out, '\\') && xx_buf_append_char(out, (char)c);
        else if (c == '\n') ok = xx_buf_append_str(out, "\\n");
        else if (c == '\r') ok = xx_buf_append_str(out, "\\r");
        else if (c == '\t') ok = xx_buf_append_str(out, "\\t");
        else if (c < 0x20u || c > 0x7Eu) ok = xx_buf_appendf(out, "\\x%02X", (unsigned)c);
        else ok = xx_buf_append_char(out, (char)c);
        if (!ok) return 0;
    }
    return xx_buf_append_char(out, '"') ? 1 : 0;
}

static int put_operand(const xxbyte_instruction *insn, uint32_t index, xxbyte_fmt *fmt)
{
    const xxbyte_operand *o = &insn->operands[index];
    switch (o->type) {
        case XXBYTE_OPERAND_INDEX:
        case XXBYTE_OPERAND_BRANCH: {
            int r = xxbyte_fmt_resolve(fmt, insn, index);
            if (r < 0) return 0;
            if (r > 0) return 1;
            if (o->type == XXBYTE_OPERAND_INDEX) return xxbyte_fmt_printf(fmt, "%c%u", o->kind == XXBYTE_INDEX_LOCAL ? 'l' : 'v', (unsigned)o->value);
            if (o->flags & XXBYTE_FAS_OPERAND_FLAG_ENTRY) return xxbyte_fmt_printf(fmt, "@%u", (unsigned)o->value);
            return xxbyte_fmt_printf(fmt, (int64_t)o->extra >= 0 ? "+%lld" : "%lld", (long long)(int64_t)o->extra);
        }
        case XXBYTE_OPERAND_FLOAT: {
            uint64_t bits = (uint64_t)o->value;
            double d;
            if ((bits & UINT64_C(0x7FF0000000000000)) == UINT64_C(0x7FF0000000000000) && (bits & UINT64_C(0x000FFFFFFFFFFFFF)))
                return xxbyte_fmt_printf(fmt, "nan:0x%016llX", (unsigned long long)bits);
            memcpy(&d, &bits, sizeof(d));
            return xxbyte_fmt_double(fmt, d);
        }
        case XXBYTE_OPERAND_BYTES: return xxbyte_fas_put_string(fmt->out, insn->code + o->value, o->size);
        default:
            if (insn->table_count || insn->opcode == 0x19u) {
                uint32_t i;
                if (!xxbyte_fmt_char(fmt, '[')) return 0;
                for (i = 0; i < insn->table_count; ++i) {
                    xxbyte_operand entry;
                    uint32_t local = 0;
                    int r;
                    xxbyte_fas_table_entry(insn, i, &local);
                    if (i && !xxbyte_fmt_str(fmt, ", ")) return 0;
                    memset(&entry, 0, sizeof(entry));
                    entry.type = XXBYTE_OPERAND_INDEX;
                    entry.kind = XXBYTE_INDEX_LOCAL;
                    entry.size = 2;
                    entry.value = local;
                    r = xxbyte_fmt_resolve_entry(fmt, insn, &entry);
                    if (r < 0) return 0;
                    if (r == 0 && !xxbyte_fmt_printf(fmt, "l%u", (unsigned)local)) return 0;
                }
                return xxbyte_fmt_char(fmt, ']');
            }
            if (o->flags & XXBYTE_OPERAND_FLAG_SIGNED) return xxbyte_fmt_printf(fmt, "%lld", (long long)o->value);
            return xxbyte_fmt_printf(fmt, "%llu", (unsigned long long)o->value);
    }
}

static int fas_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    uint32_t i;
    for (i = 0; i < insn->operand_count; ++i) {
        if (!xxbyte_fmt_str(fmt, i ? ", " : " ")) return 0;
        if (!put_operand(insn, i, fmt)) return 0;
    }
    return 1;
}

/* ---- the FAS4 cipher and the container ---- */

void xxbyte_fas_crypt(uint8_t *data, size_t size, const uint8_t *key, size_t key_size)
{
    size_t i, k = 0;
    if (!data || !key || key_size < 2) return;
    for (i = 0; i < size; ++i) {
        size_t next = k + 1 == key_size ? 0 : k + 1;
        data[i] ^= (uint8_t)(key[k] ^ key[next]);
        k = next;
    }
}

static int is_blank(uint8_t c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static xxbyte_status read_decimal(const uint8_t *data, size_t size, size_t *pos, uint64_t *value)
{
    size_t p = *pos, digits = 0;
    uint64_t v = 0;
    while (p < size && data[p] >= '0' && data[p] <= '9') {
        if (++digits > 10) return XXBYTE_STATUS_INVALID_INSTRUCTION;
        v = v * 10u + (uint64_t)(data[p] - '0');
        ++p;
    }
    if (!digits) return p >= size ? XXBYTE_STATUS_TRUNCATED : XXBYTE_STATUS_INVALID_INSTRUCTION;
    *pos = p;
    *value = v;
    return XXBYTE_STATUS_OK;
}

static xxbyte_status parse_stream(const uint8_t *data, size_t size, size_t *pos, uint32_t version, xxbyte_fas_stream *st)
{
    size_t p = *pos;
    uint64_t len = 0, vars = 0;
    xxbyte_status s;
    while (p < size && is_blank(data[p])) ++p;
    st->header_offset = p;
    if ((s = read_decimal(data, size, &p, &len)) != XXBYTE_STATUS_OK) return s;
    while (p < size && is_blank(data[p])) ++p;
    if ((s = read_decimal(data, size, &p, &vars)) != XXBYTE_STATUS_OK) return s;
    if (vars > 0xFFFFFFFFu) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    while (p < size && (data[p] == ' ' || data[p] == '\t')) ++p;
    if (p >= size) return XXBYTE_STATUS_TRUNCATED;
    if (data[p] != '$') return XXBYTE_STATUS_INVALID_INSTRUCTION;
    ++p;
    if (len > size - p) return XXBYTE_STATUS_TRUNCATED;
    st->data_offset = p;
    st->size = (size_t)len;
    st->vars = (uint32_t)vars;
    p += (size_t)len;
    st->key_offset = p;
    st->key_size = 0;
    if (version == 4) {
        if (p >= size) return XXBYTE_STATUS_TRUNCATED;
        st->key_size = data[p];
        ++p;
        st->key_offset = p;
        if (st->key_size > size - p) return XXBYTE_STATUS_TRUNCATED;
        p += st->key_size;
    }
    *pos = p;
    return XXBYTE_STATUS_OK;
}

xxbyte_status xxbyte_fas_parse(const uint8_t *data, size_t size, xxbyte_fas_info *info)
{
    size_t p = 0, limit;
    xxbyte_status s;
    if (!info || (!data && size)) return XXBYTE_STATUS_INVALID_ARGUMENT;
    memset(info, 0, sizeof(*info));
    while (p < size && p < 64 && is_blank(data[p])) ++p;
    if (size - p < 9) return size - p < 3 || memcmp(data + p, "FAS", 3) == 0 ? XXBYTE_STATUS_TRUNCATED : XXBYTE_STATUS_INVALID_INSTRUCTION;
    if (memcmp(data + p, "FAS", 3) != 0 || data[p + 3] < '2' || data[p + 3] > '4' || memcmp(data + p + 4, "-FILE", 5) != 0)
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    info->magic_offset = p;
    info->version = (uint32_t)(data[p + 3] - '0');
    limit = size - p > 256 ? p + 256 : size;
    p += 9;
    while (p < limit && data[p] != '\n') ++p;
    if (p >= limit) return limit == size ? XXBYTE_STATUS_TRUNCATED : XXBYTE_STATUS_INVALID_INSTRUCTION;
    info->header_end = ++p;
    if ((s = parse_stream(data, size, &p, info->version, &info->function_stream)) != XXBYTE_STATUS_OK) return s;
    if ((s = parse_stream(data, size, &p, info->version, &info->resource_stream)) != XXBYTE_STATUS_OK) return s;
    info->trailer_offset = p;
    return XXBYTE_STATUS_OK;
}

/* ---- public API ---- */

static int ieq(const char *a, const char *b)
{
    for (; *a && *b; ++a, ++b) {
        char x = *a >= 'A' && *a <= 'Z' ? (char)(*a + 32) : *a;
        char y = *b >= 'A' && *b <= 'Z' ? (char)(*b + 32) : *b;
        if (x != y) return 0;
    }
    return *a == *b;
}

const char *xxbyte_fas_opcode_name(uint32_t opcode)
{
    return opcode < XXBYTE_FAS_OPCODE_COUNT ? fas_ops[opcode].name : NULL;
}

const char *xxbyte_fas_opcode_shape(uint32_t opcode)
{
    return opcode < XXBYTE_FAS_OPCODE_COUNT && fas_ops[opcode].name ? fas_ops[opcode].shape : NULL;
}

const char *xxbyte_fas_opcode_confidence(uint32_t opcode)
{
    if (opcode >= XXBYTE_FAS_OPCODE_COUNT || !fas_ops[opcode].name) return NULL;
    return fas_ops[opcode].medium ? "medium" : "low";
}

int32_t xxbyte_fas_opcode_from_name(const char *name)
{
    uint32_t i;
    if (!name) return -1;
    for (i = 0; i < XXBYTE_FAS_OPCODE_COUNT; ++i)
        if (fas_ops[i].name && ieq(fas_ops[i].name, name)) return (int32_t)i;
    return -1;
}

const char *xxbyte_fas_mode_name(uint32_t mode)
{
    return mode == XXBYTE_FAS_MODE_FAS ? "fas" : NULL;
}

xxbyte_status xxbyte_fas_mode_from_name(const char *name, uint32_t *mode)
{
    if (!name || !mode) return XXBYTE_STATUS_INVALID_ARGUMENT;
    if (ieq(name, "fas") || ieq(name, "fas2") || ieq(name, "fas3") || ieq(name, "fas4") || ieq(name, "vlx")) {
        *mode = XXBYTE_FAS_MODE_FAS;
        return XXBYTE_STATUS_OK;
    }
    return XXBYTE_STATUS_UNSUPPORTED_MODE;
}

const xxbyte_family_ops xxbyte_fas_ops = {
    XXBYTE_FAMILY_FAS, XXBYTE_FAS_MODE_DEFAULT, fas_check_mode, fas_decode, NULL, fas_format_operands, NULL, xxbyte_fas_list_file,
};

#endif
