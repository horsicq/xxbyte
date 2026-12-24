/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_ANGELSCRIPT_INTERNAL_H
#define XXBYTE_ANGELSCRIPT_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_ANGELSCRIPT

typedef struct xxbyte_as_op {
    const char *name;
    uint8_t count;
    uint8_t width[3]; /* 2, 4, 8, 0 = pointer */
    uint8_t role[3];  /* XXBYTE_ANGELSCRIPT_ROLE_* */
} xxbyte_as_op;

extern const xxbyte_as_op xxbyte_as_ops[XXBYTE_ANGELSCRIPT_OPCODE_COUNT];

#define XXBYTE_AS_OP_JMP 11u
#define XXBYTE_AS_OP_JMPP 57u

/* Valid mode (STREAM, STREAM | STRIPPED, MEM32, MEM64). */
int xxbyte_as_mode_valid(uint32_t mode);
#define XXBYTE_AS_IS_STREAM(mode) ((((mode) & ~XXBYTE_ANGELSCRIPT_MODE_STRIPPED)) == XXBYTE_ANGELSCRIPT_MODE_STREAM)

/* Decodes one instruction (mode checked). */
xxbyte_status xxbyte_as_decode(uint32_t mode, const uint8_t *code, size_t size, uint64_t address, xxbyte_instruction *insn);
/* Container listing (xxbyte_disasm_file). */
xxbyte_status xxbyte_as_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

#endif

#endif
