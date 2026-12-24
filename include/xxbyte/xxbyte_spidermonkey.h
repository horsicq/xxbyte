/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_SPIDERMONKEY_H
#define XXBYTE_XXBYTE_SPIDERMONKEY_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_SPIDERMONKEY
#error "the SpiderMonkey bytecode decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * SpiderMonkey bytecode: the JSOp instructions of Mozilla's JavaScript
 * engine (Firefox, the js shell), as they are stored in the bytecode of a
 * script (ImmutableScriptData) inside an XDR-encoded stencil: what
 * compileToStencilXDR and the shell's script cache entries produce, and what
 * Firefox writes to its startup and script caches (JS::EncodeStencil).
 *
 * Mode. The bytecode has no version of its own: opcodes are renumbered,
 * added and removed between releases, and the XDR header carries only a
 * build id (the shell writes "JS-shell" plus a NUL and "-8l"; Firefox its
 * application build id), which a reader can compare but not map to a
 * release. Every mode is therefore one release, given by its major version:
 *
 *   XXBYTE_SPIDERMONKEY_MODE_162  Firefox / SpiderMonkey 162 (239 opcodes,
 *                                 checked against the 162.0.2 js shell)
 *
 * Older releases are not tabulated (no reference shell was available to
 * check them). XXBYTE_SPIDERMONKEY_MODE_DEFAULT is 162.
 *
 * Instructions are one opcode byte and its operands, little-endian and
 * unaligned; the length of an instruction depends only on its opcode.
 * Opcodes at or past the release's opcode count are
 * XXBYTE_STATUS_INVALID_INSTRUCTION and an instruction running past
 * code_size is XXBYTE_STATUS_TRUNCATED. Pass the address of an instruction
 * as its offset in the script's bytecode: jump targets are absolute in that
 * space. Mnemonics are the engine's own opcode names (GetProp, JumpIfFalse,
 * TableSwitch); opcode is the byte and id is opcode + 1.
 *
 * Operands, in encoding order; text is decimal, with ", " between operands:
 *   u8, u16, u24, u32, argc      IMMEDIATE (Symbol, TypeofEq, NewInit,
 *                                CheckIsObj, ThrowMsg, ... kinds; Uint16,
 *                                Uint24, NewArray, InitElemArray, Lineno,
 *                                PopN, DupAt, Pick values; Call/New argc)
 *   i8, i32                      IMMEDIATE, SIGNED (Int8, Int32)
 *   jump                         BRANCH: value = address + the signed 32-bit
 *                                offset, extra = the offset; text "0x002a"
 *   TableSwitch                  BRANCH default (as jump), IMMEDIATE low and
 *                                high (SIGNED), INDEX _RESUME: the first of
 *                                high - low + 1 case targets, which are
 *                                entries of the script's resume-offset table
 *                                (xxbyte_spidermonkey_switch_entry)
 *   env coordinate               IMMEDIATE hops (16-bit), IMMEDIATE slot
 *                                (24-bit): GetAliasedVar 1, 5
 *   argument, local              INDEX XXBYTE_INDEX_ARGUMENT (16-bit),
 *                                XXBYTE_INDEX_LOCAL (24-bit)
 *   resume index                 INDEX _RESUME (24-bit: Yield, Await,
 *                                InitialYield)
 *   Double                       FLOAT, 8 bytes: the shortest decimal that
 *                                reads back ("1.5", "1e+300", "-0", "inf"),
 *                                "nan" for the canonical NaN and
 *                                "nan(0x7FF8000000000001)" for any other
 *   GC things                    INDEX into the script's GC-thing list
 *                                (32-bit), kind by opcode: _ATOM (GetProp,
 *                                GetName, ...), _STRING (String), _OBJECT
 *                                (Object, Lambda, FunWithProto,
 *                                CallSiteObj), _SHAPE (NewObject), _REGEXP,
 *                                _SCOPE (PushLexicalEnv, ...), _BIGINT and
 *                                _GCTHING (GlobalOrEvalDeclInstantiation)
 *   IC index                     IMMEDIATE with _OPERAND_FLAG_IC (32-bit:
 *                                JumpTarget, AfterYield); LoopHead: IC index,
 *                                then IMMEDIATE depth hint (8-bit)
 *   two bytes                    two IMMEDIATE (CheckPrivateField)
 * A resolver replaces the text of INDEX and BRANCH operands.
 *
 * Groups: Goto and Default JUMP|STOP; JumpIfFalse, JumpIfTrue, And, Or,
 * Coalesce and Case CONDITIONAL; TableSwitch SWITCH|STOP; Return, RetRval
 * and FinalYieldRval RETURN|STOP; Throw, ThrowWithStack, ThrowMsg and
 * ThrowSetConst THROW|STOP; the call and construct opcodes (Call ...
 * SpreadSuperCall) CALL.
 *
 *   06                    One
 *   07 FE                 Int8 -2
 *   BC 01 00 00 00        GetGName 1
 *   9A 0C 00 00 00 (at 4) JumpIfFalse 0x0010
 *   C2 01 00 4E 00 00     GetAliasedVar 1, 78
 *   0A 00 00 00 00 00 00 F8 3F   Double 1.5
 *
 * Containers. xxbyte_disasm_file reads a stencil XDR buffer of the mode's
 * release: the header (build id, content length, content hash, checked),
 * the script source (file name, display and source-map URLs, start
 * position, and the source text when it is stored uncompressed), the
 * atoms, the scopes and their bindings, the regexps, BigInts and object
 * literals, the bytecode of every compiled script, the GC-thing lists and
 * the scripts (name, kind, extent, arguments). It lists the header, the
 * tables and then every script with its GC things, its bytecode (operands
 * named from the file in trailing "; ..." comments, TableSwitch cases from
 * the resume offsets), its resume offsets, scope notes and try notes. Lazy
 * scripts (functions the engine has not compiled yet) are listed without
 * bytecode. A module's metadata is shown as its size. A file whose layout
 * does not read to its end marker is XXBYTE_STATUS_INVALID_INSTRUCTION;
 * compressed or UTF-8 source text, and scope kinds this reader has not seen
 * from the reference shell (eval, wasm), are XXBYTE_STATUS_UNSUPPORTED_FORMAT.
 * The XDR layout itself changes between releases as the opcodes do: the
 * mode names the release whose layout is read.
 */
#define XXBYTE_SPIDERMONKEY_MODE_162 162u
#define XXBYTE_SPIDERMONKEY_MODE_DEFAULT XXBYTE_SPIDERMONKEY_MODE_162

#define XXBYTE_SPIDERMONKEY_INDEX_GCTHING (XXBYTE_INDEX_FAMILY_FIRST + 0)
#define XXBYTE_SPIDERMONKEY_INDEX_ATOM (XXBYTE_INDEX_FAMILY_FIRST + 1)
#define XXBYTE_SPIDERMONKEY_INDEX_STRING (XXBYTE_INDEX_FAMILY_FIRST + 2)
#define XXBYTE_SPIDERMONKEY_INDEX_OBJECT (XXBYTE_INDEX_FAMILY_FIRST + 3)
#define XXBYTE_SPIDERMONKEY_INDEX_SHAPE (XXBYTE_INDEX_FAMILY_FIRST + 4)
#define XXBYTE_SPIDERMONKEY_INDEX_REGEXP (XXBYTE_INDEX_FAMILY_FIRST + 5)
#define XXBYTE_SPIDERMONKEY_INDEX_SCOPE (XXBYTE_INDEX_FAMILY_FIRST + 6)
#define XXBYTE_SPIDERMONKEY_INDEX_BIGINT (XXBYTE_INDEX_FAMILY_FIRST + 7)
#define XXBYTE_SPIDERMONKEY_INDEX_RESUME (XXBYTE_INDEX_FAMILY_FIRST + 8)

#define XXBYTE_SPIDERMONKEY_OPERAND_FLAG_IC 0x1000u

/* "SpiderMonkey 162"; NULL for an unsupported mode. */
XXBYTE_API const char *xxbyte_spidermonkey_mode_name(uint32_t mode);
/* Number of opcodes of the mode (the first invalid opcode), 0 if unsupported. */
XXBYTE_API uint32_t xxbyte_spidermonkey_opcode_count(uint32_t mode);
/* Name and total length in bytes of an opcode; NULL / 0 if invalid. */
XXBYTE_API const char *xxbyte_spidermonkey_opname(uint32_t mode, uint32_t opcode);
XXBYTE_API uint32_t xxbyte_spidermonkey_oplength(uint32_t mode, uint32_t opcode);
/* Opcode of a name (case-insensitive), -1 when unknown. */
XXBYTE_API int32_t xxbyte_spidermonkey_opcode_from_name(uint32_t mode, const char *name);
/* Text of a well-known atom (the engine's predefined names), NULL if out of range. */
XXBYTE_API const char *xxbyte_spidermonkey_well_known_atom(uint32_t mode, uint32_t index);

/*
 * Case index (0 .. high - low) of a TableSwitch: key = low + index, and
 * target = base + resume_offsets[first + index], base being the address of
 * the script's offset 0. resume_offsets is the script's resume-offset table
 * (the listing prints it). XXBYTE_STATUS_INVALID_ARGUMENT for another
 * instruction, an index past the table or an entry outside resume_offsets.
 */
XXBYTE_API xxbyte_status xxbyte_spidermonkey_switch_entry(const xxbyte_instruction *instruction, const uint32_t *resume_offsets, uint32_t resume_count,
                                                          uint64_t base, uint32_t index, int64_t *key, int64_t *target);

#ifdef __cplusplus
}
#endif

#endif
