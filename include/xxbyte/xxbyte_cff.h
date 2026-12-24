/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_CFF_H
#define XXBYTE_XXBYTE_CFF_H

#include "xxbyte_common.h"
#include "xxbyte_xxfc.h"

#if !XXBYTE_USE_CFF
#error "the CFF charstring decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * CFF Type 2 charstrings: the glyph programs and subroutines of a 'CFF '
 * (CFF 1.0, Adobe TN #5176 / #5177) or 'CFF2' (OpenType 1.9) table. A
 * charstring is a postfix stream of numbers and operators; one decoded
 * instruction is one token:
 *   32..246              a 1-byte integer, b0 - 139 (-107..107)
 *   247..250, 251..254   a 2-byte integer (108..1131, -1131..-108)
 *   28                   "shortint": a big-endian int16
 *   255                  a 16.16 fixed-point number
 *   0..31 except 28      an operator; 12 is the escape of the two-byte
 *                        operators "12 N"
 *   19, 20               hintmask, cntrmask: the operator and its mask
 *                        bytes, one bit per stem hint
 *
 * Modes: XXBYTE_CFF_MODE_CFF (1, the default: most fonts carry CFF 1.0)
 * and XXBYTE_CFF_MODE_CFF2 (2). CFF 1.0 has no vsindex (15) and blend
 * (16); CFF2 has no return (11), endchar (14), dotsection (12 0) and none
 * of the arithmetic, storage and stack operators (12 3 .. 12 30). An
 * operator the mode does not have, and an undefined one (0, 2, 9, 13, 17,
 * 12 1, ...), is XXBYTE_STATUS_INVALID_INSTRUCTION.
 *
 * Mnemonics: the operator names of the Type 2 specification ("rmoveto",
 * "callgsubr", "hflex1", "dotsection"), and for numbers "int" (1- and
 * 2-byte forms), "shortint" (28) and "fixed" (255). opcode is b0 for
 * one-byte tokens, 0x0C00 | b1 for "12 b1". Text, which reads back to the
 * same bytes (xxasm):
 *   int 100, int -1131         IMMEDIATE, SIGNED; size 1 or 2
 *   shortint 5                 IMMEDIATE, SIGNED; size 2
 *   fixed 0.5, fixed -12.0     IMMEDIATE, SIGNED |
 *                              XXBYTE_CFF_OPERAND_FLAG_FIXED: value is the
 *                              raw 16.16 number; size 4. The text is the
 *                              shortest decimal that rounds back to the
 *                              same 16.16 value, as fontTools writes it
 *                              (fixedTools.floatToFixedToStr), always with
 *                              a fraction ("100.0")
 *   hintmask 1011000011110000  BYTES (value 1, size = the mask bytes): the
 *                              bits of each byte, most significant first,
 *                              as fontTools' ttx writes them; nothing for
 *                              a mask of no bytes
 *   rmoveto                    operators have no operands
 * Groups: callsubr and callgsubr CALL; return and endchar RETURN | STOP.
 * The subroutine number is the number before the call, not an operand.
 *
 * The length of a hint mask is not in the charstring: it is one bit per
 * stem hint declared so far (hstem, vstem, hstemhm, vstemhm, and the
 * implicit vstem operands before the first mask), rounded up to bytes,
 * and stems may be declared in subroutines. Give it with a decode context
 * (xxbyte_decode_ex, xxbyte_disasm_buf_ex: a const xxbyte_cff_context *);
 * without one a mask has no bytes. xxbyte_cff_list_charstring and the file
 * listing work it out.
 */
#define XXBYTE_CFF_MODE_CFF 1u
#define XXBYTE_CFF_MODE_CFF2 2u
#define XXBYTE_CFF_MODE_DEFAULT XXBYTE_CFF_MODE_CFF

#define XXBYTE_CFF_OPERAND_FLAG_FIXED 0x1000u /* a 16.16 fixed-point value */

typedef struct xxbyte_cff_context {
    uint32_t mask_bytes; /* bytes of a hintmask / cntrmask mask */
} xxbyte_cff_context;

/* The operator name of opcode (b0, or 0x0C00 | b1) in mode, or NULL. */
XXBYTE_API const char *xxbyte_cff_operator_name(uint32_t mode, uint32_t opcode);
/* The opcode of an operator name in mode (case-insensitive), or -1. */
XXBYTE_API int32_t xxbyte_cff_opcode_from_name(uint32_t mode, const char *name);

/* Writes the text of a 16.16 value ("0.5", "-12.0") to buffer and returns
 * its full length (snprintf-like; at most 18 characters). */
XXBYTE_API size_t xxbyte_cff_format_fixed(int32_t fixed, char *buffer, size_t buffer_size);
/* Reads a decimal number ("0.5", "-12", "1e-3", "+.25") as a 16.16 value,
 * rounding as fontTools does (floor(x * 65536 + 0.5), exactly). Returns
 * XXBYTE_STATUS_OK, or XXBYTE_STATUS_INVALID_ARGUMENT for text that is not
 * a number or a value outside -32768.0 .. 32767.99998. */
XXBYTE_API xxbyte_status xxbyte_cff_parse_fixed(const char *text, int32_t *fixed);

/*
 * Lists one charstring as xxbyte_disasm_buf does, giving each hint mask
 * the length the stems before it declare, as fontTools' decompiler
 * (SimpleT2Decompiler) counts them: the operands of hstem, vstem, hstemhm
 * and vstemhm, and before the first mask the operands still on the stack,
 * two per stem; blend (CFF2) leaves one value per blend, using
 * num_regions regions (the vsindex operator cannot change it here).
 * Subroutines are not followed: a call only takes its number off the
 * stack. After an undefined operator, or a token that does not decode,
 * the rest is listed with masks of no bytes. A "12 N" escape that the mode
 * does not have is one "db 0x0C, 0xNN" line (xxbyte_disasm_buf lists its
 * two bytes one by one).
 */
XXBYTE_API xxbyte_status xxbyte_cff_list_charstring(uint32_t mode, const uint8_t *code, size_t code_size, uint32_t num_regions, uint32_t listing_flags,
                                                    xx_buf_t *out);

/*
 * Container listing. xxbyte_disasm_file(XXBYTE_FAMILY_CFF, ...) reads an
 * OpenType font with a 'CFF ' or 'CFF2' table (sfnt "OTTO", 0x00010000 or
 * "true"), a collection ("ttcf"), a WOFF 1.0 file, or a bare CFF / CFF2
 * table, and lists for each font (a CFF 1.0 table may hold several) every
 * glyph's charstring in glyph order, then the global subroutines, then
 * the local subroutines of each Private DICT:
 *   ; font 0 "Name": CFF, 245 glyphs, 12 global subrs, 1 private dicts
 *   ; glyph 0 ".notdef": fd 0, 12 bytes
 *   ; global subr 5 (call -102): 20 bytes
 *   ; local subr 3 of fd 0 (call -104): 31 bytes
 * Names: a CFF 1.0 charset (custom, or ISOAdobe, Expert, ExpertSubset;
 * "cid01234" in a CID-keyed font); CFF2 glyphs have no names. The mode
 * comes from the table (XXBYTE_MODE_AUTO), or a given mode must match it.
 * Hint masks are sized by running the charstrings as fontTools'
 * decompiler does: glyphs in order, calls followed (subroutine bias,
 * Python-style negative indexes, at most 64 nested calls; a run stops
 * after 2^20 tokens, and the runs of one font after 2^26 in all), blend and
 * vsindex with the region counts of the CFF2 variation store; a
 * subroutine keeps the masks of its first complete run (a later run that
 * needs masks of another length stops there, as fontTools' check does),
 * and one that no glyph calls is run on its own (global ones with the
 * Private DICT of font dict 0) when it is listed. A charstring that this
 * cannot run (a call with a bad number, an arithmetic operator, a mask
 * past the end) gets a "; run stopped at OFFSET: reason" line and is
 * listed with masks of no bytes from where the run stopped. In an sfnt
 * file each font starts with "; sfnt font N: 'CFF ' table, SIZE bytes"
 * (or a line saying it has no CFF table). As in xxbyte_cff_list_charstring,
 * a "12 N" escape the mode does not have is one "db 0x0C, 0xNN" line.
 * Type 1 charstrings (CharstringType 1) and WOFF 2.0 are not read
 * (WOFF 2.0, and data that is neither, is XXBYTE_STATUS_UNSUPPORTED_FORMAT).
 */

#ifdef __cplusplus
}
#endif

#endif
