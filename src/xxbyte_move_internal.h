/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_MOVE_INTERNAL_H
#define XXBYTE_MOVE_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_MOVE

#include "xxbyte/xxbyte_move.h"
#include "xxbyte_decode_fields.h"

/* StatusCode values the deserializer and bounds checker report, named as
 * the crate's Debug prints them (xxbyte_move_status_names). */
typedef enum mv_status {
    MV_OK = 0,
    MV_MALFORMED,
    MV_BAD_MAGIC,
    MV_UNKNOWN_VERSION,
    MV_BAD_HEADER_TABLE,
    MV_DUPLICATE_TABLE,
    MV_UNKNOWN_TABLE_TYPE,
    MV_UNKNOWN_SERIALIZED_TYPE,
    MV_UNKNOWN_ABILITY,
    MV_UNKNOWN_NATIVE_STRUCT_FLAG,
    MV_UNKNOWN_OPCODE,
    MV_BAD_U64,
    MV_BAD_U128,
    MV_INVALID_FLAG_BITS,
    MV_UNKNOWN_INVARIANT_VIOLATION_ERROR,
    MV_INDEX_OUT_OF_BOUNDS,
    MV_NO_MODULE_HANDLES,
    MV_TOO_MANY_LOCALS,
    MV_NUMBER_OF_TYPE_ARGUMENTS_MISMATCH,
    MV_OUT_OF_MEMORY, /* not a crate status */
    MV_STATUS_COUNT
} mv_status;

extern const char *const xxbyte_move_status_names[MV_STATUS_COUNT];

/* One decoded bytecode. */
typedef struct mv_bytecode {
    uint8_t op;
    uint64_t a; /* index, local, u8/u64 value, low half of u128 */
    uint64_t b; /* high half of u128, VecPack/VecUnpack count */
} mv_bytecode;

/*
 * Reads one bytecode of a binary of the given version from p[0..size) as
 * the crate's load_code does. Returns MV_OK and sets *used, or the
 * StatusCode the crate gives; *eof is set when the error is a missing byte.
 */
mv_status xxbyte_move_read_bytecode(uint32_t version, const uint8_t *p, size_t size, size_t *used, mv_bytecode *out, int *eof);

/* Appends the Debug text of a bytecode. */
int xxbyte_move_format_bytecode(xx_buf_t *out, const mv_bytecode *bc);

/* Appends the decimal text of the 128-bit value hi:lo. */
int xxbyte_move_append_u128(xx_buf_t *out, uint64_t lo, uint64_t hi);

xxbyte_status xxbyte_move_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

#endif

#endif
