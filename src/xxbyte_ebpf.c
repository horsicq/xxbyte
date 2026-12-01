/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#include "xxbyte_ebpf_internal.h"

#if XXBYTE_USE_EBPF

/* Linux instruction decoding and formatting are shared with cdisasm. */
#include "xxbyte_ebpf_decode.inc"
#include "xxbyte_ebpf_format.inc"

static xxbyte_status ebpf_check_mode(uint32_t mode)
{
    if (XXBYTE_EBPF_MODE_IS_SBPF(mode)) {
        return (mode & ~(uint32_t)XXBYTE_EBPF_MODE_SBPF_MASK) != 0 || XXBYTE_EBPF_MODE_SBPF_VERSION(mode) > XXBYTE_EBPF_SBPF_NEWEST ? XXBYTE_STATUS_UNSUPPORTED_MODE
                                                                                                                                    : XXBYTE_STATUS_OK;
    }
    return ebpf_linux_check_mode(mode);
}

static xxbyte_status ebpf_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *instruction)
{
    if (XXBYTE_EBPF_MODE_IS_SBPF(mode)) {
        return xxbyte_ebpf_sbpf_decode(mode, context, code, code_size, address, instruction);
    }
    return ebpf_linux_decode(mode, context, code, code_size, address, instruction);
}

/*
 * The text is a pseudo-C statement without a leading mnemonic, so the
 * mnemonic the core has just appended is dropped first (the core prints it
 * immediately before calling format_operands).
 */
static int ebpf_format_operands(const xxbyte_instruction *instruction, xxbyte_fmt *fmt)
{
    const ebpf_op *op;
    size_t mark = xxbyte_fmt_mark(fmt);
    size_t length;

    if (XXBYTE_EBPF_MODE_IS_SBPF(instruction->mode)) {
        return xxbyte_ebpf_sbpf_format(instruction, fmt);
    }
    if (instruction->id == 0 || instruction->id >= XXBYTE_EBPF_ID_COUNT || ebpf_ops[instruction->id - 1].cpu == 0) {
        return 0;
    }
    op = &ebpf_ops[instruction->id - 1];
    length = strlen(instruction->mnemonic);
    if (instruction->mnemonic != op->mnemonic || length > mark || !ebpf_operands_fit(instruction, op)) {
        return 0;
    }
    xxbyte_fmt_rewind(fmt, mark - length);
    return ebpf_format_text(instruction, op, fmt);
}

const char *xxbyte_ebpf_mnemonic(uint32_t id)
{
    if (id == 0 || id >= XXBYTE_EBPF_ID_COUNT) {
        return NULL;
    }
    return ebpf_ops[id - 1].mnemonic;
}

uint32_t xxbyte_ebpf_cpu_version(uint32_t id)
{
    if (id == 0 || id >= XXBYTE_EBPF_ID_COUNT) {
        return 0;
    }
    return ebpf_ops[id - 1].cpu;
}

xxbyte_status xxbyte_ebpf_read_slot(uint32_t mode, const uint8_t *code, size_t code_size, xxbyte_ebpf_slot *slot)
{
    ebpf_fields f;

    if (slot == NULL) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    memset(slot, 0, sizeof(*slot));
    if (code == NULL) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    if (ebpf_check_mode(mode) != XXBYTE_STATUS_OK) {
        return XXBYTE_STATUS_UNSUPPORTED_MODE;
    }
    if (code_size < XXBYTE_EBPF_SLOT_SIZE) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    ebpf_read(mode, code, &f);
    slot->opcode = (uint8_t)f.opcode;
    slot->dst_reg = (uint8_t)f.dst;
    slot->src_reg = (uint8_t)f.src;
    slot->offset = (int16_t)f.off;
    slot->imm = f.imm;
    return XXBYTE_STATUS_OK;
}

static size_t ebpf_unit_size(uint32_t mode)
{
    (void)mode;
    return 8;
}

const xxbyte_family_ops xxbyte_ebpf_ops = {
    XXBYTE_FAMILY_EBPF, XXBYTE_EBPF_MODE_DEFAULT, ebpf_check_mode, ebpf_decode, NULL, ebpf_format_operands, ebpf_unit_size, xxbyte_ebpf_list_file,
};

#else
typedef int xxbyte_ebpf_disabled;
#endif
