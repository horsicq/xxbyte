/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_HASHLINK_INTERNAL_H
#define XXBYTE_HASHLINK_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_HASHLINK

/* Opcodes the decoder and the listing treat specially. */
enum {
    HL_OP_INT = 1,
    HL_OP_FLOAT = 2,
    HL_OP_BYTES = 4,
    HL_OP_STRING = 5,
    HL_OP_CALL0 = 24,
    HL_OP_CALL4 = 28,
    HL_OP_CALLN = 29,
    HL_OP_CALLCLOSURE = 32,
    HL_OP_SWITCH = 70,
    HL_OP_MAKEENUM = 90
};

/* Container listing (xxbyte_hashlink_file.c). */
xxbyte_status xxbyte_hashlink_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

/* Canonical width of a value as HashLink's writer encodes it. */
uint32_t xxbyte_hashlink_canonical_width(int32_t value, int negative_zero);

#endif

#endif
