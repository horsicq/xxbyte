/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_AML_INTERNAL_H
#define XXBYTE_AML_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_AML

#include "xxbyte/xxbyte_aml.h"

/* A parsed NameString. */
typedef struct xxbyte_aml_name {
    uint32_t size;     /* encoded bytes */
    uint32_t prefixes; /* '^' count */
    uint32_t segments;
    uint32_t seg_offset; /* of the first segment */
    uint8_t root;        /* starts with '\' */
    uint8_t form;        /* 0x00 null, 'A' one segment, 0x2E, 0x2F */
} xxbyte_aml_name;

/* 'A'..'Z' and '_'. */
#define XXBYTE_AML_LEAD_CHAR(c) (((c) >= 'A' && (c) <= 'Z') || (c) == '_')
#define XXBYTE_AML_NAME_CHAR(c) (XXBYTE_AML_LEAD_CHAR(c) || ((c) >= '0' && (c) <= '9'))
/* The first byte of a NameString other than the null name. */
#define XXBYTE_AML_NAME_START(c) (XXBYTE_AML_LEAD_CHAR(c) || (c) == '\\' || (c) == '^' || (c) == 0x2E || (c) == 0x2F)

/* OK, TRUNCATED or INVALID_INSTRUCTION. */
xxbyte_status xxbyte_aml_name_read(const uint8_t *code, size_t size, xxbyte_aml_name *name);

xxbyte_status xxbyte_aml_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

#endif

#endif
