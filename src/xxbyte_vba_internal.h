/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_VBA_INTERNAL_H
#define XXBYTE_VBA_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_VBA

typedef struct xxbyte_vba_opinfo {
    const char *mnemonic;
    uint8_t kind_count;
    uint8_t kinds[XXBYTE_VBA_MAX_KINDS];
} xxbyte_vba_opinfo;

/* Opcode sets: the opcode numbering of VBA3, VBA5, VBA6 and 32-bit VBA7,
 * and 64-bit VBA7. */
enum { XXBYTE_VBA_SET_VBA3 = 0, XXBYTE_VBA_SET_VBA5, XXBYTE_VBA_SET_VBA6, XXBYTE_VBA_SET_VBA7_64, XXBYTE_VBA_SET_COUNT };

extern const xxbyte_vba_opinfo xxbyte_vba_opinfos[XXBYTE_VBA_ID_COUNT - 1];
extern const uint16_t xxbyte_vba_opcode_ids[XXBYTE_VBA_SET_COUNT][1024];
extern const char *const xxbyte_vba_builtin_names[256];

/* Nonzero for a valid decode mode. */
int xxbyte_vba_mode_valid(uint32_t mode);
xxbyte_status xxbyte_vba_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

#endif

#endif
