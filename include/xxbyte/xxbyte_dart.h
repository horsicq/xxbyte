/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_DART_H
#define XXBYTE_XXBYTE_DART_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_DART
#error "the Dart bytecode decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Dart bytecode: the instructions of a "bytecode component", the file
 * dart2bytecode writes for Dart dynamic modules (magic "DBC" + format
 * version). Dart's other binary forms are out of scope here: AOT snapshots
 * (Flutter libapp.so) hold native machine code, which cdisasm decodes, and
 * kernel (.dill) files hold an AST, not instructions.
 *
 * Mode: the bytecode format version, XXBYTE_DART_MODE_DBC3 (3), what the
 * dart2bytecode of Dart SDK 3.14 writes; the only one supported. Other
 * format versions (earlier SDKs, the pre-2021 "kernel bytecode" of the
 * Dart VM) are XXBYTE_STATUS_UNSUPPORTED_MODE / _FORMAT.
 *
 * Instructions are byte aligned: one opcode byte, then the operand fields of
 * its format (KBC style):
 *   0       no operands                       1 byte
 *   A       A (u8)                            2 bytes
 *   D       D (u8; u32 when wide)             2 / 5 bytes
 *   X       X (s8; s32 when wide)             2 / 5 bytes
 *   T       T (s8; s24 when wide)             2 / 4 bytes
 *   A_E     A (u8), E (u8; u32 when wide)     3 / 6 bytes
 *   A_Y     A (u8), Y (s8; s32 when wide)     3 / 6 bytes
 *   D_F     D (u8; u32 when wide), F (u8)     3 / 6 bytes
 *   A_B_C   A, B, C (u8 each)                 4 bytes
 * An opcode with a wide form has its "_Wide" twin at opcode + 1 (Push =
 * 0x34, Push_Wide = 0x35). Multi-byte fields are little-endian. Unused
 * opcodes (22 slots between 0x22 and 0x83, and 0xb0-0xff) are
 * XXBYTE_STATUS_INVALID_INSTRUCTION.
 *
 * Text: the opcode name as dart2bytecode spells it (without the "k"
 * prefix, "PushConstant", "DirectCall_Wide"), a space and the operands
 * separated by ", ":
 *   num, spe   IMMEDIATE, unsigned decimal ("Entry 3", "MoveSpecial 0, r2")
 *   imm        IMMEDIATE, signed decimal (PushInt -1)
 *   lit        INDEX XXBYTE_INDEX_CONSTANT, "CP#<n>" (PushConstant CP#4)
 *   reg        REGISTER: "r<n>" for locals (n >= 0) and "FP[<n>]" for
 *              parameters below the frame (n < 0, "Push FP[-5]"); the E
 *              field of CheckFunctionTypeArgs is unsigned, the X and Y
 *              register fields signed
 *   tgt        BRANCH, the absolute target address in hex ("Jump 0x1c");
 *              the offset T counts from the jump's own first byte, and
 *              operand.extra holds it
 * spe operands carry XXBYTE_DART_OPERAND_FLAG_SPECIAL and the F (argument
 * count) of the D_F calls XXBYTE_DART_OPERAND_FLAG_ARGC. operand.extra is
 * the raw field for every operand.
 *
 *   02 01                Entry 1
 *   34 FB                Push FP[-5]
 *   5D 0C 00 00 (at 9)   JumpIfFalse_Wide 0x15
 *   64 00 01             DirectCall CP#0, 1
 *   27 2C 01 00 00       PushConstant_Wide CP#300
 *
 * Groups: Jump JUMP | STOP; the JumpIf* family and Suspend (its target is
 * the resume point) CONDITIONAL; the calls (DirectCall ... DynamicCall,
 * ExternalCall, FfiCall) CALL; ReturnTOS RETURN | STOP; Throw THROW | STOP;
 * Trap STOP.
 *
 * With a resolver, INDEX _CONSTANT and BRANCH operands are replaced by its
 * text.
 */
#define XXBYTE_DART_MODE_DBC3 3u
#define XXBYTE_DART_MODE_DEFAULT XXBYTE_DART_MODE_DBC3

/* The magic of a bytecode component, little-endian "3CBD" ('DBC3' read as
 * a 32-bit word). */
#define XXBYTE_DART_MAGIC UINT32_C(0x44424333)

#define XXBYTE_DART_OPERAND_FLAG_SPECIAL 0x1000u /* MoveSpecial A */
#define XXBYTE_DART_OPERAND_FLAG_ARGC 0x2000u    /* F of the D_F calls */

/* Instruction formats. */
typedef enum xxbyte_dart_format {
    XXBYTE_DART_FORMAT_0 = 0,
    XXBYTE_DART_FORMAT_A,
    XXBYTE_DART_FORMAT_D,
    XXBYTE_DART_FORMAT_X,
    XXBYTE_DART_FORMAT_T,
    XXBYTE_DART_FORMAT_A_E,
    XXBYTE_DART_FORMAT_A_Y,
    XXBYTE_DART_FORMAT_D_F,
    XXBYTE_DART_FORMAT_A_B_C
} xxbyte_dart_format;

/* Operand kinds (dart2bytecode's Operand). */
typedef enum xxbyte_dart_operand_kind {
    XXBYTE_DART_ARG_NONE = 0,
    XXBYTE_DART_ARG_NUM, /* unsigned immediate */
    XXBYTE_DART_ARG_IMM, /* signed immediate */
    XXBYTE_DART_ARG_LIT, /* constant-pool index */
    XXBYTE_DART_ARG_REG, /* frame register */
    XXBYTE_DART_ARG_TGT, /* jump target */
    XXBYTE_DART_ARG_SPE  /* special-variable index */
} xxbyte_dart_operand_kind;

typedef struct xxbyte_dart_opcode_info {
    const char *name;  /* "PushConstant", "PushConstant_Wide" */
    uint8_t opcode;
    uint8_t format;    /* xxbyte_dart_format */
    uint8_t wide;      /* 1 for a _Wide opcode */
    uint8_t has_wide;  /* 1 when the narrow opcode has a _Wide twin */
    uint8_t operand_count;
    uint8_t kinds[3];  /* xxbyte_dart_operand_kind */
    uint16_t group;    /* XXBYTE_GROUP_* */
    uint8_t size;      /* encoded size in bytes */
} xxbyte_dart_opcode_info;

/* The opcode's description, or NULL for an unused opcode or bad mode. */
XXBYTE_API const xxbyte_dart_opcode_info *xxbyte_dart_opcode(uint32_t mode, uint32_t opcode);
/* Look up by name, case-sensitive ("Push_Wide" finds the wide twin). */
XXBYTE_API const xxbyte_dart_opcode_info *xxbyte_dart_opcode_from_name(uint32_t mode, const char *name);

/* Mode name "dbc3"; NULL for an invalid mode. */
XXBYTE_API const char *xxbyte_dart_mode_name(uint32_t mode);
XXBYTE_API xxbyte_status xxbyte_dart_mode_from_name(const char *name, uint32_t *mode);

/*
 * Container listing. xxbyte_disasm_file(XXBYTE_FAMILY_DART, ...) lists a
 * bytecode component (format 3; XXBYTE_MODE_AUTO or XXBYTE_DART_MODE_DBC3):
 * the header and section table, the string table, the object table (every
 * entry rendered: libraries, classes, members, closures, names, constant
 * objects, types, type-argument vectors, argument descriptors, scripts),
 * then every code object of the code section with its flags, parameter
 * flags, closure declarations, constant pool (one entry per line, with the
 * reserved slots that calls and fields take), instructions (pc offsets
 * from the start of the bytecode; constant-pool operands annotated with the
 * entry), exception table, link offsets and nullable fields, and its
 * closures' code in the same form. Last comes the size breakdown in exactly
 * the form dart2bytecode prints for --bytecode-options=show-bytecode-size-stat
 * ("Bytecode size statistics:"), computed from the file: the
 * differential test compares it with dart2bytecode's own output.
 * Components of another format version are XXBYTE_STATUS_UNSUPPORTED_FORMAT;
 * the library, class and member declaration sections and the
 * source-position, line-start, local-variable, coverage and annotation
 * sections are shown by size only. A damaged component is listed as far as
 * it reads, with a note, and the call returns
 * XXBYTE_STATUS_INVALID_INSTRUCTION (XXBYTE_STATUS_TRUNCATED when the
 * header or a section runs past the end of the data).
 */

#ifdef __cplusplus
}
#endif

#endif
