/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_ELC_INTERNAL_H
#define XXBYTE_ELC_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_ELC

xxbyte_status xxbyte_elc_decode_one(uint32_t mode, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn);
xxbyte_status xxbyte_elc_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

#endif

#endif
