/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_ZMACHINE_INTERNAL_H
#define XXBYTE_ZMACHINE_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_ZMACHINE

#include "xxbyte/xxbyte_zmachine.h"
#include "xxbyte/xxbyte_xxfc.h"

/* One instruction of the Z-machine (xxbyte_zmachine_tables.c). */
typedef struct xxbyte_zm_op {
    const char *name;
    uint8_t op_class;
    uint8_t number;
    uint8_t min_version, max_version;
    uint8_t store, branch, text, varref, role;
    uint32_t group;
} xxbyte_zm_op;

extern const xxbyte_zm_op xxbyte_zm_ops[];
extern const uint32_t xxbyte_zm_op_count;

/* The table index (the instruction id) of op_class/number in version, 0
 * when there is none. */
uint32_t xxbyte_zm_lookup(uint32_t version, uint32_t op_class, uint32_t number);

/* Default alphabets: A0, A1, A2 of version 1 and of versions 2+. */
extern const char xxbyte_zm_alphabet_v1[3][27];
extern const char xxbyte_zm_alphabet[3][27];

/*
 * Decodes the Z-characters of words (count words, the text of one
 * instruction) without a story: ZSCII codes into out (*out_count). Returns
 * 1 when the text uses only what the default encoding produces (no
 * abbreviations, no shift locks, no incomplete sequence), 0 otherwise.
 */
int xxbyte_zm_text_plain(uint32_t version, const uint8_t *text, uint32_t count, uint16_t *out, size_t capacity, size_t *out_count);

xxbyte_status xxbyte_zmachine_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

#endif

#endif
