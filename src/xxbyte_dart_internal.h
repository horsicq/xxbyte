/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_DART_INTERNAL_H
#define XXBYTE_DART_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_DART

#include "xxbyte/xxbyte_dart.h"

/* Indexed by opcode; name == NULL for an unused opcode. */
extern const xxbyte_dart_opcode_info xxbyte_dart_opcodes[256];

/* Decodes one instruction (code_size > 0). */
xxbyte_status xxbyte_dart_decode_insn(const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn);

/* Appends the operand text (with the leading space). Returns 0 on failure. */
int xxbyte_dart_format_text(const xxbyte_instruction *insn, xxbyte_fmt *fmt);

xxbyte_status xxbyte_dart_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

#endif

#endif
