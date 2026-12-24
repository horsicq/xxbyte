/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_LLVMBC_INTERNAL_H
#define XXBYTE_LLVMBC_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_LLVMBC

#include "xxbyte/xxbyte_llvmbc.h"

typedef struct xxbyte_llvmbc_name {
    uint16_t block;
    uint16_t code;
    const char *name;
} xxbyte_llvmbc_name;

extern const uint32_t xxbyte_llvmbc_block_name_count;
extern const char *const xxbyte_llvmbc_block_names[];
extern const uint32_t xxbyte_llvmbc_record_name_count;
extern const xxbyte_llvmbc_name xxbyte_llvmbc_record_names[];

/* Bit reader over code[0..size) whose bit 0 is stream bit `base`
 * (base & 7 is the first bit's position in code[0]). */
typedef struct llvmbc_reader {
    const uint8_t *code;
    uint64_t limit; /* readable bits from code bit 0 */
    uint64_t pos;   /* next bit, counted from code bit 0 */
    uint64_t base;  /* stream bit of code bit 0 (a multiple of 8) */
} llvmbc_reader;

/* One VBR as read: value as LLVM gives it, chunk count, and whether LLVM
 * dropped nonzero bits (lossy) or the form is longer than needed. */
typedef struct llvmbc_vbr {
    uint64_t value;
    uint32_t chunks;
    int lossy;
    int noncanonical;
} llvmbc_vbr;

/* Returns 0 at the end of the input. */
int xxbyte_llvmbc_read(llvmbc_reader *r, unsigned bits, uint64_t *value);
/* limit64: 1 for ReadVBR64 (values to 64 bits), 0 for ReadVBR (32 bits).
 * Returns 0 at the end of the input, -1 for an unterminated VBR. */
int xxbyte_llvmbc_read_vbr(llvmbc_reader *r, unsigned width, int limit64, llvmbc_vbr *out);
/* Canonical chunk count of value in width-bit VBR chunks. */
uint32_t xxbyte_llvmbc_vbr_chunks(uint64_t value, unsigned width);

/* Walks the fields of a decoded DEFINE_ABBREV or record entry. The callback
 * returns 0 to stop. */
typedef int (*llvmbc_field_fn)(void *user, const xxbyte_llvmbc_field *field);
xxbyte_status xxbyte_llvmbc_walk_fields(const xxbyte_instruction *instruction, llvmbc_field_fn fn, void *user);

/* The abbreviation an abbreviated-record instruction was decoded with. */
const xxbyte_llvmbc_abbrev *xxbyte_llvmbc_instruction_abbrev(const xxbyte_instruction *instruction);

/* Appends a C-style escaped string literal ("...", \xNN for bytes outside
 * 0x20..0x7E, \\ and \") of data[0..size). */
int xxbyte_llvmbc_fmt_string(xxbyte_fmt *fmt, const uint8_t *data, size_t size);

xxbyte_status xxbyte_llvmbc_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

#endif

#endif
