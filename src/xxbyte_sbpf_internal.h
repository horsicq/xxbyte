/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_SBPF_INTERNAL_H
#define XXBYTE_SBPF_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_SBPF

#include "xxbyte/xxbyte_sbpf.h"
#include "xxbyte_decode_fields.h"

/* Verifier checks of one opcode. */
enum sbpf_check {
    SBPF_CHECK_NONE = 0,
    SBPF_CHECK_NONZERO, /* division by an immediate 0 */
    SBPF_CHECK_SHIFT32, /* 0 <= imm < 32 */
    SBPF_CHECK_SHIFT64, /* 0 <= imm < 64 */
    SBPF_CHECK_ENDIAN,  /* imm is 16, 32 or 64 */
    SBPF_CHECK_LDDW,    /* the second slot */
    SBPF_CHECK_JUMP,    /* the target (program-level) */
    SBPF_CHECK_CALLX,   /* the register in r0..r9 */
    SBPF_CHECK_ADD64    /* add64 imm: r10 bump alignment in v1/v2 */
};

#define SBPF_F_STORE 0x01u /* dst_reg is a base register: r10 is valid */
#define SBPF_F_JMP32 0x02u /* the JMP32 class: v3 and later */

typedef struct sbpf_op {
    const char *mnemonic;
    uint8_t id;
    uint8_t format; /* XXBYTE_SBPF_FMT_*; 0 = not an instruction */
    uint8_t check;  /* enum sbpf_check */
    uint8_t flags;  /* SBPF_F_* */
    uint8_t width;  /* memory access width in bytes */
} sbpf_op;

/* One instruction as the crate's ebpf::Insn holds it (lddw augmented). */
typedef struct sbpf_insn {
    uint64_t ptr; /* slot index */
    uint8_t opc;
    uint8_t dst;
    uint8_t src;
    int16_t off;
    int64_t imm;
} sbpf_insn;

/* The op of an opcode byte in a version, or NULL ("unknown"). */
const sbpf_op *xxbyte_sbpf_lookup(uint32_t version, uint32_t opcode);

/* Reads slot pc of prog (8 * slots bytes), without lddw augmentation. */
void xxbyte_sbpf_read(const uint8_t *prog, uint64_t pc, sbpf_insn *insn);

/*
 * Label sources for xxbyte_sbpf_print (the crate's cfg_nodes and function
 * registry). block_label returns the label of the block at slot pc, or
 * NULL for "[invalid]" (no block there). function_name returns the
 * registry's name for key, or NULL when the key is not registered.
 */
typedef struct sbpf_names {
    void *user;
    const char *(*block_label)(void *user, uint64_t pc, char *buffer, size_t size);
    const char *(*function_name)(void *user, uint32_t key, char *buffer, size_t size);
} sbpf_names;

/* Appends disassembler::disassemble_instruction's text for insn. */
int xxbyte_sbpf_print(xx_buf_t *out, uint32_t version, const sbpf_insn *insn, const sbpf_names *names);

/* calculate_call_imm_target_pc. */
uint32_t xxbyte_sbpf_call_key(uint32_t version, uint64_t pc, int64_t imm);

xxbyte_status xxbyte_sbpf_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

#endif

#endif
