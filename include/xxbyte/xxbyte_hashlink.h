/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_HASHLINK_H
#define XXBYTE_XXBYTE_HASHLINK_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_HASHLINK
#error "the HashLink bytecode decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * HashLink bytecode (Haxe's VM, .hl files). A function body is a list of
 * opcodes; each opcode is one byte followed by its arguments, each in the
 * variable-length "index" encoding of HashLink's reader:
 *   0xxxxxxx                     0..127
 *   10sxxxxx xxxxxxxx            13 bits, s = negative
 *   11sxxxxx xxxxxxxx x8 x8      29 bits (big-endian), s = negative
 * except the argument count of the call opcodes with a list (calln,
 * callmethod, callthis, callclosure, makeenum), which is one plain byte.
 * One decoded instruction is one opcode.
 *
 * Modes: XXBYTE_HASHLINK_MODE_HL5 (bytecode version 5 and later, the
 * default) and XXBYTE_HASHLINK_MODE_HL4 (versions 2-4). They decode alike;
 * only the operand of "bytes" differs: an index into the bytes table from
 * version 5, into the string table before.
 *
 * Mnemonics are HashLink's opcode names without the "O" and in lowercase
 * ("mov", "call2", "jslt", "jalways", "getthis", "enumfield"). Opcodes are
 * HashLink's numbers (0 mov .. 101 catch).
 *
 * Operands, in encoding order:
 *   registers          REGISTER                      r3
 *   functions          INDEX XXBYTE_INDEX_FUNCTION   f12 (the findex of a
 *                      function or native)
 *   globals            INDEX XXBYTE_INDEX_GLOBAL     g4
 *   ints, floats,      INDEX _INT, _FLOAT, _STRING,  i0, d0, s5, b1, t7
 *   strings, bytes,    _BYTES, _TYPE
 *   types
 *   object fields and  INDEX _FIELD                  fld2
 *   methods
 *   enum constructors  INDEX _CONSTRUCT              ctr1
 *   constants          IMMEDIATE, SIGNED             1, -5
 *   jumps              IMMEDIATE, SIGNED and         +3, -2
 *                      XXBYTE_HASHLINK_OPERAND_FLAG_JUMP: the offset in
 *                      opcodes from the next opcode
 * Every operand value is signed (the reader accepts negative indices; the
 * runtime rejects them later). size is the encoded width, 1, 2 or 4 bytes.
 * Values written in a longer form than HashLink's writer uses, and "-0" (the
 * sign bit with a zero value), print with the width: "r3:2", "f-0:4", so
 * that every encoding reads back exactly (xxasm). "-0" alone is 2 bytes.
 *
 * Calls with an argument list print the arguments in parentheses:
 *   call2 r0, f3(r1, r2)   calln r0, f3(r1, r2, r3)   callmethod r0, fld2(r1)
 *   callclosure r0, r5(r1) makeenum r0, ctr1(r2, r3)
 * For calln, callmethod, callthis, callclosure and makeenum the third
 * operand is the count byte (IMMEDIATE with XXBYTE_HASHLINK_OPERAND_FLAG_COUNT,
 * not printed) and the arguments are table entries (table_count,
 * table_offset; xxbyte_hashlink_table_entry). switch prints its jump table
 * in brackets and then the end offset, "switch r1, [+2, +5, +0], +7"; its
 * entries are the table (XXBYTE_GROUP_SWITCH; xxbyte_switch_entry gives the
 * case number as key and the offset in opcodes from the next opcode as
 * target, not an address).
 *
 * Groups: call opcodes CALL; jtrue .. jnoteq CONDITIONAL; jalways
 * JUMP | STOP; switch SWITCH; ret RETURN | STOP; throw and rethrow
 * THROW | STOP.
 *
 * The resolver is called for INDEX operands and list entries that are
 * functions, globals, types and the like (not for registers).
 */
#define XXBYTE_HASHLINK_MODE_HL4 4u
#define XXBYTE_HASHLINK_MODE_HL5 5u
#define XXBYTE_HASHLINK_MODE_DEFAULT XXBYTE_HASHLINK_MODE_HL5

#define XXBYTE_HASHLINK_INDEX_INT (XXBYTE_INDEX_FAMILY_FIRST + 0)
#define XXBYTE_HASHLINK_INDEX_FLOAT (XXBYTE_INDEX_FAMILY_FIRST + 1)
#define XXBYTE_HASHLINK_INDEX_STRING (XXBYTE_INDEX_FAMILY_FIRST + 2)
#define XXBYTE_HASHLINK_INDEX_BYTES (XXBYTE_INDEX_FAMILY_FIRST + 3)
#define XXBYTE_HASHLINK_INDEX_TYPE (XXBYTE_INDEX_FAMILY_FIRST + 4)
#define XXBYTE_HASHLINK_INDEX_FIELD (XXBYTE_INDEX_FAMILY_FIRST + 5)
#define XXBYTE_HASHLINK_INDEX_CONSTRUCT (XXBYTE_INDEX_FAMILY_FIRST + 6)

#define XXBYTE_HASHLINK_OPERAND_FLAG_JUMP 0x1000u
#define XXBYTE_HASHLINK_OPERAND_FLAG_COUNT 0x2000u
/* The encoding has the sign bit with a zero value ("-0"). */
#define XXBYTE_HASHLINK_OPERAND_FLAG_NEGZERO 0x4000u

/* Number of opcodes (102: mov .. catch); the opcode of one is below it. */
#define XXBYTE_HASHLINK_OPCODE_COUNT 102u

/* Mnemonic of an opcode, or NULL. */
XXBYTE_API const char *xxbyte_hashlink_opcode_name(uint32_t opcode);
/* Opcode of a mnemonic (case-insensitive), or -1. */
XXBYTE_API int32_t xxbyte_hashlink_opcode_from_name(const char *name);

/*
 * Reads one HashLink index at p[0..size): value, encoded width (1, 2 or 4)
 * and whether it is "-0". Returns XXBYTE_STATUS_OK or _TRUNCATED.
 */
XXBYTE_API xxbyte_status xxbyte_hashlink_read_index(const uint8_t *p, size_t size, int32_t *value, uint32_t *width, int *negative_zero);

/*
 * Table entry index (< table_count) of a call list (a register) or of a
 * switch (a jump offset): value, the encoded width and the "-0" flag (any
 * may be NULL).
 */
XXBYTE_API xxbyte_status xxbyte_hashlink_table_entry(const xxbyte_instruction *instruction, uint32_t index, int32_t *value, uint32_t *width,
                                                     int *negative_zero);

/* Mode names "hl5" ("hashlink") and "hl4"; NULL for an invalid mode. */
XXBYTE_API const char *xxbyte_hashlink_mode_name(uint32_t mode);
XXBYTE_API xxbyte_status xxbyte_hashlink_mode_from_name(const char *name, uint32_t *mode);

/*
 * Container listing. xxbyte_disasm_file(XXBYTE_FAMILY_HASHLINK, ...) lists a
 * whole .hl module (header "HLB", bytecode versions 2-7): the header
 * counts, the int, float, string and bytes tables, the debug files, the
 * types, globals, natives, then every function with its registers and
 * opcodes, then the constants. Opcode lines give the opcode number "@N",
 * the file offset and bytes (unless the listing flags omit them), the text
 * as the decoder prints it, and after ";" what the operands name: the jump
 * target "@N", the int or float value, the string, the function, and the
 * source line from the debug information. XXBYTE_MODE_AUTO takes the mode
 * from the version byte.
 */

#ifdef __cplusplus
}
#endif

#endif
