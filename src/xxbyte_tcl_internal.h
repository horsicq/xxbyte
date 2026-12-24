/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_TCL_INTERNAL_H
#define XXBYTE_TCL_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_TCL

typedef struct tcl_op {
    uint16_t id;      /* 1-based index of the name; 0: undefined */
    uint8_t size;     /* bytes, opcode included */
    int8_t stack;     /* stack effect, XXBYTE_TCL_STACK_VARIABLE when variable */
    uint8_t type[2];  /* XXBYTE_TCL_OPERAND_* */
} tcl_op;

/* Instruction table of a checked mode; *count receives its length. */
const tcl_op *xxbyte_tcl_table(uint32_t mode, uint32_t *count);
const char *xxbyte_tcl_name(uint32_t id);
uint32_t xxbyte_tcl_group(uint32_t id);
uint32_t xxbyte_tcl_name_count(void);

int xxbyte_tcl_mode_ok(uint32_t mode);
/* Decodes one instruction (mode checked). */
xxbyte_status xxbyte_tcl_decode_insn(uint32_t mode, const xxbyte_tcl_context *context, const uint8_t *code, size_t size, uint64_t address,
                                     xxbyte_instruction *insn);
/*
 * Appends the operand text and comment of insn. tcl_style: the
 * disassembler's line (" " after the mnemonic and after every operand,
 * then "\t# ..."); otherwise xxbyte's (" " between, "\t# ..." after).
 */
int xxbyte_tcl_format_body(const xxbyte_instruction *insn, xxbyte_fmt *fmt, int tcl_style);
/* A string as the disassembler prints it (PrintSourceToObj): quoted, at most
 * min(internal length, limit) output characters, then "..." when cut. */
int xxbyte_tcl_print_source(xx_buf_t *out, uint32_t mode, const char *text, size_t size, size_t limit, int to_end_of_text);
/* Length of text in the interpreter's string representation, and the byte
 * position in text of an offset in it. */
size_t xxbyte_tcl_internal_length(uint32_t mode, const char *text, size_t size);
size_t xxbyte_tcl_internal_offset(uint32_t mode, const char *text, size_t size, size_t offset);
xxbyte_status xxbyte_tcl_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

#endif

#endif
