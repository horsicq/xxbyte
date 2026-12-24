/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_MOVE_H
#define XXBYTE_XXBYTE_MOVE_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_MOVE
#error "the Move bytecode decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Move bytecode: the binary format of compiled Move modules and scripts
 * (CompiledModule / CompiledScript, magic A1 1C EB 0B), binary format
 * versions 1 to 5, as the Diem/Move "move-binary-format" crate reads them
 * (published on crates.io as mv-binary-format 0.3.2, Apache-2.0; its
 * deserializer, bounds checker and Debug output were used as the reference
 * and as the test oracle, see tools/move/README.md).
 *
 * Variants. Up to version 5 the format is the same for every chain built on
 * Move; the only knob is the width of an account address in the address
 * identifier pool: 16 bytes (Diem, the core Move default), 20 bytes, or 32
 * bytes (Aptos and Sui). The Aptos and Sui formats diverge only after
 * version 5 (Aptos v6/v7 add u16/u32/u256, enum types, closures and more;
 * Sui forked its own versions); those are not covered: a file with version
 * 0 or > 5 is UNKNOWN_VERSION, as the crate reports it.
 *
 * Modes (an 8-bit value, so it is also the xxasm processor mode):
 *   bits 0..3  binary version 1..5; instruction decoding rejects the vector
 *              opcodes 0x40..0x47 before version 4
 *   bits 4..5  address width: 0 = 32 bytes, XXBYTE_MOVE_MODE_ADDR16,
 *              XXBYTE_MOVE_MODE_ADDR20
 *   bits 6..7  container: 0 = a module, or else a script (the module is
 *              tried first); XXBYTE_MOVE_MODE_MODULE or
 *              XXBYTE_MOVE_MODE_SCRIPT (not both) force one
 * XXBYTE_MOVE_MODE_DEFAULT is version 5, 32-byte addresses, either
 * container. The address width and container bits matter only to
 * xxbyte_disasm_file; the version a file is read with is always the one in
 * its header (the mode's version bits are checked, then ignored there).
 *
 * Instructions. One bytecode per decode: the opcode byte, then its operand
 * as the deserializer reads it: a ULEB128 index (canonical: no redundant
 * trailing zero groups; at most 65535, locals at most 255), the raw byte of
 * LdU8, 8 or 16 little-endian bytes of LdU64 / LdU128, and for VecPack and
 * VecUnpack a signature index followed by a little-endian u64 count.
 * Malformed operands and unknown opcodes are XXBYTE_STATUS_INVALID_INSTRUCTION,
 * a missing byte XXBYTE_STATUS_TRUNCATED.
 *
 * Text: exactly the crate's Debug form of Bytecode, which prints some
 * indices bare and wraps others in their index type:
 *
 *     LdU8(5)  LdU128(340282366920938463463374607431768211455)  BrTrue(3)
 *     Call(1)  Pack(0)  CopyLoc(2)  VecPack(2, 3)  LdConst(0)
 *     MutBorrowField(FieldHandleIndex(3))  MoveTo(StructDefinitionIndex(1))
 *     ImmBorrowGlobalGeneric(StructDefInstantiationIndex(0))
 *
 * Operands. Branch targets (BrTrue, BrFalse, Branch) are instruction
 * numbers inside the code unit, not byte offsets: they are INDEX operands of
 * kind XXBYTE_MOVE_INDEX_CODE_OFFSET (group CONDITIONAL or JUMP). Other
 * indices are INDEX operands of the kinds below, XXBYTE_INDEX_CONSTANT and
 * XXBYTE_INDEX_LOCAL. LdU8/LdU64 are IMMEDIATE; LdU128 is an IMMEDIATE of
 * size 16 with the low 64 bits in value and the high 64 bits in extra; the
 * VecPack/VecUnpack count is an IMMEDIATE of size 8 after the signature
 * index. A resolver may replace an index text (the part inside the outer
 * parentheses, "FieldHandleIndex(3)" or "1").
 * Groups: Call/CallGeneric CALL, Ret RETURN, Abort THROW, Branch JUMP,
 * BrTrue/BrFalse CONDITIONAL.
 *
 * Containers (xxbyte_disasm_file): a whole module or script, deserialized
 * and bounds checked as CompiledModule::deserialize / CompiledScript::
 * deserialize do (the same checks in the same order, so a file that the
 * crate rejects is rejected with the same StatusCode). The listing prints
 * every table as "name[i]: <Debug of the entry>", then function
 * definitions and their code as "    i: <bytecode>":
 *
 *     ; move module, version 5
 *     self_module_handle_idx: ModuleHandleIndex(0)
 *     module_handles[0]: ModuleHandle { address: AddressIdentifierIndex(0), name: IdentifierIndex(0) }
 *     ...
 *     function_defs[0]: function: FunctionHandleIndex(0), visibility: Public, is_entry: false, acquires_global_resources: [], locals: SignatureIndex(0), 2 instructions
 *         0: LdU8(1)
 *         1: Ret
 *
 * Tables appear in the order module_handles, struct_handles,
 * function_handles, field_handles, friend_decls, struct_def_instantiations,
 * function_instantiations, field_instantiations, signatures, identifiers,
 * address_identifiers, constant_pool, metadata, struct_defs, function_defs
 * (a script: module, struct and function handles, function_instantiations,
 * signatures, identifiers, address_identifiers, constant_pool, metadata,
 * then type_parameters, parameters and "code: locals: ..."). A native
 * function ends with "native". A file the crate rejects lists as
 * "; error: STATUS" (MALFORMED, BAD_MAGIC, UNKNOWN_VERSION,
 * INDEX_OUT_OF_BOUNDS, ...) and returns XXBYTE_STATUS_INVALID_INSTRUCTION
 * (XXBYTE_STATUS_UNSUPPORTED_FORMAT for UNKNOWN_VERSION). With
 * XXBYTE_MODE_AUTO or no container bit, a file that is not a valid module
 * is read as a script; when neither reads, the module's status is printed.
 * The listing flags (no address, no bytes, uppercase) do not apply.
 */

#define XXBYTE_MOVE_MODE_VERSION_MASK 0x0Fu
#define XXBYTE_MOVE_MODE_ADDR16 0x10u
#define XXBYTE_MOVE_MODE_ADDR20 0x20u
#define XXBYTE_MOVE_MODE_ADDR_MASK 0x30u
#define XXBYTE_MOVE_MODE_MODULE 0x40u
#define XXBYTE_MOVE_MODE_SCRIPT 0x80u
#define XXBYTE_MOVE_MODE_KIND_MASK 0xC0u
#define XXBYTE_MOVE_MODE_V1 1u
#define XXBYTE_MOVE_MODE_V2 2u
#define XXBYTE_MOVE_MODE_V3 3u
#define XXBYTE_MOVE_MODE_V4 4u
#define XXBYTE_MOVE_MODE_V5 5u
#define XXBYTE_MOVE_MODE_DEFAULT XXBYTE_MOVE_MODE_V5
#define XXBYTE_MOVE_VERSION_MAX 5u

/* Opcodes 0x01 .. 0x47; instruction ids are the opcode byte. */
#define XXBYTE_MOVE_OPCODE_FIRST 0x01u
#define XXBYTE_MOVE_OPCODE_LAST 0x47u
#define XXBYTE_MOVE_OPCODE_COUNT 71u

/* Index kinds (xxbyte_index_kind values) of Move operands. */
#define XXBYTE_MOVE_INDEX_CODE_OFFSET (XXBYTE_INDEX_FAMILY_FIRST + 0)
#define XXBYTE_MOVE_INDEX_FIELD_HANDLE (XXBYTE_INDEX_FAMILY_FIRST + 1)
#define XXBYTE_MOVE_INDEX_FIELD_INST (XXBYTE_INDEX_FAMILY_FIRST + 2)
#define XXBYTE_MOVE_INDEX_FUNCTION_HANDLE (XXBYTE_INDEX_FAMILY_FIRST + 3)
#define XXBYTE_MOVE_INDEX_FUNCTION_INST (XXBYTE_INDEX_FAMILY_FIRST + 4)
#define XXBYTE_MOVE_INDEX_STRUCT_DEF (XXBYTE_INDEX_FAMILY_FIRST + 5)
#define XXBYTE_MOVE_INDEX_STRUCT_DEF_INST (XXBYTE_INDEX_FAMILY_FIRST + 6)
#define XXBYTE_MOVE_INDEX_SIGNATURE (XXBYTE_INDEX_FAMILY_FIRST + 7)

/* Operand shapes (xxbyte_move_opcode_shape). */
#define XXBYTE_MOVE_SHAPE_NONE 0u
#define XXBYTE_MOVE_SHAPE_U8 1u        /* one raw byte */
#define XXBYTE_MOVE_SHAPE_U64 2u       /* 8 bytes LE */
#define XXBYTE_MOVE_SHAPE_U128 3u      /* 16 bytes LE */
#define XXBYTE_MOVE_SHAPE_INDEX 4u     /* ULEB128 0..65535 */
#define XXBYTE_MOVE_SHAPE_LOCAL 5u     /* ULEB128 0..255 */
#define XXBYTE_MOVE_SHAPE_SIG_COUNT 6u /* ULEB128 signature index, 8 bytes LE count */

/* The Debug name of an opcode ("LdU8"), or NULL. */
XXBYTE_API const char *xxbyte_move_opcode_name(uint32_t opcode);
/* Operand shape of an opcode (XXBYTE_MOVE_SHAPE_*), 0 for unknown ones. */
XXBYTE_API uint32_t xxbyte_move_opcode_shape(uint32_t opcode);
/* The index type a valid opcode's index prints inside, such as
 * "FieldHandleIndex", or NULL when the index prints bare. */
XXBYTE_API const char *xxbyte_move_opcode_wrapper(uint32_t opcode);
/* The first binary version that has the opcode (4 for the vector
 * operations, else 1), 0 for unknown ones. */
XXBYTE_API uint32_t xxbyte_move_opcode_version(uint32_t opcode);

/* "v5", "v5-addr16", "v3-addr20-script", ... or NULL for an invalid mode. */
XXBYTE_API const char *xxbyte_move_mode_name(uint32_t mode, char *buffer, size_t buffer_size);
/* Parses "move", "v1".."v5", optionally followed by "-addr16", "-addr20",
 * "-addr32" and "-module" or "-script" (case-insensitive; "aptos", "sui"
 * are v5 with 32-byte addresses, "diem" v5 with 16-byte addresses). */
XXBYTE_API xxbyte_status xxbyte_move_mode_from_name(const char *name, uint32_t *mode);

/*
 * Deserializes and bounds checks a whole module or script (as
 * xxbyte_disasm_file reads it) without listing it. mode selects the address
 * width and container as for xxbyte_disasm_file (XXBYTE_MODE_AUTO allowed).
 * On return *status_name (when not NULL) is "OK" or the crate's StatusCode
 * name, *version the header version (0 when unread) and *is_script 1 for
 * a script. Returns XXBYTE_STATUS_OK for a valid file.
 */
XXBYTE_API xxbyte_status xxbyte_move_check_file(uint32_t mode, const uint8_t *data, size_t size, const char **status_name, uint32_t *version, int *is_script);

#ifdef __cplusplus
}
#endif

#endif
