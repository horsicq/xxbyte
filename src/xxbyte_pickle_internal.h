/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_PICKLE_INTERNAL_H
#define XXBYTE_PICKLE_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_PICKLE

/* int() and repr() refuse more digits than this (sys.int_info.default_max_str_digits). */
#define XXBYTE_PICKLE_MAX_STR_DIGITS 4300u

typedef struct xxbyte_pickle_opinfo {
    const char *name; /* NULL: not an opcode */
    uint8_t arg;      /* xxbyte_pickle_arg */
    uint8_t proto;
    uint16_t group;
} xxbyte_pickle_opinfo;

extern const xxbyte_pickle_opinfo xxbyte_pickle_ops_table[256];

/*
 * Decodes one opcode. Like the family decode, except that an instruction
 * longer than UINT32_MAX bytes returns XXBYTE_STATUS_LIMIT_REACHED with
 * *full_size set (opcode, id, mnemonic and group filled, no operands);
 * full_size may be NULL. *full_size is also set on success.
 */
xxbyte_status xxbyte_pickle_decode_one(uint32_t mode, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn, uint64_t *full_size);

/*
 * Appends the operand text (with the leading space) of insn to out. With
 * limit nonzero, strings and bytes longer than limit bytes are cut to their
 * first 64 bytes and marked "...(N bytes)". Returns 0 on failure.
 */
int xxbyte_pickle_put_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt, size_t limit);

/* Appends Python's ascii()/repr() of one string or bytes operand. */
int xxbyte_pickle_put_literal(xx_buf_t *out, unsigned kind, const uint8_t *p, size_t n, size_t limit);

/*
 * The UTF-8 of a string operand of kind (see XXBYTE_PICKLE_TEXT_*) into out
 * (lone surrogates as 3-byte sequences; bytes kinds copied). Returns 0 on
 * failure.
 */
int xxbyte_pickle_text_utf8(xx_buf_t *out, unsigned kind, const uint8_t *p, size_t n);

/* The normalized decimal of an int() line (sign, digits). Returns 0 when invalid. */
int xxbyte_pickle_decimal_text(xx_buf_t *out, const uint8_t *p, size_t n);

xxbyte_status xxbyte_pickle_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

#endif

#endif
