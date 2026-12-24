/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_TRUETYPE_H
#define XXBYTE_XXBYTE_TRUETYPE_H

#include "xxbyte_common.h"
#include "xxbyte_xxfc.h"

#if !XXBYTE_USE_TRUETYPE
#error "the TrueType instruction decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * TrueType hinting instructions: the bytecode of the 'fpgm' (font program)
 * and 'prep' (control value program) tables and of each glyph's
 * instructions in 'glyf' (Apple TrueType Reference Manual, chapter 5;
 * OpenType 1.9 "Instruction set"). One instruction is one opcode byte,
 * followed for the push instructions by their values: NPUSHB (0x40) a
 * count byte and count bytes, NPUSHW (0x41) a count byte and count
 * big-endian signed 16-bit words, PUSHB (0xB0-0xB7) 1-8 bytes, PUSHW
 * (0xB8-0xBF) 1-8 words.
 *
 * Mode: XXBYTE_TRUETYPE_MODE_DEFAULT (1), the only one.
 *
 * Text follows the fontTools disassembler (ttProgram, getAssembly with
 * preserve=True), on one line: the mnemonic with its argument bits in
 * brackets, "SVTCA[0]", "MIRP[11101]", "ROUND[01]", "[ ]" when the
 * instruction has none ("CALL[ ]"), and for a push the values separated
 * by single spaces: "PUSHB[ ] 1 2 3", "NPUSHW[ ] -1 300" (the count of
 * an NPUSH is not printed; NPUSHB with a count of 0 prints "NPUSHB[ ]").
 * The mnemonic string of the instruction is that whole first word,
 * brackets included. Bytes are unsigned (0..255), words signed.
 *
 * Opcodes that no instruction uses (0x28, 0x7B, 0x83, 0x84, 0x8F, 0x90,
 * 0x92-0xAF) decode as "INSTRn[ ]" with n the decimal opcode, as fontTools
 * prints them: an IDEF may define them, so they are not errors. Their id
 * is the one of the name "INSTR".
 *
 * Operands:
 *   argument bits   IMMEDIATE, XXBYTE_OPERAND_FLAG_IMPLICIT, size 0: the
 *                   opcode minus the mnemonic's first opcode (MIRP[11101]
 *                   has 29); already in the mnemonic text
 *   push values     table_count = the number of values, table_offset =
 *                   the offset of the first from the opcode; the first
 *                   up to 8 values are also IMMEDIATE operands (size 1,
 *                   or 2 and SIGNED for words); xxbyte_truetype_push_value
 *                   reads any of them
 * Groups: CALL and LOOPCALL CALL; JMPR JUMP | STOP; JROT, JROF and IF
 * CONDITIONAL; ELSE JUMP | STOP (reached in execution it skips to EIF);
 * ENDF RETURN | STOP. Jump offsets and function numbers are stack values,
 * so there are no BRANCH operands.
 */
#define XXBYTE_TRUETYPE_MODE_DEFAULT 1u

#define XXBYTE_TRUETYPE_KIND_UNDEFINED 0u
#define XXBYTE_TRUETYPE_KIND_NORMAL 1u
#define XXBYTE_TRUETYPE_KIND_PUSH 2u

typedef struct xxbyte_truetype_opcode_info {
    const char *mnemonic;   /* "MIRP[11101]", "PUSHB[ ]", "INSTR40[ ]" */
    const char *name;       /* "MIRP", "PUSHB", "INSTR" */
    const char *description; /* "MoveIndirectRelPt", "undefined" */
    uint32_t id;
    uint32_t kind;          /* XXBYTE_TRUETYPE_KIND_* */
    uint32_t base;          /* first opcode of the name */
    uint32_t arg_bits;      /* number of argument bits (0..5) */
    int32_t pops;           /* stack values taken, -1 variable */
    int32_t pushes;         /* stack values left, -1 variable */
    uint32_t group;         /* XXBYTE_GROUP_* */
} xxbyte_truetype_opcode_info;

/* The table entry of opcode (0..255; every opcode has one). */
XXBYTE_API xxbyte_status xxbyte_truetype_opcode_info_get(uint32_t opcode, xxbyte_truetype_opcode_info *info);
/* The first opcode and argument bit count of a name ("MIRP", "PUSHB",
 * case-insensitive), or -1. "INSTR" is not a name here. */
XXBYTE_API int32_t xxbyte_truetype_opcode_from_name(const char *name, uint32_t *arg_bits);
/* Value index (< table_count) of a decoded push instruction. */
XXBYTE_API xxbyte_status xxbyte_truetype_push_value(const xxbyte_instruction *instruction, uint32_t index, int32_t *value);
/* Standard Macintosh glyph name 0..257 of the 'post' table, or NULL. */
XXBYTE_API const char *xxbyte_truetype_mac_glyph_name(uint32_t index);

/*
 * Container listing. xxbyte_disasm_file(XXBYTE_FAMILY_TRUETYPE, ...) reads
 * a TrueType or OpenType font (sfnt version 0x00010000, "true", "typ1" or
 * "OTTO"), a collection ("ttcf", every font) or a WOFF 1.0 file (zlib
 * tables) and lists, for each font, "fpgm" and "prep" and then every
 * glyph whose 'glyf' entry has instructions (simple glyphs, and composite
 * glyphs with WE_HAVE_INSTRUCTIONS), in glyph order:
 *   ; font 0: 12 tables, 245 glyphs          (one header per font)
 *   ; fpgm: 1234 bytes
 *   0000  B0 00             PUSHB[ ] 0
 *   ...
 *   ; glyph 3 "A": 40 bytes
 * The listing lines are those of xxbyte_disasm_buf (addresses are offsets
 * in the program). Glyph names come from a 'post' table of format 1.0 or
 * 2.0. A damaged glyph or table is reported on a "; ..." line and the
 * listing goes on. WOFF 2.0 is not read (XXBYTE_STATUS_UNSUPPORTED_FORMAT).
 * mode is XXBYTE_MODE_AUTO or XXBYTE_TRUETYPE_MODE_DEFAULT.
 */

#ifdef __cplusplus
}
#endif

#endif
