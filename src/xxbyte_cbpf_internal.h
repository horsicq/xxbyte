/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_CBPF_INTERNAL_H
#define XXBYTE_CBPF_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_CBPF

#include "xxbyte/xxbyte_cbpf.h"

#define XXBYTE_CBPF_OPCODE_COUNT 49u

xxbyte_status xxbyte_cbpf_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

#endif

#endif
