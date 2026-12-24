/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_SPIDERMONKEY_INTERNAL_H
#define XXBYTE_SPIDERMONKEY_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_SPIDERMONKEY

/* BEGIN GENERATED COUNTS */
#define XXBYTE_SM162_OP_COUNT 239u
#define XXBYTE_SM162_ATOM_COUNT 648u
/* END GENERATED COUNTS */

/* Operand kinds (one per opcode, see xxbyte_spidermonkey.h). */
enum {
    SM_K_NONE,
    SM_K_U8,
    SM_K_U16,
    SM_K_U24,
    SM_K_U32,
    SM_K_I8,
    SM_K_I32,
    SM_K_JUMP,
    SM_K_TABLESWITCH,
    SM_K_ENVCOORD,
    SM_K_ARGC,
    SM_K_ARG,
    SM_K_LOCAL,
    SM_K_RESUME,
    SM_K_DOUBLE,
    SM_K_GCTHING,
    SM_K_ATOM,
    SM_K_OBJECT,
    SM_K_REGEXP,
    SM_K_SCOPE,
    SM_K_BIGINT,
    SM_K_IC,
    SM_K_LOOPHEAD,
    SM_K_U8U8,
    SM_K_DEBUGCOORD,
    SM_K_SHAPE,
    SM_K_STRING
};

typedef struct xxbyte_sm_opinfo {
    const char *name;
    uint8_t length;
    uint8_t kind;
    int8_t nuses;
    int8_t ndefs;
    uint16_t group;
} xxbyte_sm_opinfo;

extern const xxbyte_sm_opinfo xxbyte_sm162_ops[XXBYTE_SM162_OP_COUNT];
extern const char *const xxbyte_sm162_atoms[XXBYTE_SM162_ATOM_COUNT];

/* Opcode table of a checked mode. */
const xxbyte_sm_opinfo *xxbyte_sm_ops(uint32_t mode, uint32_t *count);
/* Decodes one instruction (mode checked). */
xxbyte_status xxbyte_sm_decode(uint32_t mode, const uint8_t *code, size_t size, uint64_t address, xxbyte_instruction *insn);
/* Appends the double as the formatter prints it. */
int xxbyte_sm_fmt_double(xxbyte_fmt *fmt, uint64_t bits);
/* Container listing (xxbyte_disasm_file). */
xxbyte_status xxbyte_sm_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);
/* mozilla::HashBytes of data (the XDR content checksum). */
uint32_t xxbyte_sm_hash_bytes(const uint8_t *data, size_t size);

#endif

#endif
