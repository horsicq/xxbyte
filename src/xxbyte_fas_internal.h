/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_FAS_INTERNAL_H
#define XXBYTE_FAS_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_FAS

#include "xxbyte/xxbyte_fas.h"

/* Appends a quoted, escaped string (xxbyte_fas.h). Returns 0 on failure. */
int xxbyte_fas_put_string(xx_buf_t *out, const uint8_t *s, size_t n);

/* Container listing (xxbyte_fas_file.c). */
xxbyte_status xxbyte_fas_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

#endif

#endif
