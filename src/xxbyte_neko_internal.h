/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_NEKO_INTERNAL_H
#define XXBYTE_NEKO_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_NEKO

#include "xxbyte/xxbyte_neko.h"

/* One opcode byte form (xxbyte_neko.h): opcode, whether a parameter is
 * stored, its value and width (0, 1 or 4). OK or TRUNCATED. */
xxbyte_status xxbyte_neko_read_op(const uint8_t *code, size_t size, uint32_t *opcode, int *has_param, int32_t *param, uint32_t *width);
/* The width nekoc writes for a parameter. */
uint32_t xxbyte_neko_canonical_width(uint32_t opcode, int32_t param);

/* Container listing (xxbyte_neko_file.c). */
xxbyte_status xxbyte_neko_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

#endif

#endif
