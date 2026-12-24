/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_LINGO_INTERNAL_H
#define XXBYTE_LINGO_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_LINGO

/* Decodes one bytecode (mode not checked). */
xxbyte_status xxbyte_lingo_decode_one(const uint8_t *code, size_t size, uint64_t address, xxbyte_instruction *insn);
/* Appends the instruction text (mnemonic and operands) for the listing:
 * ProjectorRays' text, or with exact the lossless one. */
int xxbyte_lingo_text(const xxbyte_instruction *insn, int exact, xx_buf_t *out);
/* Nonzero for a valid mode (a Director version, see the header). */
int xxbyte_lingo_mode_valid(uint32_t mode);
xxbyte_status xxbyte_lingo_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

#endif

#endif
