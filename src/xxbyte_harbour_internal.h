/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_HARBOUR_INTERNAL_H
#define XXBYTE_HARBOUR_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_HARBOUR

/* Opcodes the listing and the scanner look at. */
enum {
    HB_OP_ENDBLOCK = 6,
    HB_OP_ENDPROC = 7,
    HB_OP_FRAME = 13,
    HB_OP_LINE = 36,
    HB_OP_LOCALNAME = 37,
    HB_OP_MODULENAME = 51,
    HB_OP_PARAMETER = 71,
    HB_OP_PUSHBLOCK = 89,
    HB_OP_PUSHBLOCKSHORT = 90,
    HB_OP_SFRAME = 116,
    HB_OP_STATICS = 117,
    HB_OP_STATICNAME = 118,
    HB_OP_SWITCH = 133,
    HB_OP_VFRAME = 149,
    HB_OP_LARGEFRAME = 150,
    HB_OP_LARGEVFRAME = 151,
    HB_OP_PUSHBLOCKLARGE = 161
};

/* Decodes one p-code at code[0] (mode already checked); insn is zeroed by
 * the caller except family, mode, address and code. */
xxbyte_status xxbyte_harbour_decode_one(const uint8_t *code, size_t size, uint64_t address, xxbyte_instruction *insn);

/* Appends bytes as a quoted string literal ("a\"b\x01"). */
void xxbyte_harbour_put_string(xx_buf_t *out, const uint8_t *text, size_t length);

/*
 * Checks that code[0..size) is one whole function: every byte decodes, the
 * code blocks nest and close with endblock, every jump target (and switch
 * case target) is the start of an instruction, and the last instruction is
 * endproc. Returns 1 when it is.
 */
int xxbyte_harbour_function_valid(const uint8_t *code, size_t size);

/*
 * The length of the function that starts at code[0], or 0: decodes from
 * code[0] up to the first endproc outside every block and validates it as
 * xxbyte_harbour_function_valid does. limit bounds the length.
 */
size_t xxbyte_harbour_function_length(const uint8_t *code, size_t size, size_t limit);

xxbyte_status xxbyte_harbour_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

#endif

#endif
