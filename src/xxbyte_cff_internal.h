/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_CFF_INTERNAL_H
#define XXBYTE_CFF_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_CFF

#define CFF_OPERATOR_COUNT 52u
#define CFF_ID_INT (CFF_OPERATOR_COUNT + 1u)
#define CFF_ID_SHORTINT (CFF_OPERATOR_COUNT + 2u)
#define CFF_ID_FIXED (CFF_OPERATOR_COUNT + 3u)

typedef struct cff_opdef {
    uint16_t opcode; /* b0, or 0x0C00 | b1 */
    uint8_t id;      /* 1-based */
    uint8_t modes;   /* bit 0: CFF 1.0, bit 1: CFF2 */
    uint16_t group;  /* XXBYTE_GROUP_* */
    const char *name;
} cff_opdef;

extern const cff_opdef xxbyte_cff_operators[CFF_OPERATOR_COUNT];
extern const uint8_t xxbyte_cff_one_byte[32]; /* operator index + 1, or 0 */
extern const uint8_t xxbyte_cff_escape[256];  /* the same for 12 N */
extern const char *const xxbyte_cff_standard_strings[391];
/* SIDs of predefined charset 0 (ISOAdobe), 1 (Expert), 2 (ExpertSubset). */
const uint16_t *xxbyte_cff_predefined_charset(uint32_t which, uint32_t *count);

/* The operator definition of opcode valid in mode, or NULL. */
const cff_opdef *xxbyte_cff_operator(uint32_t mode, uint32_t opcode);
xxbyte_status xxbyte_cff_decode_insn(uint32_t mode, const xxbyte_cff_context *context, const uint8_t *code, size_t size, uint64_t address,
                                     xxbyte_instruction *insn);
xxbyte_status xxbyte_cff_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

#endif

#endif
