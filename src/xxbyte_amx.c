/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Pawn abstract machine (AMX) P-code. One instruction per decode: the
 * opcode cell and its parameter cells (and the records of casetbl, the
 * values of pushm.c, the bytes of the obsolete file/symbol opcodes).
 * Instruction sets of file versions 7-11 (xxbyte_amx_tables.c).
 */

#include "xxbyte_amx_internal.h"

#if XXBYTE_USE_AMX

static uint64_t amx_mask(uint32_t c)
{
    return c >= 8 ? ~(uint64_t)0 : (((uint64_t)1 << (8u * c)) - 1u);
}

static uint64_t amx_ucell(const uint8_t *p, uint32_t c)
{
    uint64_t v = 0;
    uint32_t i;
    for (i = 0; i < c; ++i) v |= (uint64_t)p[i] << (8u * i);
    return v;
}

static int64_t amx_sext(uint64_t v, uint32_t bits)
{
    if (bits >= 64) return (int64_t)v;
    v &= ((uint64_t)1 << bits) - 1u;
    if (v & ((uint64_t)1 << (bits - 1u))) v |= ~(((uint64_t)1 << bits) - 1u);
    return (int64_t)v;
}

int64_t xxbyte_amx_cell(const uint8_t *p, uint32_t cell_size)
{
    return amx_sext(amx_ucell(p, cell_size), 8u * cell_size);
}

static xxbyte_status amx_check_mode(uint32_t mode)
{
    uint32_t v = XXBYTE_AMX_MODE_VERSION(mode), c = XXBYTE_AMX_MODE_CELL(mode);
    if (mode & ~0xFFFu) return XXBYTE_STATUS_UNSUPPORTED_MODE;
    if (v < XXBYTE_AMX_VERSION_MIN || v > XXBYTE_AMX_VERSION_MAX) return XXBYTE_STATUS_UNSUPPORTED_MODE;
    if (c != 2 && c != 4 && c != 8) return XXBYTE_STATUS_UNSUPPORTED_MODE;
    return XXBYTE_STATUS_OK;
}

static size_t amx_unit_size(uint32_t mode)
{
    return XXBYTE_AMX_MODE_CELL(mode);
}

const uint16_t *xxbyte_amx_map(uint32_t mode, uint32_t *count)
{
    switch (XXBYTE_AMX_MODE_VERSION(mode)) {
        case 7: *count = XXBYTE_AMX_MAP_V7_COUNT; return xxbyte_amx_map_v7;
        case 8: *count = XXBYTE_AMX_MAP_V8_COUNT; return xxbyte_amx_map_v8;
        case 9: *count = XXBYTE_AMX_MAP_V9_COUNT; return xxbyte_amx_map_v9;
        case 10: *count = XXBYTE_AMX_MAP_V10_COUNT; return xxbyte_amx_map_v10;
        case 11: *count = XXBYTE_AMX_MAP_V11_COUNT; return xxbyte_amx_map_v11;
        default: *count = 0; return NULL;
    }
}

static void add_op(xxbyte_instruction *insn, uint8_t type, uint8_t kind, uint16_t flags, uint32_t size, int64_t value)
{
    xxbyte_operand *op = &insn->operands[insn->operand_count++];
    op->type = type;
    op->kind = kind;
    op->flags = flags;
    op->size = size;
    op->value = value;
}

/* A jump-like target from the parameter v found at byte offset at of the
 * instruction (relative versions: relative to the cell before it). */
static int64_t amx_target(const xxbyte_instruction *insn, uint32_t at, int64_t v)
{
    uint32_t c = XXBYTE_AMX_MODE_CELL(insn->mode);
    if (XXBYTE_AMX_MODE_VERSION(insn->mode) >= 10) return (int64_t)(insn->address + (uint64_t)(at - c) + (uint64_t)v);
    return (int64_t)((uint64_t)v & amx_mask(c));
}

/* One operand of kind from cell value v (sign-extended) at byte offset at
 * (0 when packed). */
static void add_kind(xxbyte_instruction *insn, const xxbyte_amx_mnem *m, uint8_t kind, int64_t v, uint32_t at, int packed)
{
    uint32_t c = XXBYTE_AMX_MODE_CELL(insn->mode);
    uint32_t size = packed ? 0u : c;
    uint16_t pf = packed ? XXBYTE_AMX_OPERAND_FLAG_PACKED : 0u;
    uint16_t ind = m->indirect ? XXBYTE_AMX_OPERAND_FLAG_INDIRECT : 0u;
    switch (kind) {
        case XXBYTE_AMX_KIND_CONST: add_op(insn, XXBYTE_OPERAND_IMMEDIATE, 0, (uint16_t)(XXBYTE_OPERAND_FLAG_SIGNED | pf), size, v); break;
        case XXBYTE_AMX_KIND_DATA:
            add_op(insn, XXBYTE_OPERAND_MEMORY, XXBYTE_AMX_REG_DAT, (uint16_t)(pf | ind), m->address ? 0u : c, (int64_t)((uint64_t)v & amx_mask(c)));
            break;
        case XXBYTE_AMX_KIND_FRAME:
            add_op(insn, XXBYTE_OPERAND_MEMORY, XXBYTE_AMX_REG_FRM, (uint16_t)(XXBYTE_OPERAND_FLAG_SIGNED | pf | ind), m->address ? 0u : c, v);
            break;
        case XXBYTE_AMX_KIND_STACK: add_op(insn, XXBYTE_OPERAND_MEMORY, XXBYTE_AMX_REG_STK, (uint16_t)(XXBYTE_OPERAND_FLAG_SIGNED | pf), c, v); break;
        case XXBYTE_AMX_KIND_JUMP:
        case XXBYTE_AMX_KIND_CALL: add_op(insn, XXBYTE_OPERAND_BRANCH, 0, 0, size, amx_target(insn, at, v)); break;
        case XXBYTE_AMX_KIND_JREL: add_op(insn, XXBYTE_OPERAND_BRANCH, 0, 0, size, (int64_t)(insn->address + 2u * c + (uint64_t)v)); break;
        case XXBYTE_AMX_KIND_NATIVE: add_op(insn, XXBYTE_OPERAND_INDEX, XXBYTE_AMX_INDEX_NATIVE, XXBYTE_OPERAND_FLAG_SIGNED, size, v); break;
        case XXBYTE_AMX_KIND_NATIVE_ADDRESS: add_op(insn, XXBYTE_OPERAND_IMMEDIATE, 0, 0, size, (int64_t)((uint64_t)v & amx_mask(c))); break;
        case XXBYTE_AMX_KIND_OVERLAY: add_op(insn, XXBYTE_OPERAND_INDEX, XXBYTE_AMX_INDEX_OVERLAY, XXBYTE_OPERAND_FLAG_SIGNED, size, v); break;
        default: break;
    }
}

static xxbyte_status amx_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    uint32_t c = XXBYTE_AMX_MODE_CELL(mode), ver = XXBYTE_AMX_MODE_VERSION(mode), count = 0, i;
    const uint16_t *map = xxbyte_amx_map(mode, &count);
    const xxbyte_amx_mnem *m;
    uint64_t raw, op, hi = 0;
    int64_t packed_value = 0;
    (void)context;
    (void)address;
    if (code_size < c) return XXBYTE_STATUS_TRUNCATED;
    raw = amx_ucell(code, c);
    if (ver >= 10) {
        uint32_t half = 4u * c;
        op = raw & (((uint64_t)1 << half) - 1u);
        hi = raw >> half;
        packed_value = amx_sext(hi, half);
    } else {
        op = raw;
    }
    if (!map || op >= count || !map[op]) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    m = &xxbyte_amx_mnems[map[op]];
    if (ver >= 10 && !m->packed && hi != 0) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    insn->opcode = (uint32_t)op;
    insn->id = map[op];
    insn->mnemonic = m->name;
    insn->group = m->group;
    switch (m->form) {
        case XXBYTE_AMX_FORM_FIXED:
            if (m->packed) {
                insn->size = c;
                add_kind(insn, m, m->kinds[0], packed_value, 0, 1);
            } else {
                size_t need = (size_t)c * (1u + m->count);
                if (code_size < need) return XXBYTE_STATUS_TRUNCATED;
                insn->size = (uint32_t)need;
                for (i = 0; i < m->count; ++i) add_kind(insn, m, m->kinds[i], xxbyte_amx_cell(code + c * (1u + i), c), c * (1u + i), 0);
            }
            return XXBYTE_STATUS_OK;
        case XXBYTE_AMX_FORM_LIST: {
            int64_t n;
            uint32_t base = m->packed ? c : 2u * c;
            if (code_size < base) return XXBYTE_STATUS_TRUNCATED;
            n = m->packed ? packed_value : xxbyte_amx_cell(code + c, c);
            if (n < 0) return XXBYTE_STATUS_INVALID_INSTRUCTION;
            if ((uint64_t)n > (code_size - base) / c) return XXBYTE_STATUS_TRUNCATED;
            insn->size = base + (uint32_t)n * c;
            add_op(insn, XXBYTE_OPERAND_IMMEDIATE, 0, m->packed ? XXBYTE_AMX_OPERAND_FLAG_PACKED : 0u, m->packed ? 0u : c, n);
            insn->table_count = (uint32_t)n;
            insn->table_offset = base;
            return XXBYTE_STATUS_OK;
        }
        case XXBYTE_AMX_FORM_CASETBL:
        case XXBYTE_AMX_FORM_CASETBL_OVL: {
            int64_t n;
            if (code_size < 3u * c) return XXBYTE_STATUS_TRUNCATED;
            n = xxbyte_amx_cell(code + c, c);
            if (n < 0) return XXBYTE_STATUS_INVALID_INSTRUCTION;
            if ((uint64_t)n > (code_size - 3u * c) / (2u * c)) return XXBYTE_STATUS_TRUNCATED;
            insn->size = 3u * c + 2u * c * (uint32_t)n;
            add_op(insn, XXBYTE_OPERAND_IMMEDIATE, 0, 0, c, n);
            if (m->form == XXBYTE_AMX_FORM_CASETBL) add_kind(insn, m, XXBYTE_AMX_KIND_JUMP, xxbyte_amx_cell(code + 2u * c, c), 2u * c, 0);
            else add_kind(insn, m, XXBYTE_AMX_KIND_OVERLAY, xxbyte_amx_cell(code + 2u * c, c), 2u * c, 0);
            insn->table_count = (uint32_t)n;
            insn->table_offset = 3u * c;
            return XXBYTE_STATUS_OK;
        }
        case XXBYTE_AMX_FORM_BLOB: {
            int64_t n;
            if (code_size < 2u * c) return XXBYTE_STATUS_TRUNCATED;
            n = xxbyte_amx_cell(code + c, c);
            if (n < 0 || n % (int64_t)c) return XXBYTE_STATUS_INVALID_INSTRUCTION;
            if ((uint64_t)n > code_size - 2u * c) return XXBYTE_STATUS_TRUNCATED;
            insn->size = 2u * c + (uint32_t)n;
            add_op(insn, XXBYTE_OPERAND_IMMEDIATE, 0, 0, c, n);
            insn->table_count = (uint32_t)(n / (int64_t)c);
            insn->table_offset = 2u * c;
            return XXBYTE_STATUS_OK;
        }
        default: return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
}

/* ---- tables ---- */

static int amx_is(const xxbyte_instruction *insn, uint8_t form)
{
    if (!insn || insn->family != XXBYTE_FAMILY_AMX || !insn->code || insn->id == 0 || insn->id >= XXBYTE_AMX_MNEM_COUNT) return 0;
    if (amx_check_mode(insn->mode) != XXBYTE_STATUS_OK) return 0;
    return xxbyte_amx_mnems[insn->id].form == form;
}

xxbyte_status xxbyte_amx_case_entry(const xxbyte_instruction *instruction, uint32_t index, int64_t *key, int64_t *target)
{
    uint32_t c, at;
    int64_t v;
    if (!key || !target || !(amx_is(instruction, XXBYTE_AMX_FORM_CASETBL) || amx_is(instruction, XXBYTE_AMX_FORM_CASETBL_OVL)) ||
        index >= instruction->table_count)
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    c = XXBYTE_AMX_MODE_CELL(instruction->mode);
    at = instruction->table_offset + 2u * c * index;
    *key = xxbyte_amx_cell(instruction->code + at, c);
    v = xxbyte_amx_cell(instruction->code + at + c, c);
    if (xxbyte_amx_mnems[instruction->id].form == XXBYTE_AMX_FORM_CASETBL) *target = amx_target(instruction, at + c, v);
    else *target = v;
    return XXBYTE_STATUS_OK;
}

static xxbyte_status amx_switch_entry(const xxbyte_instruction *instruction, uint32_t index, int64_t *key, int64_t *target)
{
    if (!amx_is(instruction, XXBYTE_AMX_FORM_CASETBL)) return XXBYTE_STATUS_INVALID_ARGUMENT;
    return xxbyte_amx_case_entry(instruction, index, key, target);
}

xxbyte_status xxbyte_amx_list_value(const xxbyte_instruction *instruction, uint32_t index, int64_t *value)
{
    uint32_t c;
    if (!value || !(amx_is(instruction, XXBYTE_AMX_FORM_LIST) || amx_is(instruction, XXBYTE_AMX_FORM_BLOB)) || index >= instruction->table_count)
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    c = XXBYTE_AMX_MODE_CELL(instruction->mode);
    *value = xxbyte_amx_cell(instruction->code + instruction->table_offset + c * index, c);
    return XXBYTE_STATUS_OK;
}

/* ---- text ---- */

static int put_hex(xxbyte_fmt *fmt, int64_t v)
{
    if (v < 0) return xxbyte_fmt_printf(fmt, "-0x%llX", (unsigned long long)(0 - (uint64_t)v));
    return xxbyte_fmt_printf(fmt, "0x%llX", (unsigned long long)v);
}

/* One cell value of a list element or a case key. */
static int put_value(xxbyte_fmt *fmt, uint8_t kind, int64_t v, uint32_t c)
{
    switch (kind) {
        case XXBYTE_AMX_KIND_DATA:
        case XXBYTE_AMX_KIND_NATIVE_ADDRESS: return xxbyte_fmt_printf(fmt, "0x%llX", (unsigned long long)((uint64_t)v & amx_mask(c)));
        default: return xxbyte_fmt_printf(fmt, "%lld", (long long)v);
    }
}

static int put_operand(xxbyte_fmt *fmt, const xxbyte_instruction *insn, uint32_t index)
{
    const xxbyte_operand *op = &insn->operands[index];
    int r;
    switch (op->type) {
        case XXBYTE_OPERAND_IMMEDIATE:
            if (op->flags & XXBYTE_OPERAND_FLAG_SIGNED) return xxbyte_fmt_printf(fmt, "%lld", (long long)op->value);
            return xxbyte_fmt_printf(fmt, "0x%llX", (unsigned long long)op->value);
        case XXBYTE_OPERAND_MEMORY:
            if (op->kind == XXBYTE_AMX_REG_DAT) return xxbyte_fmt_printf(fmt, "0x%llX", (unsigned long long)op->value);
            return xxbyte_fmt_printf(fmt, "%lld", (long long)op->value);
        case XXBYTE_OPERAND_BRANCH:
            r = xxbyte_fmt_resolve(fmt, insn, index);
            if (r) return r > 0;
            return put_hex(fmt, op->value);
        case XXBYTE_OPERAND_INDEX:
            r = xxbyte_fmt_resolve(fmt, insn, index);
            if (r) return r > 0;
            return xxbyte_fmt_printf(fmt, "%lld", (long long)op->value);
        default: return 1;
    }
}

static int amx_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    const xxbyte_amx_mnem *m = &xxbyte_amx_mnems[insn->id];
    uint32_t c = XXBYTE_AMX_MODE_CELL(insn->mode), i;
    switch (m->form) {
        case XXBYTE_AMX_FORM_FIXED:
            for (i = 0; i < insn->operand_count; ++i)
                if (!xxbyte_fmt_str(fmt, i ? ", " : " ") || !put_operand(fmt, insn, i)) return 0;
            return 1;
        case XXBYTE_AMX_FORM_LIST:
        case XXBYTE_AMX_FORM_BLOB:
            for (i = 0; i < insn->table_count; ++i) {
                int64_t v = xxbyte_amx_cell(insn->code + insn->table_offset + c * i, c);
                if (!xxbyte_fmt_str(fmt, i ? ", " : " ")) return 0;
                if (!put_value(fmt, m->form == XXBYTE_AMX_FORM_BLOB ? XXBYTE_AMX_KIND_DATA : m->kinds[0], v, c)) return 0;
            }
            return 1;
        case XXBYTE_AMX_FORM_CASETBL:
        case XXBYTE_AMX_FORM_CASETBL_OVL:
            if (!xxbyte_fmt_str(fmt, " ") || !put_operand(fmt, insn, 1)) return 0;
            for (i = 0; i < insn->table_count; ++i) {
                int64_t key = 0, target = 0;
                xxbyte_amx_case_entry(insn, i, &key, &target);
                if (!xxbyte_fmt_printf(fmt, ", [%lld, ", (long long)key)) return 0;
                if (m->form == XXBYTE_AMX_FORM_CASETBL) {
                    xxbyte_operand e;
                    int r;
                    memset(&e, 0, sizeof(e));
                    e.type = XXBYTE_OPERAND_BRANCH;
                    e.size = c;
                    e.value = target;
                    r = xxbyte_fmt_resolve_entry(fmt, insn, &e);
                    if (r < 0) return 0;
                    if (r == 0 && !put_hex(fmt, target)) return 0;
                } else if (!xxbyte_fmt_printf(fmt, "%lld", (long long)target)) {
                    return 0;
                }
                if (!xxbyte_fmt_char(fmt, ']')) return 0;
            }
            return 1;
        default: return 1;
    }
}

/* ---- public API ---- */

xxbyte_status xxbyte_amx_opcode_info_get(uint32_t mode, uint32_t opcode, xxbyte_amx_opcode_info *info)
{
    uint32_t count = 0, i;
    const uint16_t *map;
    const xxbyte_amx_mnem *m;
    if (!info) return XXBYTE_STATUS_INVALID_ARGUMENT;
    memset(info, 0, sizeof(*info));
    if (amx_check_mode(mode) != XXBYTE_STATUS_OK) return XXBYTE_STATUS_UNSUPPORTED_MODE;
    map = xxbyte_amx_map(mode, &count);
    if (opcode >= count || !map[opcode]) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    m = &xxbyte_amx_mnems[map[opcode]];
    info->mnemonic = m->name;
    info->opcode = opcode;
    info->id = map[opcode];
    info->group = m->group;
    info->form = m->form;
    info->packed = m->packed;
    info->operand_count = m->count;
    info->indirect = m->indirect;
    info->address = m->address;
    for (i = 0; i < 5; ++i) info->kinds[i] = m->kinds[i];
    return XXBYTE_STATUS_OK;
}

static int ieq(const char *a, const char *b)
{
    for (; *a && *b; ++a, ++b) {
        char x = *a >= 'A' && *a <= 'Z' ? (char)(*a + 32) : *a;
        char y = *b >= 'A' && *b <= 'Z' ? (char)(*b + 32) : *b;
        if (x != y) return 0;
    }
    return *a == *b;
}

xxbyte_status xxbyte_amx_find_opcode(uint32_t mode, const char *mnemonic, uint32_t *opcode)
{
    uint32_t count = 0, i;
    const uint16_t *map;
    if (!mnemonic || !opcode) return XXBYTE_STATUS_INVALID_ARGUMENT;
    if (amx_check_mode(mode) != XXBYTE_STATUS_OK) return XXBYTE_STATUS_UNSUPPORTED_MODE;
    map = xxbyte_amx_map(mode, &count);
    for (i = 0; i < count; ++i)
        if (map[i] && ieq(xxbyte_amx_mnems[map[i]].name, mnemonic)) {
            *opcode = i;
            return XXBYTE_STATUS_OK;
        }
    return XXBYTE_STATUS_INVALID_INSTRUCTION;
}

uint32_t xxbyte_amx_opcode_count(uint32_t mode)
{
    uint32_t count = 0;
    if (amx_check_mode(mode) != XXBYTE_STATUS_OK) return 0;
    xxbyte_amx_map(mode, &count);
    return count;
}

static const char *const amx_mode_names[5][3] = {
    {"v7-16", "v7", "v7-64"}, {"v8-16", "v8", "v8-64"}, {"v9-16", "v9", "v9-64"}, {"v10-16", "v10", "v10-64"}, {"v11-16", "v11", "v11-64"},
};

const char *xxbyte_amx_mode_name(uint32_t mode)
{
    uint32_t c = XXBYTE_AMX_MODE_CELL(mode);
    if (amx_check_mode(mode) != XXBYTE_STATUS_OK) return NULL;
    return amx_mode_names[XXBYTE_AMX_MODE_VERSION(mode) - 7u][c == 2 ? 0 : c == 4 ? 1 : 2];
}

xxbyte_status xxbyte_amx_mode_from_name(const char *name, uint32_t *mode)
{
    uint32_t v, c;
    if (!name || !mode) return XXBYTE_STATUS_INVALID_ARGUMENT;
    for (v = 7; v <= 11; ++v)
        for (c = 0; c < 3; ++c)
            if (ieq(name, amx_mode_names[v - 7u][c])) {
                *mode = XXBYTE_AMX_MODE(v, c == 0 ? 2u : c == 1 ? 4u : 8u);
                return XXBYTE_STATUS_OK;
            }
    return XXBYTE_STATUS_UNSUPPORTED_MODE;
}

const xxbyte_family_ops xxbyte_amx_ops = {
    XXBYTE_FAMILY_AMX, XXBYTE_AMX_MODE_DEFAULT, amx_check_mode, amx_decode, amx_switch_entry, amx_format_operands, amx_unit_size, xxbyte_amx_list_file,
};

#endif
