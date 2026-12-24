/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_AMX_INTERNAL_H
#define XXBYTE_AMX_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_AMX

#include "xxbyte/xxbyte_amx.h"
#include "xxbyte/xxbyte_xxfc.h"

/* BEGIN GENERATED COUNTS */
#define XXBYTE_AMX_MNEM_COUNT 252u
#define XXBYTE_AMX_MAP_V7_COUNT 137u
#define XXBYTE_AMX_MAP_V8_COUNT 138u
#define XXBYTE_AMX_MAP_V9_COUNT 158u
#define XXBYTE_AMX_MAP_V10_COUNT 213u
#define XXBYTE_AMX_MAP_V11_COUNT 175u
/* END GENERATED COUNTS */

/* One mnemonic of any version (xxbyte_amx_tables.c). */
typedef struct xxbyte_amx_mnem {
    const char *name;
    uint8_t form;
    uint8_t packed;
    uint8_t count;
    uint8_t indirect;
    uint8_t address;
    uint8_t kinds[5];
    uint32_t group;
} xxbyte_amx_mnem;

extern const xxbyte_amx_mnem xxbyte_amx_mnems[XXBYTE_AMX_MNEM_COUNT];
extern const uint16_t xxbyte_amx_map_v7[XXBYTE_AMX_MAP_V7_COUNT];
extern const uint16_t xxbyte_amx_map_v8[XXBYTE_AMX_MAP_V8_COUNT];
extern const uint16_t xxbyte_amx_map_v9[XXBYTE_AMX_MAP_V9_COUNT];
extern const uint16_t xxbyte_amx_map_v10[XXBYTE_AMX_MAP_V10_COUNT];
extern const uint16_t xxbyte_amx_map_v11[XXBYTE_AMX_MAP_V11_COUNT];

xxbyte_status xxbyte_amx_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);
/* The opcode map of a checked mode. */
const uint16_t *xxbyte_amx_map(uint32_t mode, uint32_t *count);
/* Reads a little-endian cell, sign-extended. */
int64_t xxbyte_amx_cell(const uint8_t *p, uint32_t cell_size);

#endif

#endif
