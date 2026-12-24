/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_JAVACARD_INTERNAL_H
#define XXBYTE_JAVACARD_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_JAVACARD

#include "xxbyte/xxbyte_javacard.h"
#include "xxbyte/xxbyte_xxfc.h"

#define XXBYTE_JAVACARD_OP_STABLESWITCH 0x73u
#define XXBYTE_JAVACARD_OP_ITABLESWITCH 0x74u
#define XXBYTE_JAVACARD_OP_SLOOKUPSWITCH 0x75u
#define XXBYTE_JAVACARD_OP_ILOOKUPSWITCH 0x76u

/* xxbyte_disasm_file for CAP files (src/xxbyte_javacard_file.c). */
xxbyte_status xxbyte_javacard_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

#endif

#endif
