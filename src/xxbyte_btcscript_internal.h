/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_BTCSCRIPT_INTERNAL_H
#define XXBYTE_BTCSCRIPT_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_BTCSCRIPT

#include "xxbyte/xxbyte_btcscript.h"

typedef struct xxbyte_btcscript_opinfo {
    const char *name;
    uint16_t flags; /* XXBYTE_BTCSCRIPT_OPF_* */
    uint16_t group; /* XXBYTE_GROUP_* */
} xxbyte_btcscript_opinfo;

extern const xxbyte_btcscript_opinfo xxbyte_btcscript_base[256];
extern const xxbyte_btcscript_opinfo xxbyte_btcscript_tapscript[256];

#define XXBYTE_BTCSCRIPT_MAX_SIZE 10000u

xxbyte_status xxbyte_btcscript_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

#endif

#endif
