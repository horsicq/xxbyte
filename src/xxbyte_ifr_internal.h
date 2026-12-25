/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_IFR_INTERNAL_H
#define XXBYTE_IFR_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_IFR

#include "xxbyte/xxbyte_ifr.h"

#define XXBYTE_IFR_MAX_FIELDS 20u

/* One decoded field of an opcode. */
typedef struct xxbyte_ifr_field {
    const char *name; /* not NUL-terminated: name_size characters */
    uint8_t name_size;
    char type;       /* a layout type; 'm' fields are stored as '1' '2' '4' '8' */
    uint8_t offset;  /* from the first byte of the opcode */
    uint8_t size;    /* in bytes */
    uint64_t value;  /* numbers and ids */
} xxbyte_ifr_field;

typedef struct xxbyte_ifr_parsed {
    const xxbyte_ifr_op *op;
    uint32_t id;
    uint8_t length;
    uint8_t scope;
    uint8_t field_count;
    uint8_t extra_offset; /* bytes after the fields: [extra_offset, length) */
    xxbyte_ifr_field fields[XXBYTE_IFR_MAX_FIELDS];
} xxbyte_ifr_parsed;

/* Splits the opcode at code into fields. XXBYTE_STATUS_OK,
 * _TRUNCATED or _INVALID_INSTRUCTION. */
xxbyte_status xxbyte_ifr_parse(const uint8_t *code, size_t code_size, xxbyte_ifr_parsed *parsed);
/* Appends "XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX" for the 16 bytes at p. */
int xxbyte_ifr_put_guid(xx_buf_t *out, const uint8_t *p);

xxbyte_status xxbyte_ifr_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

#endif

#endif
