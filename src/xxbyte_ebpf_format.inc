/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/* Formatting. Every letter the family prints goes through ebpf_put, which
 * uppercases it for XXBYTE_FORMAT_UPPERCASE; numbers are printed apart. */

static int ebpf_put(xxbyte_fmt *fmt, const char *text)
{
    if ((fmt->flags & XXBYTE_FORMAT_UPPERCASE) == 0) {
        return xxbyte_fmt_str(fmt, text);
    }
    for (; *text != '\0'; ++text) {
        char c = *text;
        if (c >= 'a' && c <= 'z') {
            c = (char)(c - 'a' + 'A');
        }
        if (!xxbyte_fmt_char(fmt, c)) {
            return 0;
        }
    }
    return 1;
}

/* "0x1f" or "-0x1f". */
static int ebpf_hex(xxbyte_fmt *fmt, int64_t value)
{
    uint64_t magnitude = (uint64_t)value;
    const char *sign = "";

    if (value < 0) {
        magnitude = 0u - magnitude;
        sign = "-";
    }
    return xxbyte_fmt_printf(fmt, "%s0x%llx", sign, (unsigned long long)magnitude);
}

static int ebpf_reg(xxbyte_fmt *fmt, const xxbyte_operand *operand)
{
    return ebpf_put(fmt, operand->extra == EBPF_W ? "w" : "r") && xxbyte_fmt_printf(fmt, "%u", (unsigned)operand->value);
}

/* "r1 + 0x4" or "r10 - 0x8". */
static int ebpf_address(xxbyte_fmt *fmt, const xxbyte_operand *operand)
{
    uint64_t magnitude = (uint64_t)operand->value;
    const char *sign = " + ";

    if (operand->value < 0) {
        magnitude = 0u - magnitude;
        sign = " - ";
    }
    return ebpf_put(fmt, "r") && xxbyte_fmt_printf(fmt, "%u%s0x%llx", (unsigned)operand->kind, sign, (unsigned long long)magnitude);
}

/* "u32", "s16" by access width. */
static int ebpf_type(xxbyte_fmt *fmt, const xxbyte_operand *operand, int sign)
{
    return ebpf_put(fmt, sign ? "s" : "u") && xxbyte_fmt_printf(fmt, "%u", 8u * (unsigned)operand->size);
}

/* "*(u32 *)(r1 + 0x4)", or "(u32 *)(r1 + 0x4)" without the dereference. */
static int ebpf_memory(xxbyte_fmt *fmt, const xxbyte_operand *operand, int sign, int deref)
{
    return (!deref || xxbyte_fmt_char(fmt, '*')) && xxbyte_fmt_char(fmt, '(') && ebpf_type(fmt, operand, sign) && xxbyte_fmt_str(fmt, " *)(") &&
           ebpf_address(fmt, operand) && xxbyte_fmt_char(fmt, ')');
}

static int ebpf_index(xxbyte_fmt *fmt, const xxbyte_instruction *instruction, uint32_t index)
{
    int resolved = xxbyte_fmt_resolve(fmt, instruction, index);
    if (resolved != 0) {
        return resolved > 0;
    }
    return ebpf_hex(fmt, instruction->operands[index].value);
}

/* The encoded offset ("+0x3", or "0x3" without plus), then the resolved or
 * absolute target in angle brackets. */
static int ebpf_target(xxbyte_fmt *fmt, const xxbyte_instruction *instruction, uint32_t index, int plus)
{
    const xxbyte_operand *operand = &instruction->operands[index];
    int64_t rel = (int64_t)operand->extra;
    int resolved;

    if ((plus && rel >= 0 && !xxbyte_fmt_char(fmt, '+')) || !ebpf_hex(fmt, rel) || !xxbyte_fmt_str(fmt, " <")) {
        return 0;
    }
    resolved = xxbyte_fmt_resolve(fmt, instruction, index);
    if (resolved < 0 || (resolved == 0 && !xxbyte_fmt_printf(fmt, "0x%llx", (unsigned long long)operand->value))) {
        return 0;
    }
    return xxbyte_fmt_char(fmt, '>');
}

/* " + 0x8" or " - 0x8". */
static int ebpf_addend(xxbyte_fmt *fmt, int64_t value)
{
    uint64_t magnitude = (uint64_t)value;
    const char *sign = " + ";

    if (value < 0) {
        magnitude = 0u - magnitude;
        sign = " - ";
    }
    return xxbyte_fmt_printf(fmt, "%s0x%llx", sign, (unsigned long long)magnitude);
}

/* Operands each format needs, in enum ebpf_format order (the minimum for
 * the optional ones). */
static const uint8_t ebpf_format_operands_min[] = {
    2, 1, 3, 4, 2, 1, 3, 1, 1, 1, 1, 0, 2, 2, 3, 2, 2, 3, 2, 2, 2, 2, 2, 3, 2, 2,
};

typedef char ebpf_formats_complete[sizeof(ebpf_format_operands_min) == EBPF_FMT_STORE_REL + 1 ? 1 : -1];

static int ebpf_has(const xxbyte_instruction *instruction, uint32_t index, xxbyte_operand_type type)
{
    return index < instruction->operand_count && instruction->operands[index].type == (uint8_t)type;
}

static int ebpf_operand_text(const xxbyte_instruction *instruction, uint32_t index, xxbyte_fmt *fmt)
{
    const xxbyte_operand *operand = &instruction->operands[index];

    if (operand->type == XXBYTE_OPERAND_REGISTER) {
        return ebpf_reg(fmt, operand);
    }
    return ebpf_hex(fmt, operand->value);
}

static int ebpf_format_text(const xxbyte_instruction *instruction, const ebpf_op *op, xxbyte_fmt *fmt)
{
    const xxbyte_operand *o = instruction->operands;
    uint32_t n = instruction->operand_count;
    int sign = op->text[0] == 's';

    switch (op->format) {
        case EBPF_FMT_ALU:
            return ebpf_reg(fmt, &o[0]) && xxbyte_fmt_char(fmt, ' ') && ebpf_put(fmt, op->text) && xxbyte_fmt_char(fmt, ' ') && ebpf_operand_text(instruction, 1, fmt);
        case EBPF_FMT_NEG: return ebpf_reg(fmt, &o[0]) && xxbyte_fmt_str(fmt, " = -") && ebpf_reg(fmt, &o[0]);
        case EBPF_FMT_MOVSX:
            return ebpf_reg(fmt, &o[0]) && xxbyte_fmt_str(fmt, " = (") && ebpf_put(fmt, "s") && xxbyte_fmt_printf(fmt, "%u)", (unsigned)o[1].value) &&
                   ebpf_reg(fmt, &o[2]);
        case EBPF_FMT_ASCAST:
            return ebpf_reg(fmt, &o[0]) && xxbyte_fmt_str(fmt, " = ") && ebpf_put(fmt, op->text) && xxbyte_fmt_char(fmt, '(') && ebpf_reg(fmt, &o[1]) &&
                   xxbyte_fmt_str(fmt, ", ") && ebpf_hex(fmt, o[2].value) && xxbyte_fmt_str(fmt, ", ") && ebpf_hex(fmt, o[3].value) && xxbyte_fmt_char(fmt, ')');
        case EBPF_FMT_END:
            return ebpf_reg(fmt, &o[0]) && xxbyte_fmt_str(fmt, " = ") && ebpf_put(fmt, op->text) && xxbyte_fmt_printf(fmt, "%u ", (unsigned)o[1].value) &&
                   ebpf_reg(fmt, &o[0]);
        case EBPF_FMT_JA: return ebpf_put(fmt, op->text) && xxbyte_fmt_char(fmt, ' ') && ebpf_target(fmt, instruction, 0, 1);
        case EBPF_FMT_JCC:
            return ebpf_put(fmt, "if ") && ebpf_reg(fmt, &o[0]) && xxbyte_fmt_char(fmt, ' ') && ebpf_put(fmt, op->text) && xxbyte_fmt_char(fmt, ' ') &&
                   ebpf_operand_text(instruction, 1, fmt) && ebpf_put(fmt, " goto ") && ebpf_target(fmt, instruction, 2, 1);
        case EBPF_FMT_CALL: return ebpf_put(fmt, "call ") && ebpf_index(fmt, instruction, 0);
        case EBPF_FMT_CALL_LOCAL: return ebpf_put(fmt, "call ") && ebpf_target(fmt, instruction, 0, 0);
        case EBPF_FMT_CALL_KFUNC:
            return ebpf_put(fmt, "call kfunc ") && ebpf_index(fmt, instruction, 0) && (n < 2 || (xxbyte_fmt_str(fmt, ", ") && ebpf_index(fmt, instruction, 1)));
        case EBPF_FMT_REG_JUMP: return ebpf_put(fmt, op->text) && xxbyte_fmt_char(fmt, ' ') && ebpf_reg(fmt, &o[0]);
        case EBPF_FMT_EXIT: return ebpf_put(fmt, "exit");
        case EBPF_FMT_LDDW:
            return ebpf_reg(fmt, &o[0]) && xxbyte_fmt_str(fmt, " = ") &&
                   (o[1].type == XXBYTE_OPERAND_INDEX ? ebpf_index(fmt, instruction, 1) : ebpf_hex(fmt, o[1].value)) && ebpf_put(fmt, " ll");
        case EBPF_FMT_LD_MAP:
            return ebpf_reg(fmt, &o[0]) && xxbyte_fmt_str(fmt, " = ") && ebpf_put(fmt, op->text) && xxbyte_fmt_char(fmt, '(') && ebpf_index(fmt, instruction, 1) &&
                   xxbyte_fmt_char(fmt, ')') && ebpf_put(fmt, " ll");
        case EBPF_FMT_LD_MAP_VAL:
            return ebpf_reg(fmt, &o[0]) && xxbyte_fmt_str(fmt, " = ") && ebpf_put(fmt, "map_val(") && ebpf_put(fmt, op->text) && xxbyte_fmt_char(fmt, '(') &&
                   ebpf_index(fmt, instruction, 1) && xxbyte_fmt_str(fmt, "))") && ebpf_addend(fmt, o[2].value) && ebpf_put(fmt, " ll");
        case EBPF_FMT_LD_VAR:
            return ebpf_reg(fmt, &o[0]) && xxbyte_fmt_str(fmt, " = ") && ebpf_put(fmt, op->text) && xxbyte_fmt_char(fmt, '(') && ebpf_index(fmt, instruction, 1) &&
                   (n < 3 || (xxbyte_fmt_str(fmt, ", ") && ebpf_index(fmt, instruction, 2))) && xxbyte_fmt_char(fmt, ')') && ebpf_put(fmt, " ll");
        case EBPF_FMT_LD_CODE:
            return ebpf_reg(fmt, &o[0]) && xxbyte_fmt_str(fmt, " = ") && ebpf_put(fmt, op->text) && xxbyte_fmt_char(fmt, '(') && ebpf_target(fmt, instruction, 1, 1) &&
                   xxbyte_fmt_char(fmt, ')') && ebpf_put(fmt, " ll");
        case EBPF_FMT_LD_PACKET: {
            /* r0 and r6 are implicit; the access width comes from the id. */
            static const char *const types[3] = {"u32", "u16", "u8"};
            uint32_t which = (instruction->id - XXBYTE_EBPF_ID_LDABSW) % 3u;
            if (!ebpf_reg(fmt, &o[0]) || !xxbyte_fmt_str(fmt, " = *(") || !ebpf_put(fmt, types[which]) || !xxbyte_fmt_str(fmt, " *)") || !ebpf_put(fmt, "skb") ||
                !xxbyte_fmt_char(fmt, '[')) {
                return 0;
            }
            if (n == 3) {
                return ebpf_hex(fmt, o[2].value) && xxbyte_fmt_char(fmt, ']');
            }
            return ebpf_reg(fmt, &o[2]) && (o[3].value == 0 || ebpf_addend(fmt, o[3].value)) && xxbyte_fmt_char(fmt, ']');
        }
        case EBPF_FMT_LDX: return ebpf_reg(fmt, &o[0]) && xxbyte_fmt_str(fmt, " = ") && ebpf_memory(fmt, &o[1], sign, 1);
        case EBPF_FMT_ST: return ebpf_memory(fmt, &o[0], 0, 1) && xxbyte_fmt_str(fmt, " = ") && ebpf_operand_text(instruction, 1, fmt);
        case EBPF_FMT_LOCK:
            return ebpf_put(fmt, "lock ") && ebpf_memory(fmt, &o[0], 0, 1) && xxbyte_fmt_char(fmt, ' ') && ebpf_put(fmt, op->text) && xxbyte_fmt_char(fmt, ' ') &&
                   ebpf_reg(fmt, &o[1]);
        case EBPF_FMT_FETCH:
            return ebpf_reg(fmt, &o[0]) && xxbyte_fmt_str(fmt, " = ") && ebpf_put(fmt, op->text) && xxbyte_fmt_char(fmt, '(') && ebpf_memory(fmt, &o[1], 0, 0) &&
                   xxbyte_fmt_str(fmt, ", ") && ebpf_reg(fmt, &o[0]) && xxbyte_fmt_char(fmt, ')');
        case EBPF_FMT_XCHG:
            return ebpf_reg(fmt, &o[0]) && xxbyte_fmt_str(fmt, " = ") && ebpf_put(fmt, op->text) && xxbyte_fmt_char(fmt, '(') && ebpf_address(fmt, &o[1]) &&
                   xxbyte_fmt_str(fmt, ", ") && ebpf_reg(fmt, &o[0]) && xxbyte_fmt_char(fmt, ')');
        case EBPF_FMT_CMPXCHG:
            return ebpf_reg(fmt, &o[0]) && xxbyte_fmt_str(fmt, " = ") && ebpf_put(fmt, op->text) && xxbyte_fmt_char(fmt, '(') && ebpf_address(fmt, &o[1]) &&
                   xxbyte_fmt_str(fmt, ", ") && ebpf_reg(fmt, &o[0]) && xxbyte_fmt_str(fmt, ", ") && ebpf_reg(fmt, &o[2]) && xxbyte_fmt_char(fmt, ')');
        case EBPF_FMT_LOAD_ACQ:
            return ebpf_reg(fmt, &o[0]) && xxbyte_fmt_str(fmt, " = ") && ebpf_put(fmt, op->text) && xxbyte_fmt_char(fmt, '(') && ebpf_memory(fmt, &o[1], 0, 0) &&
                   xxbyte_fmt_char(fmt, ')');
        default: /* EBPF_FMT_STORE_REL */
            return ebpf_put(fmt, op->text) && xxbyte_fmt_char(fmt, '(') && ebpf_memory(fmt, &o[0], 0, 0) && xxbyte_fmt_str(fmt, ", ") && ebpf_reg(fmt, &o[1]) &&
                   xxbyte_fmt_char(fmt, ')');
    }
}

/* The operand types each format reads, so a hand-made instruction cannot
 * make the formatter read the wrong kind of operand. */
static int ebpf_operands_fit(const xxbyte_instruction *instruction, const ebpf_op *op)
{
    uint32_t i;

    if (instruction->operand_count < ebpf_format_operands_min[op->format] || instruction->operand_count > XXBYTE_MAX_OPERANDS) {
        return 0;
    }
    switch (op->format) {
        case EBPF_FMT_JA:
        case EBPF_FMT_CALL_LOCAL: return ebpf_has(instruction, 0, XXBYTE_OPERAND_BRANCH);
        case EBPF_FMT_JCC: return ebpf_has(instruction, 2, XXBYTE_OPERAND_BRANCH);
        case EBPF_FMT_LD_CODE: return ebpf_has(instruction, 1, XXBYTE_OPERAND_BRANCH);
        case EBPF_FMT_LD_PACKET: return instruction->operand_count == 3 || (instruction->operand_count == 4 && ebpf_has(instruction, 2, XXBYTE_OPERAND_REGISTER));
        case EBPF_FMT_LDX:
        case EBPF_FMT_LOAD_ACQ:
        case EBPF_FMT_FETCH:
        case EBPF_FMT_XCHG:
        case EBPF_FMT_CMPXCHG: return ebpf_has(instruction, 1, XXBYTE_OPERAND_MEMORY);
        case EBPF_FMT_ST:
        case EBPF_FMT_LOCK:
        case EBPF_FMT_STORE_REL: return ebpf_has(instruction, 0, XXBYTE_OPERAND_MEMORY);
        default:
            for (i = 0; i < instruction->operand_count; ++i) {
                if (instruction->operands[i].type == XXBYTE_OPERAND_MEMORY || instruction->operands[i].type == XXBYTE_OPERAND_BRANCH) {
                    return 0;
                }
            }
            return 1;
    }
}
