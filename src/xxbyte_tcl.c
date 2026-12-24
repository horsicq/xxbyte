/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Tcl 8.6 / 9.0 bytecode: one instruction per decode, text as
 * tcl::unsupported::disassemble prints it.
 */

#include "xxbyte_tcl_internal.h"

#include <string.h>

#if XXBYTE_USE_TCL

#define TCL_CLASS_COUNT 13u
#define TCL_LITERAL_LIMIT 40u

static const char *const tcl_classes[TCL_CLASS_COUNT] = {"alnum", "alpha", "ascii", "control", "digit", "graph", "lower",
                                                         "print", "punct", "space", "upper", "word",  "xdigit"};

int xxbyte_tcl_mode_ok(uint32_t mode)
{
    return mode == XXBYTE_TCL_MODE_86 || mode == XXBYTE_TCL_MODE_90;
}

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static void add(xxbyte_instruction *insn, uint8_t type, uint8_t kind, uint16_t flags, uint32_t size, int64_t value, uint64_t extra)
{
    xxbyte_operand *op = &insn->operands[insn->operand_count++];
    op->type = type;
    op->kind = kind;
    op->flags = flags;
    op->size = size;
    op->value = value;
    op->extra = extra;
}

xxbyte_status xxbyte_tcl_decode_insn(uint32_t mode, const xxbyte_tcl_context *context, const uint8_t *code, size_t size, uint64_t address,
                                     xxbyte_instruction *insn)
{
    uint32_t count, i, at = 1;
    const tcl_op *table = xxbyte_tcl_table(mode, &count);
    const tcl_op *op;

    if (size == 0) {
        return XXBYTE_STATUS_END_OF_INPUT;
    }
    if (code[0] >= count) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    op = &table[code[0]];
    if (size < op->size) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    for (i = 0; i < 2 && op->type[i] != XXBYTE_TCL_OPERAND_NONE; ++i) {
        uint32_t type = op->type[i];
        uint32_t width = (type == XXBYTE_TCL_OPERAND_INT1 || type == XXBYTE_TCL_OPERAND_UINT1 || type == XXBYTE_TCL_OPERAND_LVT1 ||
                          type == XXBYTE_TCL_OPERAND_OFFSET1 || type == XXBYTE_TCL_OPERAND_LIT1 || type == XXBYTE_TCL_OPERAND_SCLS1)
                             ? 1u
                             : 4u;
        uint32_t raw = width == 1 ? code[at] : be32(code + at);
        int64_t sval = width == 1 ? (int64_t)(int8_t)raw : (int64_t)(int32_t)raw;
        uint64_t ctx = (uint64_t)(uintptr_t)context;
        switch (type) {
            case XXBYTE_TCL_OPERAND_INT1:
            case XXBYTE_TCL_OPERAND_INT4:
                add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, XXBYTE_OPERAND_FLAG_SIGNED | XXBYTE_TCL_OPERAND_FLAG_PLUS, width, sval, 0);
                break;
            case XXBYTE_TCL_OPERAND_UINT1:
            case XXBYTE_TCL_OPERAND_UINT4: add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, 0, width, (int64_t)raw, 0); break;
            case XXBYTE_TCL_OPERAND_IDX4:
                add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, XXBYTE_OPERAND_FLAG_SIGNED | XXBYTE_TCL_OPERAND_FLAG_END, width, sval, 0);
                break;
            case XXBYTE_TCL_OPERAND_LVT1:
            case XXBYTE_TCL_OPERAND_LVT4:
                if (context != NULL && raw >= context->local_count) {
                    return XXBYTE_STATUS_INVALID_INSTRUCTION;
                }
                add(insn, XXBYTE_OPERAND_INDEX, XXBYTE_INDEX_LOCAL, 0, width, (int64_t)raw, ctx);
                break;
            case XXBYTE_TCL_OPERAND_AUX4:
                if (context != NULL && raw >= context->aux_count) {
                    return XXBYTE_STATUS_INVALID_INSTRUCTION;
                }
                add(insn, XXBYTE_OPERAND_INDEX, XXBYTE_TCL_INDEX_AUX, 0, width, (int64_t)raw, ctx);
                break;
            case XXBYTE_TCL_OPERAND_OFFSET1:
            case XXBYTE_TCL_OPERAND_OFFSET4:
                add(insn, XXBYTE_OPERAND_BRANCH, 0, XXBYTE_OPERAND_FLAG_SIGNED, width, (int64_t)(address + (uint64_t)sval), (uint64_t)sval);
                break;
            case XXBYTE_TCL_OPERAND_LIT1:
            case XXBYTE_TCL_OPERAND_LIT4:
                if (context != NULL && raw >= context->literal_count) {
                    return XXBYTE_STATUS_INVALID_INSTRUCTION;
                }
                add(insn, XXBYTE_OPERAND_INDEX, XXBYTE_INDEX_CONSTANT, 0, width, (int64_t)raw, ctx);
                break;
            case XXBYTE_TCL_OPERAND_SCLS1:
                if (raw >= TCL_CLASS_COUNT) {
                    return XXBYTE_STATUS_INVALID_INSTRUCTION;
                }
                add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, XXBYTE_TCL_OPERAND_FLAG_CLASS, width, (int64_t)raw, 0);
                break;
            default: return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
        at += width;
    }
    insn->size = op->size;
    insn->opcode = code[0];
    insn->id = op->id;
    insn->mnemonic = xxbyte_tcl_name(op->id);
    insn->group = xxbyte_tcl_group(op->id);
    if ((insn->group & XXBYTE_GROUP_SWITCH) != 0) {
        const xxbyte_tcl_aux *aux = context != NULL ? &context->aux[insn->operands[0].value] : NULL;
        if (aux != NULL && aux->type == XXBYTE_TCL_AUX_JUMPTABLE && aux->count != 0) {
            insn->table_count = aux->count;
            insn->table_offset = 0;
        } else {
            insn->group &= ~(uint32_t)XXBYTE_GROUP_SWITCH;
        }
    }
    return XXBYTE_STATUS_OK;
}

static xxbyte_status tcl_check_mode(uint32_t mode)
{
    return xxbyte_tcl_mode_ok(mode) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static xxbyte_status tcl_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    return xxbyte_tcl_decode_insn(mode, (const xxbyte_tcl_context *)context, code, code_size, address, insn);
}

static const xxbyte_tcl_aux *switch_aux(const xxbyte_instruction *insn)
{
    const xxbyte_tcl_context *context;

    if (insn->operand_count == 0 || insn->operands[0].kind != XXBYTE_TCL_INDEX_AUX || insn->operands[0].extra == 0) {
        return NULL;
    }
    context = (const xxbyte_tcl_context *)(uintptr_t)insn->operands[0].extra;
    if ((uint64_t)insn->operands[0].value >= context->aux_count) {
        return NULL;
    }
    return &context->aux[insn->operands[0].value];
}

static xxbyte_status tcl_switch_entry(const xxbyte_instruction *insn, uint32_t index, int64_t *key, int64_t *target)
{
    const xxbyte_tcl_aux *aux = switch_aux(insn);

    if (aux == NULL || aux->type != XXBYTE_TCL_AUX_JUMPTABLE || index >= aux->count) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    *key = (int64_t)index;
    *target = (int64_t)(insn->address + (uint64_t)(int64_t)aux->entries[index].offset);
    return XXBYTE_STATUS_OK;
}

xxbyte_status xxbyte_tcl_jump_entry_get(const xxbyte_instruction *instruction, uint32_t index, xxbyte_tcl_jump_entry *entry)
{
    const xxbyte_tcl_aux *aux;

    if (instruction == NULL || entry == NULL || instruction->family != XXBYTE_FAMILY_TCL) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    aux = switch_aux(instruction);
    if (aux == NULL || aux->type != XXBYTE_TCL_AUX_JUMPTABLE || index >= aux->count) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    *entry = aux->entries[index];
    return XXBYTE_STATUS_OK;
}

/* One character of Tcl's internal UTF-8 from standard UTF-8 (lenient:
 * a byte that starts no valid sequence is that Latin-1 character, as
 * TclUtfToUniChar reads it). */
static size_t utf8_char(const uint8_t *p, size_t n, uint32_t *ch)
{
    uint32_t c = p[0];
    size_t len, i;

    if (c < 0x80) {
        *ch = c;
        return 1;
    }
    if (c >= 0xC2 && c < 0xE0) {
        len = 2;
        c &= 0x1F;
    } else if (c >= 0xE0 && c < 0xF0) {
        len = 3;
        c &= 0x0F;
    } else if (c >= 0xF0 && c < 0xF5) {
        len = 4;
        c &= 0x07;
    } else if (c == 0xC0 && n >= 2 && p[1] == 0x80) {
        *ch = 0; /* Tcl's own encoding of NUL */
        return 2;
    } else {
        *ch = c;
        return 1;
    }
    if (len > n) {
        *ch = p[0];
        return 1;
    }
    for (i = 1; i < len; ++i) {
        if ((p[i] & 0xC0) != 0x80) {
            *ch = p[0];
            return 1;
        }
        c = (c << 6) | (p[i] & 0x3F);
    }
    if ((len == 3 && c < 0x800) || (len == 4 && (c < 0x10000 || c > 0x10FFFF))) {
        *ch = p[0];
        return 1;
    }
    *ch = c;
    return len;
}

/* Bytes of a character in the interpreter's string representation. */
static size_t internal_size(uint32_t mode, uint32_t ch)
{
    if (ch == 0) {
        return 2;
    }
    if (ch < 0x80) {
        return 1;
    }
    if (ch < 0x800) {
        return 2;
    }
    if (ch < 0x10000) {
        return 3;
    }
    return mode == XXBYTE_TCL_MODE_86 ? 6 : 4;
}

size_t xxbyte_tcl_internal_length(uint32_t mode, const char *text, size_t size)
{
    const uint8_t *p = (const uint8_t *)text;
    size_t at = 0, total = 0;

    while (at < size) {
        uint32_t ch;
        at += utf8_char(p + at, size - at, &ch);
        total += internal_size(mode, ch);
    }
    return total;
}

/* The byte position in text of the internal offset (clamped to size). */
size_t xxbyte_tcl_internal_offset(uint32_t mode, const char *text, size_t size, size_t offset)
{
    const uint8_t *p = (const uint8_t *)text;
    size_t at = 0, internal = 0;

    while (at < size && internal < offset) {
        uint32_t ch;
        at += utf8_char(p + at, size - at, &ch);
        internal += internal_size(mode, ch);
    }
    return at;
}

int xxbyte_tcl_print_source(xx_buf_t *out, uint32_t mode, const char *text, size_t size, size_t limit, int to_end_of_text)
{
    const uint8_t *p = (const uint8_t *)text;
    size_t at = 0, written = 0;
    size_t max = to_end_of_text ? limit : xxbyte_tcl_internal_length(mode, text, size);

    if (!to_end_of_text && max > limit) {
        max = limit;
    }
    if (!xx_buf_append_char(out, '"')) {
        return 0;
    }
    while (at < size && written < max) {
        uint32_t ch;
        at += utf8_char(p + at, size - at, &ch);
        switch (ch) {
            case '"': xx_buf_append_str(out, "\\\""); written += 2; continue;
            case '\f': xx_buf_append_str(out, "\\f"); written += 2; continue;
            case '\n': xx_buf_append_str(out, "\\n"); written += 2; continue;
            case '\r': xx_buf_append_str(out, "\\r"); written += 2; continue;
            case '\t': xx_buf_append_str(out, "\\t"); written += 2; continue;
            case '\v': xx_buf_append_str(out, "\\v"); written += 2; continue;
            default: break;
        }
        if (ch >= 0xD800 && ch < 0xDC00 && at < size) {
            /* a CESU-8 surrogate pair is one character to Tcl */
            uint32_t low;
            size_t n = utf8_char(p + at, size - at, &low);
            if (low >= 0xDC00 && low < 0xE000) {
                ch = 0x10000 + ((ch - 0xD800) << 10) + (low - 0xDC00);
                at += n;
            }
        }
        if (ch < 0x20 || ch >= 0x7F) {
            if (ch > 0xFFFF) {
                xx_buf_appendf(out, "\\U%08x", (unsigned)ch);
                written += 10;
            } else {
                xx_buf_appendf(out, "\\u%04x", (unsigned)ch);
                written += 6;
            }
        } else {
            xx_buf_append_char(out, (char)ch);
            written += 1;
        }
    }
    if (at < size) {
        xx_buf_append_str(out, "...");
    }
    return xx_buf_append_char(out, '"') ? 1 : 0;
}

static const xxbyte_tcl_context *operand_context(const xxbyte_operand *op)
{
    return (const xxbyte_tcl_context *)(uintptr_t)op->extra;
}

static int format_operand(const xxbyte_instruction *insn, uint32_t index, xxbyte_fmt *fmt)
{
    const xxbyte_operand *op = &insn->operands[index];

    if (op->type == XXBYTE_OPERAND_INDEX || op->type == XXBYTE_OPERAND_BRANCH) {
        int resolved = xxbyte_fmt_resolve(fmt, insn, index);
        if (resolved != 0) {
            return resolved > 0;
        }
    }
    switch (op->type) {
        case XXBYTE_OPERAND_BRANCH: {
            int64_t offset = (int64_t)op->extra;
            return xxbyte_fmt_printf(fmt, offset >= 0 ? "+%lld" : "%lld", (long long)offset);
        }
        case XXBYTE_OPERAND_INDEX:
            if (op->kind == XXBYTE_INDEX_LOCAL) {
                return xxbyte_fmt_str(fmt, "%v") && xxbyte_fmt_printf(fmt, "%llu", (unsigned long long)op->value);
            }
            return xxbyte_fmt_printf(fmt, "%llu", (unsigned long long)op->value);
        default: break;
    }
    if ((op->flags & XXBYTE_TCL_OPERAND_FLAG_CLASS) != 0) {
        return xxbyte_fmt_str(fmt, tcl_classes[op->value % TCL_CLASS_COUNT]);
    }
    if ((op->flags & XXBYTE_TCL_OPERAND_FLAG_END) != 0) {
        if (op->value >= -1) {
            return xxbyte_fmt_printf(fmt, "%lld", (long long)op->value);
        }
        if (op->value == -2) {
            return xxbyte_fmt_str(fmt, "end");
        }
        return xxbyte_fmt_printf(fmt, "end-%lld", (long long)(-2 - op->value));
    }
    if ((op->flags & XXBYTE_TCL_OPERAND_FLAG_PLUS) != 0) {
        return xxbyte_fmt_printf(fmt, op->value >= 0 ? "+%lld" : "%lld", (long long)op->value);
    }
    if (op->size == 4 && insn->mode == XXBYTE_TCL_MODE_86) {
        /* 8.6 prints a UINT4 through a signed int widened to size_t */
        return xxbyte_fmt_printf(fmt, "%llu", (unsigned long long)(int64_t)(int32_t)(uint32_t)op->value);
    }
    return xxbyte_fmt_printf(fmt, "%llu", (unsigned long long)op->value);
}

static int format_comment(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    uint32_t i;

    if (insn->mnemonic != NULL && strcmp(insn->mnemonic, "startCommand") == 0 && insn->operand_count == 2) {
        return xxbyte_fmt_printf(fmt, "\t# next cmd at pc %u, %u cmds start here", (unsigned)(uint32_t)insn->operands[0].value,
                                 (unsigned)(uint32_t)insn->operands[1].value);
    }
    for (i = 0; i < insn->operand_count; ++i) {
        const xxbyte_operand *op = &insn->operands[i];
        const xxbyte_tcl_context *context = operand_context(op);
        if (op->type == XXBYTE_OPERAND_BRANCH) {
            return xxbyte_fmt_printf(fmt, "\t# pc %u", (unsigned)(uint32_t)op->value);
        }
        if (op->type == XXBYTE_OPERAND_INDEX && op->kind == XXBYTE_INDEX_CONSTANT && context != NULL &&
            (uint64_t)op->value < context->literal_count) {
            const xxbyte_tcl_string *s = &context->literals[op->value];
            return xxbyte_fmt_str(fmt, "\t# ") && xxbyte_tcl_print_source(fmt->out, insn->mode, s->data, s->size, TCL_LITERAL_LIMIT, 0);
        }
        if (op->type == XXBYTE_OPERAND_INDEX && op->kind == XXBYTE_INDEX_LOCAL && context != NULL && (uint64_t)op->value < context->local_count) {
            const xxbyte_tcl_local *local = &context->locals[op->value];
            if (local->name.size == 0) {
                return xxbyte_fmt_printf(fmt, "\t# temp var %u", (unsigned)op->value);
            }
            return xxbyte_fmt_str(fmt, "\t# var ") &&
                   xxbyte_tcl_print_source(fmt->out, insn->mode, local->name.data, local->name.size, TCL_LITERAL_LIMIT, 0);
        }
    }
    return 1;
}

int xxbyte_tcl_format_body(const xxbyte_instruction *insn, xxbyte_fmt *fmt, int tcl_style)
{
    uint32_t i;

    for (i = 0; i < insn->operand_count; ++i) {
        if (tcl_style) {
            if (!format_operand(insn, i, fmt) || !xxbyte_fmt_char(fmt, ' ')) {
                return 0;
            }
        } else if (!xxbyte_fmt_char(fmt, ' ') || !format_operand(insn, i, fmt)) {
            return 0;
        }
    }
    return format_comment(insn, fmt);
}

static int tcl_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    return xxbyte_tcl_format_body(insn, fmt, 0);
}

const xxbyte_family_ops xxbyte_tcl_ops = {
    XXBYTE_FAMILY_TCL, XXBYTE_TCL_MODE_DEFAULT, tcl_check_mode, tcl_decode, tcl_switch_entry, tcl_format_operands, NULL, xxbyte_tcl_list_file,
};

xxbyte_status xxbyte_tcl_opcode_info_get(uint32_t mode, uint32_t opcode, xxbyte_tcl_opcode_info *info)
{
    uint32_t count;
    const tcl_op *table;
    const tcl_op *op;

    if (info == NULL) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    memset(info, 0, sizeof(*info));
    if (!xxbyte_tcl_mode_ok(mode)) {
        return XXBYTE_STATUS_UNSUPPORTED_MODE;
    }
    table = xxbyte_tcl_table(mode, &count);
    if (opcode >= count) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    op = &table[opcode];
    info->name = xxbyte_tcl_name(op->id);
    info->id = op->id;
    info->size = op->size;
    info->stack_effect = op->stack;
    info->operand_type[0] = op->type[0];
    info->operand_type[1] = op->type[1];
    info->operand_count = op->type[0] == 0 ? 0u : (op->type[1] == 0 ? 1u : 2u);
    return XXBYTE_STATUS_OK;
}

int32_t xxbyte_tcl_opcode_from_name(uint32_t mode, const char *name)
{
    uint32_t count, i;
    const tcl_op *table;

    if (name == NULL || !xxbyte_tcl_mode_ok(mode)) {
        return -1;
    }
    table = xxbyte_tcl_table(mode, &count);
    for (i = 0; i < count; ++i) {
        if (strcmp(xxbyte_tcl_name(table[i].id), name) == 0) {
            return (int32_t)i;
        }
    }
    return -1;
}

const char *xxbyte_tcl_class_name(uint32_t index)
{
    return index < TCL_CLASS_COUNT ? tcl_classes[index] : NULL;
}

const char *xxbyte_tcl_mode_name(uint32_t mode)
{
    if (mode == XXBYTE_TCL_MODE_86) {
        return "8.6";
    }
    if (mode == XXBYTE_TCL_MODE_90) {
        return "9.0";
    }
    return NULL;
}

xxbyte_status xxbyte_tcl_mode_from_name(const char *name, uint32_t *mode)
{
    if (name == NULL || mode == NULL) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    if (strcmp(name, "8.6") == 0 || strcmp(name, "86") == 0 || strcmp(name, "tcl86") == 0) {
        *mode = XXBYTE_TCL_MODE_86;
        return XXBYTE_STATUS_OK;
    }
    if (strcmp(name, "9.0") == 0 || strcmp(name, "90") == 0 || strcmp(name, "tcl90") == 0) {
        *mode = XXBYTE_TCL_MODE_90;
        return XXBYTE_STATUS_OK;
    }
    return XXBYTE_STATUS_UNSUPPORTED_MODE;
}

#else
typedef int xxbyte_tcl_disabled;
#endif
