/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_ELC_H
#define XXBYTE_XXBYTE_ELC_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_ELC
#error "the Emacs Lisp byte-code (.elc) decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Emacs Lisp byte-code: the code string of a byte-code function object
 * (#[ARGS CODE CONSTANTS DEPTH ...] in a .elc file), a unibyte string of
 * one-byte opcodes, some with one or two operand bytes (16-bit operands
 * are little-endian). One decoded instruction is one opcode with its
 * operand bytes. The address passed to the decoder must be the offset of
 * the instruction in the code string: jump operands are absolute offsets
 * in that string.
 *
 * Mode: the Emacs major version whose opcode set is decoded,
 * XXBYTE_ELC_MODE_MIN (19) to XXBYTE_ELC_MODE_MAX (31); the default is 30.
 *   19-23  dynamic binding only: no stack-ref, stack-set, stack-set2,
 *          discardN; unbind-all (146) and the relative jumps (170-174)
 *   24     lexical binding (24.1): stack-ref, stack-set, stack-set2,
 *          discardN
 *   25     the handler opcodes (24.4): pophandler, pushconditioncase,
 *          pushcatch
 *   26-31  switch; unbind-all and the relative jumps are gone
 *
 * Mnemonics are the names Emacs's disassembler prints (the bytecomp
 * operator names without "byte-"): "varref", "goto-if-nil", "string=",
 * "discardN-preserve-tos". constant2 (129) prints as "constant" and
 * stack-set2 (179) as "stack-set", as the disassembler shows them. The
 * relative jumps, which bytecomp never named, are "Rgoto",
 * "Rgoto-if-nil", "Rgoto-if-not-nil", "Rgoto-if-nil-else-pop" and
 * "Rgoto-if-not-nil-else-pop".
 *
 * Operands (operand size is the number of operand bytes, 0 when the value
 * is in the opcode):
 *   constant, constant2          INDEX XXBYTE_INDEX_CONSTANT
 *   varref, varset, varbind      INDEX XXBYTE_ELC_INDEX_SYMBOL (a
 *                                constants-vector index naming a variable)
 *   call                         IMMEDIATE argument count
 *   unbind                       IMMEDIATE binding count
 *   stack-ref, stack-set(2)      IMMEDIATE stack depth
 *   discardN(-preserve-tos)      IMMEDIATE count (the operand byte without
 *                                its 0x80 "preserve top" bit)
 *   listN, concatN, insertN      IMMEDIATE count
 *   goto*, pushcatch,            BRANCH absolute target
 *   pushconditioncase, Rgoto*
 * The index and count forms have up to three encodings (in the opcode, one
 * operand byte, two). Text shows the plain number for the encoding bytecomp
 * would choose and "byte N" / "word N" for a longer one ("varref byte 3"
 * is 0E 03, "constant word 5" is 81 05 00), so that every encoding prints
 * differently and reads back (xxasm).
 *
 * Groups: call is CALL; goto JUMP | STOP; goto-if-* CONDITIONAL;
 * pushcatch and pushconditioncase CONDITIONAL (the handler target);
 * return RETURN | STOP; switch SWITCH. switch takes its jump table (a hash
 * table constant pushed just before it) from the stack, so the instruction
 * itself has no table (table_count 0); the file listing prints the table.
 */
#define XXBYTE_ELC_MODE_MIN 19u
#define XXBYTE_ELC_MODE_MAX 31u
#define XXBYTE_ELC_MODE_DEFAULT 30u

#define XXBYTE_ELC_INDEX_SYMBOL (XXBYTE_INDEX_FAMILY_FIRST + 0)

/* Set on an index or count operand that uses a longer encoding than
 * bytecomp chooses for its value ("byte N", "word N"). */
#define XXBYTE_ELC_OPERAND_FLAG_LONG 0x1000u

/* Opcode name in mode (NULL when the opcode is not defined there). The
 * name of an opcode with an operand range is that of the range
 * ("varref" for 8..15). */
XXBYTE_API const char *xxbyte_elc_opcode_name(uint32_t mode, uint32_t opcode);

/* Mode name "emacs26"; NULL for an invalid mode. */
XXBYTE_API const char *xxbyte_elc_mode_name(uint32_t mode);
/* Accepts "emacsNN", "elcNN" and "NN". */
XXBYTE_API xxbyte_status xxbyte_elc_mode_from_name(const char *name, uint32_t *mode);

/*
 * Lexical argument descriptor of a byte-code function (#[257 ...]):
 * bits 0-6 the required count, bit 7 &rest, bits 8-14 the count of
 * non-&rest parameters. Returns 0 when value is not a valid descriptor.
 */
XXBYTE_API int xxbyte_elc_argdesc(int64_t value, uint32_t *required, uint32_t *total, int *rest);

/*
 * Container listing. xxbyte_disasm_file(XXBYTE_FAMILY_ELC, ...) reads a
 * .elc file: the ";ELC" header and its version byte (which picks the mode
 * for XXBYTE_MODE_AUTO), then every top-level form, skipping "#@N"
 * blocks (dynamic docstrings and lazily loaded functions, whose objects
 * are read too) and comments. It lists every byte-code function it finds
 * (#[...] anywhere, also inside constants vectors and lazy "#@" blocks,
 * and the (byte-code CODE CONSTANTS DEPTH) forms of old files): the form
 * it belongs to ("(defalias 'foo"), the argument list (a list for
 * dynamic binding, a descriptor for lexical binding), the depth, the
 * docstring (a "(#$ . POS)" reference is read from the file), the
 * interactive spec, the constants vector one entry per line, and the code,
 * one instruction per line with the constant or variable an index names
 * as a comment, and the key -> target pairs of each switch jump table.
 * The reader handles the printed forms .elc files use: strings with
 * every Emacs escape (unibyte \NNN and \xNN, \^X, \C-, \M-, \uNNNN),
 * characters ?x, integers in every radix, floats, symbols with
 * backslashes, lists and dotted pairs, quote shorthands, vectors,
 * #s(...) records and hash tables, #&N"..." bool vectors, #^[ char
 * tables, #("..." props) strings, #N= / #N# shared structure, #$, ##,
 * #: and #_ symbols.
 */

#ifdef __cplusplus
}
#endif

#endif
