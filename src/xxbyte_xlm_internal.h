/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XLM_INTERNAL_H
#define XXBYTE_XLM_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_XLM

/* BEGIN GENERATED COUNTS */
#define XXBYTE_XLM_FTAB_COUNT 380u
#define XXBYTE_XLM_CETAB_COUNT 809u
/* END GENERATED COUNTS */

extern const char *const xxbyte_xlm_ftab[XXBYTE_XLM_FTAB_COUNT];
extern const uint8_t xxbyte_xlm_ftab_params[XXBYTE_XLM_FTAB_COUNT][2];
extern const char *const xxbyte_xlm_cetab[XXBYTE_XLM_CETAB_COUNT];

xxbyte_status xxbyte_xlm_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);
/* Decodes one token (mode checked). */
xxbyte_status xxbyte_xlm_decode_token(const uint8_t *code, size_t size, uint64_t address, xxbyte_instruction *insn);
/* Formula text into out (see xxbyte_xlm_formula). */
xxbyte_status xxbyte_xlm_formula_buf(const uint8_t *rgce, size_t size, const xxbyte_xlm_names *names, xx_buf_t *out);

#endif

#endif
