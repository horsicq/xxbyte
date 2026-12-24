/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * JavaScriptCore bytecode (see include/xxbyte/xxbyte_jsc.h): narrow,
 * wide16 and wide32 instructions of an unlinked instruction stream.
 */

#include "xxbyte_jsc_internal.h"

#if XXBYTE_USE_JSC

#include <string.h>

typedef struct jsc_list {
    uint32_t mode;
    const xxbyte_jsc_opcode_info *opcodes;
    const uint32_t *count;
} jsc_list;

static const jsc_list jsc_lists[] = {
    {XXBYTE_JSC_MODE_248, xxbyte_jsc_opcodes_248, &xxbyte_jsc_opcode_count_248},
};

static const jsc_list *jsc_list_of(uint32_t mode)
{
    size_t i;
    for (i = 0; i < sizeof(jsc_lists) / sizeof(jsc_lists[0]); ++i)
        if (jsc_lists[i].mode == mode) return &jsc_lists[i];
    return NULL;
}

static xxbyte_status jsc_check_mode(uint32_t mode)
{
    return jsc_list_of(mode) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

const xxbyte_jsc_opcode_info *xxbyte_jsc_opcode(uint32_t mode, uint32_t id)
{
    const jsc_list *list = jsc_list_of(mode);
    if (!list || id >= *list->count) return NULL;
    return &list->opcodes[id];
}

uint32_t xxbyte_jsc_opcode_count(uint32_t mode)
{
    const jsc_list *list = jsc_list_of(mode);
    return list ? *list->count : 0u;
}

const xxbyte_jsc_opcode_info *xxbyte_jsc_opcode_from_name(uint32_t mode, const char *name)
{
    const jsc_list *list = jsc_list_of(mode);
    uint32_t i;
    if (!list || !name) return NULL;
    if (!strncmp(name, "op_", 3)) name += 3;
    for (i = 0; i < *list->count; ++i)
        if (!strcmp(list->opcodes[i].name, name)) return &list->opcodes[i];
    return NULL;
}

const char *xxbyte_jsc_mode_name(uint32_t mode)
{
    return mode == XXBYTE_JSC_MODE_248 ? "2.48" : NULL;
}

xxbyte_status xxbyte_jsc_mode_from_name(const char *name, uint32_t *mode)
{
    if (!name || !mode) return XXBYTE_STATUS_INVALID_ARGUMENT;
    if (!strcmp(name, "2.48") || !strcmp(name, "248")) {
        *mode = XXBYTE_JSC_MODE_248;
        return XXBYTE_STATUS_OK;
    }
    return XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static const char *const jsc_header_names[5] = {"callerFrame", "returnPC", "codeBlock", "callee", "argumentCountIncludingThis"};

static size_t jsc_put(char *text, size_t capacity, const char *s, size_t n)
{
    if (capacity) {
        size_t k = n < capacity - 1 ? n : capacity - 1;
        memcpy(text, s, k);
        text[k] = 0;
    }
    return n;
}

static size_t jsc_put_number(char *text, size_t capacity, const char *prefix, uint64_t n)
{
    char buf[48], digits[24];
    size_t p = strlen(prefix), d = 0, i;
    memcpy(buf, prefix, p);
    do {
        digits[d++] = (char)('0' + n % 10u);
        n /= 10u;
    } while (n);
    for (i = 0; i < d; ++i) buf[p + i] = digits[d - 1 - i];
    return jsc_put(text, capacity, buf, p + d);
}

size_t xxbyte_jsc_register_name(int64_t offset, char *text, size_t capacity)
{
    if (offset >= XXBYTE_JSC_FIRST_CONSTANT_REGISTER) return jsc_put_number(text, capacity, "const", (uint64_t)(offset - XXBYTE_JSC_FIRST_CONSTANT_REGISTER));
    if (offset < 0) return jsc_put_number(text, capacity, "loc", (uint64_t)(-1 - offset));
    if (offset < XXBYTE_JSC_THIS_REGISTER) return jsc_put(text, capacity, jsc_header_names[offset], strlen(jsc_header_names[offset]));
    if (offset == XXBYTE_JSC_THIS_REGISTER) return jsc_put(text, capacity, "this", 4);
    return jsc_put_number(text, capacity, "arg", (uint64_t)(offset - XXBYTE_JSC_THIS_REGISTER));
}

/* Slot readers: unsigned and signed value of the slot at p of width w. */
static uint32_t jsc_slot(const uint8_t *p, uint32_t w)
{
    return w == 1 ? p[0] : w == 2 ? xxbyte_u16le(p) : xxbyte_u32le(p);
}

static int64_t jsc_signed(uint32_t raw, uint32_t w)
{
    return xxbyte_sext(raw, w * 8u);
}

static const xxbyte_jsc_jump_target *jsc_out_of_line(const xxbyte_jsc_context *ctx, uint64_t address)
{
    uint32_t i;
    if (!ctx || !ctx->jump_targets) return NULL;
    for (i = 0; i < ctx->jump_target_count; ++i)
        if ((uint64_t)ctx->jump_targets[i].offset == address) return &ctx->jump_targets[i];
    return NULL;
}

/* The operand of one slot (raw, width w) of kind at instruction address. */
static void jsc_slot_operand(uint8_t kind, uint32_t raw, uint32_t width, uint64_t address, const xxbyte_jsc_context *ctx, xxbyte_operand *o)
{
    memset(o, 0, sizeof(*o));
    o->size = width;
    switch (kind) {
        case XXBYTE_JSC_ARG_REGISTER: {
            int64_t v = jsc_signed(raw, width), offset = v;
            uint16_t flags = XXBYTE_OPERAND_FLAG_SIGNED;
            if (width < 4) {
                int64_t first = width == 1 ? 16 : 64;
                if (v >= first) {
                    offset = XXBYTE_JSC_FIRST_CONSTANT_REGISTER + (v - first);
                    flags |= XXBYTE_JSC_OPERAND_FLAG_CONSTANT;
                }
            } else if (v >= XXBYTE_JSC_FIRST_CONSTANT_REGISTER) {
                flags |= XXBYTE_JSC_OPERAND_FLAG_CONSTANT;
            }
            o->type = XXBYTE_OPERAND_REGISTER;
            o->value = offset;
            o->flags = flags;
            o->extra = (uint64_t)v;
            break;
        }
        case XXBYTE_JSC_ARG_LABEL: {
            int64_t rel = jsc_signed(raw, width);
            if (rel == 0) {
                const xxbyte_jsc_jump_target *t = jsc_out_of_line(ctx, address);
                o->flags = XXBYTE_JSC_OPERAND_FLAG_OUT_OF_LINE;
                if (t) rel = t->target_offset;
            }
            o->type = XXBYTE_OPERAND_BRANCH;
            o->value = (int64_t)(address + (uint64_t)rel);
            o->extra = (uint64_t)jsc_signed(raw, width);
            break;
        }
        case XXBYTE_JSC_ARG_INT:
            o->type = XXBYTE_OPERAND_IMMEDIATE;
            o->value = jsc_signed(raw, width);
            o->flags = XXBYTE_OPERAND_FLAG_SIGNED;
            break;
        case XXBYTE_JSC_ARG_BOOL:
            o->type = XXBYTE_OPERAND_IMMEDIATE;
            o->value = raw;
            o->flags = XXBYTE_JSC_OPERAND_FLAG_BOOL;
            break;
        case XXBYTE_JSC_ARG_IDENTIFIER:
        case XXBYTE_JSC_ARG_FUNCTION:
        case XXBYTE_JSC_ARG_JUMP_TABLE:
        case XXBYTE_JSC_ARG_METADATA:
            o->type = XXBYTE_OPERAND_INDEX;
            o->kind = (uint8_t)(kind == XXBYTE_JSC_ARG_IDENTIFIER   ? XXBYTE_JSC_INDEX_IDENTIFIER
                                : kind == XXBYTE_JSC_ARG_FUNCTION   ? XXBYTE_INDEX_FUNCTION
                                : kind == XXBYTE_JSC_ARG_JUMP_TABLE ? XXBYTE_JSC_INDEX_JUMP_TABLE
                                                                    : XXBYTE_JSC_INDEX_METADATA);
            o->value = raw;
            break;
        default:
            o->type = XXBYTE_OPERAND_IMMEDIATE;
            o->value = raw;
            break;
    }
}

/* Width of a decoded instruction's slots and the offset of its first slot. */
static uint32_t jsc_width_of(const xxbyte_instruction *insn, uint32_t *head)
{
    uint32_t w = (insn->opcode & XXBYTE_JSC_OPCODE_WIDE32) ? 4u : (insn->opcode & XXBYTE_JSC_OPCODE_WIDE16) ? 2u : 1u;
    *head = w == 1 ? 1u : 1u + w;
    return w;
}

static xxbyte_status jsc_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    const jsc_list *list = jsc_list_of(mode);
    const xxbyte_jsc_context *ctx = (const xxbyte_jsc_context *)context;
    const xxbyte_jsc_opcode_info *op;
    uint32_t id = code[0], width = 1, head = 1, i, wide = 0, stored;
    size_t size;

    if (!list) return XXBYTE_STATUS_UNSUPPORTED_MODE;
    if (id >= *list->count) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    op = &list->opcodes[id];
    if (op->flags & XXBYTE_JSC_OPCODE_PREFIX) {
        uint32_t raw;
        width = strcmp(op->name, "wide16") == 0 ? 2u : 4u;
        wide = width == 2 ? 1u : 2u;
        if (code_size < 1u + width) return XXBYTE_STATUS_TRUNCATED;
        raw = jsc_slot(code + 1, width);
        if (raw >= *list->count) return XXBYTE_STATUS_INVALID_INSTRUCTION;
        id = raw;
        op = &list->opcodes[id];
        if (op->flags & XXBYTE_JSC_OPCODE_PREFIX) return XXBYTE_STATUS_INVALID_INSTRUCTION;
        head = 1u + width;
    }
    size = (size_t)head + (size_t)op->operand_count * width;
    if (code_size < size) return XXBYTE_STATUS_TRUNCATED;

    insn->size = (uint32_t)size;
    insn->opcode = id | (wide == 1 ? XXBYTE_JSC_OPCODE_WIDE16 : wide == 2 ? XXBYTE_JSC_OPCODE_WIDE32 : 0u);
    insn->id = wide * *list->count + id + 1u;
    insn->group = op->group;
    insn->mnemonic = wide == 0 ? op->name : wide == 1 ? op->name_wide16 : op->name_wide32;
    /* More slots than XXBYTE_MAX_OPERANDS: the last operand holds the rest
     * as bytes (xxbyte_jsc_operand reads them). */
    stored = op->operand_count <= XXBYTE_MAX_OPERANDS ? op->operand_count : XXBYTE_MAX_OPERANDS - 1u;
    for (i = 0; i < stored; ++i)
        jsc_slot_operand(op->kinds[i], jsc_slot(code + head + i * width, width), width, address, ctx, &insn->operands[i]);
    insn->operand_count = stored;
    if (stored < op->operand_count) {
        xxbyte_operand *o = &insn->operands[insn->operand_count++];
        memset(o, 0, sizeof(*o));
        o->type = XXBYTE_OPERAND_BYTES;
        o->flags = XXBYTE_JSC_OPERAND_FLAG_TAIL;
        o->value = (int64_t)(head + stored * width);
        o->size = (op->operand_count - stored) * width;
        o->extra = op->operand_count - stored;
    }
    return XXBYTE_STATUS_OK;
}

static const xxbyte_jsc_opcode_info *jsc_info_of(const xxbyte_instruction *insn)
{
    const xxbyte_jsc_opcode_info *op;
    if (!insn || insn->family != XXBYTE_FAMILY_JSC || insn->size == 0) return NULL;
    op = xxbyte_jsc_opcode(insn->mode, insn->opcode & 0xFFFFu);
    if (!op) return NULL;
    if (op->operand_count <= XXBYTE_MAX_OPERANDS ? insn->operand_count != op->operand_count : insn->operand_count != XXBYTE_MAX_OPERANDS) return NULL;
    return op;
}

uint32_t xxbyte_jsc_operand_count(const xxbyte_instruction *insn)
{
    const xxbyte_jsc_opcode_info *op = jsc_info_of(insn);
    return op ? op->operand_count : 0u;
}

xxbyte_status xxbyte_jsc_operand(const xxbyte_instruction *insn, uint32_t index, xxbyte_operand *operand)
{
    const xxbyte_jsc_opcode_info *op = jsc_info_of(insn);
    uint32_t head, width;
    if (!op || !operand || index >= op->operand_count) return XXBYTE_STATUS_INVALID_ARGUMENT;
    if (op->operand_count <= XXBYTE_MAX_OPERANDS || index < XXBYTE_MAX_OPERANDS - 1u) {
        *operand = insn->operands[index];
        return XXBYTE_STATUS_OK;
    }
    if (!insn->code) return XXBYTE_STATUS_INVALID_ARGUMENT;
    width = jsc_width_of(insn, &head);
    /* tail slots are never jumps: no context needed */
    jsc_slot_operand(op->kinds[index], jsc_slot(insn->code + head + index * width, width), width, insn->address, NULL, operand);
    return XXBYTE_STATUS_OK;
}

static int jsc_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    const xxbyte_jsc_opcode_info *op = jsc_info_of(insn);
    uint32_t i;
    if (!op) return 0;
    for (i = 0; i < op->operand_count; ++i) {
        xxbyte_operand value;
        const xxbyte_operand *o = &value;
        int direct = i < insn->operand_count && !(insn->operands[i].flags & XXBYTE_JSC_OPERAND_FLAG_TAIL);
        if (xxbyte_jsc_operand(insn, i, &value) != XXBYTE_STATUS_OK) return 0;
        if (!xxbyte_fmt_str(fmt, i ? ", " : " ") || !xxbyte_fmt_str(fmt, op->operand_names[i]) || !xxbyte_fmt_char(fmt, ':')) return 0;
        if (o->type == XXBYTE_OPERAND_REGISTER) {
            char name[40];
            xxbyte_jsc_register_name(o->value, name, sizeof(name));
            if (!xxbyte_fmt_str(fmt, name)) return 0;
            continue;
        }
        if (o->type == XXBYTE_OPERAND_INDEX || o->type == XXBYTE_OPERAND_BRANCH) {
            int r = direct ? xxbyte_fmt_resolve(fmt, insn, i) : xxbyte_fmt_resolve_entry(fmt, insn, o);
            if (r < 0) return 0;
            if (r > 0) continue;
        }
        if (o->type == XXBYTE_OPERAND_BRANCH) {
            int64_t rel = (int64_t)o->extra;
            if (rel == 0 && (o->flags & XXBYTE_JSC_OPERAND_FLAG_OUT_OF_LINE) && (uint64_t)o->value == insn->address) {
                if (!xxbyte_fmt_char(fmt, '0')) return 0;
            } else if (!xxbyte_fmt_printf(fmt, "%lld(->%lld)", (long long)rel, (long long)o->value)) {
                return 0;
            }
        } else if (o->flags & XXBYTE_JSC_OPERAND_FLAG_BOOL && (o->value == 0 || o->value == 1)) {
            if (!xxbyte_fmt_str(fmt, o->value ? "true" : "false")) return 0;
        } else if (o->flags & XXBYTE_OPERAND_FLAG_SIGNED) {
            if (!xxbyte_fmt_printf(fmt, "%lld", (long long)o->value)) return 0;
        } else if (!xxbyte_fmt_printf(fmt, "%llu", (unsigned long long)o->value)) {
            return 0;
        }
    }
    return 1;
}

static int jsc_is_switch(const xxbyte_instruction *insn, int *string)
{
    const xxbyte_jsc_opcode_info *op = jsc_info_of(insn);
    if (!op || !(op->group & XXBYTE_GROUP_SWITCH) || insn->operand_count < 1 || insn->operands[0].type != XXBYTE_OPERAND_INDEX) return 0;
    *string = strcmp(op->name, "switch_string") == 0;
    return 1;
}

static const void *jsc_table_of(const xxbyte_jsc_context *context, const xxbyte_instruction *insn, int *string)
{
    uint64_t t;
    if (!context || !jsc_is_switch(insn, string)) return NULL;
    t = (uint64_t)insn->operands[0].value;
    if (*string) return context->string_tables && t < context->string_table_count ? (const void *)&context->string_tables[t] : NULL;
    return context->switch_tables && t < context->switch_table_count ? (const void *)&context->switch_tables[t] : NULL;
}

uint32_t xxbyte_jsc_switch_case_count(const xxbyte_jsc_context *context, const xxbyte_instruction *insn)
{
    int string = 0;
    const void *table = jsc_table_of(context, insn, &string);
    if (!table) return 0;
    return string ? ((const xxbyte_jsc_string_table *)table)->count : ((const xxbyte_jsc_simple_table *)table)->count;
}

xxbyte_status xxbyte_jsc_switch_default(const xxbyte_jsc_context *context, const xxbyte_instruction *insn, int64_t *target)
{
    int string = 0;
    const void *table = jsc_table_of(context, insn, &string);
    int32_t offset;
    if (!table || !target) return XXBYTE_STATUS_INVALID_ARGUMENT;
    offset = string ? ((const xxbyte_jsc_string_table *)table)->default_offset : ((const xxbyte_jsc_simple_table *)table)->default_offset;
    *target = (int64_t)(insn->address + (uint64_t)(int64_t)offset);
    return XXBYTE_STATUS_OK;
}

xxbyte_status xxbyte_jsc_switch_case(const xxbyte_jsc_context *context, const xxbyte_instruction *insn, uint32_t index, int64_t *key,
                                     const char **string_key, int64_t *target)
{
    int string = 0;
    const void *table = jsc_table_of(context, insn, &string);
    int32_t offset, def;
    if (!table || index >= xxbyte_jsc_switch_case_count(context, insn)) return XXBYTE_STATUS_INVALID_ARGUMENT;
    if (string) {
        const xxbyte_jsc_string_table *s = (const xxbyte_jsc_string_table *)table;
        if (!s->offsets) return XXBYTE_STATUS_INVALID_ARGUMENT;
        offset = s->offsets[index];
        def = s->default_offset;
        if (key) *key = index;
        if (string_key) *string_key = s->keys ? s->keys[index] : NULL;
    } else {
        const xxbyte_jsc_simple_table *s = (const xxbyte_jsc_simple_table *)table;
        if (!s->offsets) return XXBYTE_STATUS_INVALID_ARGUMENT;
        offset = s->offsets[index];
        def = s->default_offset;
        if (key) *key = (int64_t)s->min + index;
        if (string_key) *string_key = NULL;
    }
    if (target) *target = (int64_t)(insn->address + (uint64_t)(int64_t)(offset ? offset : def));
    return XXBYTE_STATUS_OK;
}

const xxbyte_family_ops xxbyte_jsc_ops = {
    XXBYTE_FAMILY_JSC, XXBYTE_JSC_MODE_DEFAULT, jsc_check_mode, jsc_decode, NULL, jsc_format_operands, NULL, NULL,
};

#endif
