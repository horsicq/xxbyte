/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_NEKO_H
#define XXBYTE_XXBYTE_NEKO_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_NEKO
#error "the Neko bytecode decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Neko VM bytecode (.n modules, written by nekoc). The code of a module is a
 * list of code words: an opcode, followed by one parameter word for the
 * opcodes that take one. In the file each opcode is one byte t:
 *   t & 3 == 0   opcode t >> 2, no parameter
 *   t & 3 == 1   opcode t >> 3 (0-31), parameter (t >> 2) & 1
 *   t & 3 == 2   opcode t >> 2, parameter in the next byte (0-255)
 *   t & 3 == 3   opcode t >> 2, parameter in the next 4 bytes (int32, LE)
 * One decoded instruction is one opcode; a JumpTable followed by its count
 * of Jump opcodes is one instruction with a switch table (below).
 *
 * Mode: XXBYTE_NEKO_MODE_NEKO2 (the only one).
 *
 * Mnemonics are Neko's opcode names ("AccNull", "AccStack", "ObjCall",
 * "JumpIfNot"); opcodes are Neko's numbers (AccNull 0 .. TailCall 63).
 * The parameter is printed in decimal; jumps (Jump, JumpIf, JumpIfNot,
 * Trap and the table entries) as "+n" / "-n", an offset in code words from
 * the jump's own opcode word. A parameter stored in a form nekoc does not
 * use is printed with the form: ":1" (the byte form, for a 0 or 1 that fits
 * the opcode byte), ":4" (the 4-byte form, for a value that fits a byte),
 * so that every encoding reads back exactly (xxasm).
 *
 * Operands (one at most, the parameter):
 *   AccInt, AccIndex, SetIndex, Pop, Call, ObjCall, Ret, MakeEnv,
 *   MakeArray, Apply, TailCall          IMMEDIATE, SIGNED
 *   AccStack, SetStack                  INDEX XXBYTE_INDEX_LOCAL
 *   AccGlobal, SetGlobal                INDEX XXBYTE_INDEX_GLOBAL
 *   AccEnv, SetEnv                      INDEX XXBYTE_INDEX_UPVALUE
 *   AccField, SetField                  INDEX XXBYTE_NEKO_INDEX_FIELD (the
 *                                       field's hash, val_id)
 *   AccBuiltin                          INDEX XXBYTE_NEKO_INDEX_BUILTIN
 *                                       (the hash of the builtin's name)
 *   Jump, JumpIf, JumpIfNot, Trap       IMMEDIATE, SIGNED and
 *                                       XXBYTE_NEKO_OPERAND_FLAG_JUMP
 *   JumpTable                           IMMEDIATE count; when the count
 *                                       Jump opcodes follow, they are the
 *                                       switch table (table_count,
 *                                       table_offset): "JumpTable 3 [+2, +4, +6]"
 * size is the encoded width of the parameter: 0 (in the opcode byte), 1
 * or 4. Groups: Call, ObjCall, Apply CALL; TailCall CALL | RETURN | STOP;
 * Jump JUMP | STOP; JumpIf, JumpIfNot CONDITIONAL; Ret RETURN | STOP;
 * JumpTable with its table SWITCH (xxbyte_switch_entry: key the case
 * number, target the offset in code words from the JumpTable opcode).
 *
 * Neko 2's Loop, MakeArray2 and AccInt32 (opcode numbers 64-66) do not fit
 * the 6-bit opcode field above and are not decoded.
 */
#define XXBYTE_NEKO_MODE_NEKO2 2u
#define XXBYTE_NEKO_MODE_DEFAULT XXBYTE_NEKO_MODE_NEKO2

#define XXBYTE_NEKO_INDEX_FIELD (XXBYTE_INDEX_FAMILY_FIRST + 0)
#define XXBYTE_NEKO_INDEX_BUILTIN (XXBYTE_INDEX_FAMILY_FIRST + 1)

#define XXBYTE_NEKO_OPERAND_FLAG_JUMP 0x1000u

/* Number of opcodes the file encoding reaches (AccNull .. TailCall). */
#define XXBYTE_NEKO_OPCODE_COUNT 64u

/* Mnemonic of an opcode, or NULL; whether it takes a parameter. */
XXBYTE_API const char *xxbyte_neko_opcode_name(uint32_t opcode);
XXBYTE_API int xxbyte_neko_opcode_has_param(uint32_t opcode);
/* Opcode of a mnemonic (case-insensitive), or -1. */
XXBYTE_API int32_t xxbyte_neko_opcode_from_name(const char *name);

/* Neko's field hash (val_id) of a name: the field ids of AccField,
 * SetField and AccBuiltin. */
XXBYTE_API int32_t xxbyte_neko_hash(const char *name);

/* Table entry index (< table_count) of a JumpTable: the Jump's offset and
 * the encoded width of its parameter (0, 1 or 4; either may be NULL). */
XXBYTE_API xxbyte_status xxbyte_neko_table_entry(const xxbyte_instruction *instruction, uint32_t index, int32_t *offset, uint32_t *width);

/* Mode name "neko2"; NULL for an invalid mode. */
XXBYTE_API const char *xxbyte_neko_mode_name(uint32_t mode);
XXBYTE_API xxbyte_status xxbyte_neko_mode_from_name(const char *name, uint32_t *mode);

/*
 * Container listing. xxbyte_disasm_file(XXBYTE_FAMILY_NEKO, ...) lists a
 * whole .n module (magic "NEKO"): the counts, the globals (variables,
 * functions with their code position and argument count, strings, floats,
 * the debug information), the fields with their hashes, and the code, one
 * opcode per line with its code word position "@N", the file offset and
 * bytes (unless the listing flags omit them) and the text, followed after
 * ";" by what the parameter names: the global, the field or builtin name,
 * the jump target "@N", the start of a function, and the source position
 * from the debug information.
 */

#ifdef __cplusplus
}
#endif

#endif
