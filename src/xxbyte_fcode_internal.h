/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_FCODE_INTERNAL_H
#define XXBYTE_FCODE_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_FCODE

#include "xxbyte/xxbyte_fcode.h"

typedef struct xxbyte_fcode_tokinfo {
    uint16_t fcode;
    const char *name;
    uint8_t operands; /* xxbyte_fcode_operands */
    uint8_t flags;    /* XXBYTE_FCODE_TOKF_* */
    uint16_t group;   /* XXBYTE_GROUP_* */
} xxbyte_fcode_tokinfo;

/* Ascending by fcode (src/xxbyte_fcode_tables.c, generated). */
extern const xxbyte_fcode_tokinfo xxbyte_fcode_tokens[];
extern const uint32_t xxbyte_fcode_token_total;

#define XXBYTE_FCODE_HEADER_SIZE 8u
#define XXBYTE_FCODE_PCIR_SIZE 0x18u

xxbyte_status xxbyte_fcode_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

#endif

#endif
