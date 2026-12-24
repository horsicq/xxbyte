/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_GLULX_INTERNAL_H
#define XXBYTE_GLULX_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_GLULX

#include "xxbyte/xxbyte_glulx.h"
#include "xxbyte/xxbyte_xxfc.h"

/* One Glulx opcode (xxbyte_glulx_tables.c). */
typedef struct xxbyte_gl_op {
    const char *name;
    uint32_t number;
    const char *signature; /* L load, S store, B branch offset (a load) */
    uint32_t group;
} xxbyte_gl_op;

extern const xxbyte_gl_op xxbyte_gl_ops[];
extern const uint32_t xxbyte_gl_op_count; /* entries after the empty entry 0 */

/* The table index (the instruction id) of an opcode number, 0 when none. */
uint32_t xxbyte_gl_lookup(uint32_t number);

xxbyte_status xxbyte_glulx_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

#endif

#endif
