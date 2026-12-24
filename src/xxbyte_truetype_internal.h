/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_TRUETYPE_INTERNAL_H
#define XXBYTE_TRUETYPE_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_TRUETYPE

typedef struct tt_op {
    uint8_t base;   /* first opcode of the name */
    uint8_t bits;   /* argument bits */
    uint8_t kind;   /* XXBYTE_TRUETYPE_KIND_* */
    uint8_t id;     /* 1-based name id */
    int8_t pops;    /* -1 variable */
    int8_t pushes;  /* -1 variable */
    uint16_t group; /* XXBYTE_GROUP_* */
    const char *mnemonic;
} tt_op;

extern const tt_op xxbyte_truetype_table[256];
extern const char *const xxbyte_truetype_mac_names[258];
const char *xxbyte_truetype_name(uint32_t id);
const char *xxbyte_truetype_description(uint32_t id);
uint32_t xxbyte_truetype_name_count(void);

xxbyte_status xxbyte_truetype_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

#endif

#endif
