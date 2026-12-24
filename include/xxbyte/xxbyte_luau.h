/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_LUAU_H
#define XXBYTE_XXBYTE_LUAU_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_LUAU
#error "the Luau bytecode decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Luau (Roblox) bytecode: the serialized chunks of luau-compile --binary
 * and luau_compile (Common/include/Luau/Bytecode.h of the Luau sources,
 * MIT; read for facts only).
 *
 * Mode: the bytecode version, XXBYTE_LUAU_MODE(3) to XXBYTE_LUAU_MODE(14)
 * and XXBYTE_LUAU_MODE(100) (LBC_VERSION_CLASSES, the experimental class
 * bytecode). The default is 14, what Luau 0.751 emits. The mode decides
 * which opcodes exist:
 *   3     the base set (FORGPREP, JUMPXEQK*, the FASTCALL family ...)
 *   4     + IDIV, IDIVK            5   + SUBRK, DIVRK
 *   6     + FASTCALL3              9   + GETUDATAKS, SETUDATAKS, NAMECALLUDATA
 *   10    + NEWCLASSMEMBER         11  + CALLFB, CMPPROTO
 *   14    + FASTPCALL              100 + NEWCLASS, CONSTRUCT, FINCONSTRUCT,
 *                                        GETPRIVATEFIELD, SETPRIVATEFIELD
 * Versions 7, 8, 12 and 13 changed only the container (constant kinds, the
 * proto size prefix, the cost field). Versions 1 and 2 (Luau before 0.544)
 * are not supported. The type-information version (1 to 3) is a property of
 * the chunk, read by xxbyte_disasm_file.
 *
 * Instructions are 32-bit little-endian words: the opcode in the low byte,
 * then A, B, C bytes, or A and the signed 16-bit D, or the signed 24-bit E.
 * Some opcodes take one AUX word after the header; an instruction is 4 or 8
 * bytes and size includes the AUX word (XXBYTE_STATUS_TRUNCATED when it is
 * missing). The code unit is 4 bytes. Opcodes the mode lacks and opcodes
 * 95-255 are XXBYTE_STATUS_INVALID_INSTRUCTION, and so are a few field
 * values that the VM does not define and luau-compile --text cannot show:
 * CAPTURE with A > 2, FASTPCALL with A > 1, NEWCLASSMEMBER with B > 1 and
 * NEWTABLE with B > 32.
 *
 * Addresses: pass the byte offset of the instruction in its function's code
 * (pc * 4). BRANCH operands hold absolute byte targets: address + 4 * (1 +
 * D) for the D jumps, address + 4 * (1 + E) for JUMPX, address + 4 * (2 + C)
 * for the FASTCALL family (FASTCALL..FASTCALL3, FASTPCALL, FINCONSTRUCT)
 * and an IMPLICIT target address + 4 * (1 + C) for LOADB with C != 0.
 *
 * Text follows luau-compile --text (BytecodeBuilder::dumpInstruction):
 * upper-case mnemonics, registers R<n>, upvalues U<n>, constants K<n>,
 * child protos P<n>, counts as luau prints them (CALL R0 1 -1: B - 1 and
 * C - 1; GETTABLEN R0 R1 3: C + 1; NEWTABLE R0 4 0: the hash size 1 << (B -
 * 1)). The differences, all so that the text of one instruction reads back
 * to the same words (xxasm, processor luau):
 *   - branches print as the absolute byte target ("JUMP 0x14"); luau prints
 *     L<n> labels, which xxbyte_disasm_file prints too (through a resolver
 *     that names BRANCH operands);
 *   - the "[...]" constant annotation needs the constant table: without one
 *     it is left out, except where the instruction has nothing else to show
 *     the constant by: GETIMPORT prints its AUX import path as constant
 *     indices, "GETIMPORT R2 1 [K0]" or "[K8.K9]", and a public
 *     NEWCLASSMEMBER its AUX constant, "[public] [K5]";
 *   - fields luau-compile does not print but the VM reads are added as
 *     "name=value" at the end when they are not the default: slot=N, the
 *     predicted hash slot C of GETGLOBAL, SETGLOBAL, GETTABLEKS, SETTABLEKS,
 *     NAMECALL, GETUDATAKS, SETUDATAKS and NAMECALLUDATA (printed when it is
 *     not 0 or, with an annotation, when it is not the low byte of
 *     xxbyte_luau_string_hash of the annotated string, as the compiler
 *     emits it); args=N, the B of FASTPCALL (printed when not 0); hits=N, the
 *     E of COVERAGE (printed when not 0);
 *   - PREPVARARGS, which luau does not list, prints "PREPVARARGS <A>";
 *     NATIVECALL prints "NATIVECALL".
 * Fields an opcode does not use are ignored and not printed (xxasm writes
 * them as zero): for example the B and C of LOADNIL, the bits of a
 * JUMPXEQKN AUX between the constant index and the NOT flag, the import ids
 * past the count of a GETIMPORT AUX and the runtime cache in the high half
 * of a GETUDATAKS AUX.
 *
 *   02 00 00 00                      LOADNIL R0
 *   04 01 FF FF                      LOADN R1 -1
 *   0F 04 00 9C 00 00 00 00          GETTABLEKS R4 R0 K0 slot=156
 *   17 00 02 00 (address 0)          JUMP 0xc
 *   4F 00 02 00 03 00 00 80          JUMPXEQKN R0 K3 0xc NOT
 *   0C 02 01 00 00 00 00 40          GETIMPORT R2 1 [K0]
 *
 * With a resolver, BRANCH operands are replaced by its text, and for the
 * INDEX XXBYTE_INDEX_CONSTANT operand (and the XXBYTE_LUAU_OPERAND_FLAG_IMPORT
 * operand of GETIMPORT) its text becomes the annotation, " [text]" at the
 * end of the line (after the K operand for SUBRK and DIVRK), as luau prints
 * dumpConstant there.
 *
 * Operands, in printed order: REGISTER (R fields, and AUX registers with
 * XXBYTE_LUAU_OPERAND_FLAG_AUX), INDEX _UPVALUE, INDEX _CONSTANT, INDEX
 * _FUNCTION (NEWCLOSURE D), IMMEDIATE (counts, sizes, builtin ids, flags;
 * signed fields carry XXBYTE_OPERAND_FLAG_SIGNED) and BRANCH. The slot,
 * args and hits fields are IMMEDIATE operands with
 * XXBYTE_LUAU_OPERAND_FLAG_EXTRA. operand.extra is the raw field value.
 *
 * Groups: JUMP, JUMPBACK, JUMPX, FORGPREP, FORGPREP_NEXT, FORGPREP_INEXT and
 * LOADB with C != 0: JUMP|STOP; JUMPIF*, JUMPXEQK*, FORNPREP, FORNLOOP,
 * FORGLOOP, CMPPROTO and FINCONSTRUCT: CONDITIONAL; the FASTCALL family:
 * CALL|CONDITIONAL; CALL, CALLFB: CALL; RETURN: RETURN|STOP.
 *
 * Containers (xxbyte_disasm_file, xxbyte_cli -f luau -F): a whole chunk as
 * luau-compile --binary writes it, versions 3 to 14 and 100, type
 * versions 1 to 3. With XXBYTE_LISTING_NO_ADDRESS | XXBYTE_LISTING_NO_BYTES
 * each function lists as luau-compile --text --dump-constants -g2 prints it,
 * without the source lines and REMARK lines (which need the source):
 * "Function <n> (<name>):", the locals, the types, the constants
 * (detailed: table shapes with their hash slots, closures, imports,
 * vectors, class shapes) and feedback slots, then the code with L<n>
 * labels and "[...]" annotations. PREPVARARGS is listed ("PREPVARARGS
 * <A>", which luau leaves out), and FASTPCALL shows args=N. Lines that
 * luau does not print start with "; ": the chunk header, the string table,
 * the userdata type names and, per function, its header fields, child
 * protos, upvalue names and cost. The address column is pc * 4.
 * XXBYTE_MODE_AUTO takes the version from the chunk; another mode
 * overrides the chunk's version for decoding the code.
 */
#define XXBYTE_LUAU_MODE(version) ((uint32_t)(version))
#define XXBYTE_LUAU_MODE_MIN 3u
#define XXBYTE_LUAU_MODE_MAX 14u
#define XXBYTE_LUAU_MODE_CLASSES 100u
#define XXBYTE_LUAU_MODE_DEFAULT 14u

/* Family operand flags. */
#define XXBYTE_LUAU_OPERAND_FLAG_AUX 0x1000u    /* field of the AUX word */
#define XXBYTE_LUAU_OPERAND_FLAG_EXTRA 0x2000u  /* slot=, args=, hits= */
#define XXBYTE_LUAU_OPERAND_FLAG_IMPORT 0x4000u /* GETIMPORT import path */

/* Opcodes (LuauOpcode). */
enum {
    XXBYTE_LUAU_OP_NOP = 0,
    XXBYTE_LUAU_OP_BREAK,
    XXBYTE_LUAU_OP_LOADNIL,
    XXBYTE_LUAU_OP_LOADB,
    XXBYTE_LUAU_OP_LOADN,
    XXBYTE_LUAU_OP_LOADK,
    XXBYTE_LUAU_OP_MOVE,
    XXBYTE_LUAU_OP_GETGLOBAL,
    XXBYTE_LUAU_OP_SETGLOBAL,
    XXBYTE_LUAU_OP_GETUPVAL,
    XXBYTE_LUAU_OP_SETUPVAL,
    XXBYTE_LUAU_OP_CLOSEUPVALS,
    XXBYTE_LUAU_OP_GETIMPORT,
    XXBYTE_LUAU_OP_GETTABLE,
    XXBYTE_LUAU_OP_SETTABLE,
    XXBYTE_LUAU_OP_GETTABLEKS,
    XXBYTE_LUAU_OP_SETTABLEKS,
    XXBYTE_LUAU_OP_GETTABLEN,
    XXBYTE_LUAU_OP_SETTABLEN,
    XXBYTE_LUAU_OP_NEWCLOSURE,
    XXBYTE_LUAU_OP_NAMECALL,
    XXBYTE_LUAU_OP_CALL,
    XXBYTE_LUAU_OP_RETURN,
    XXBYTE_LUAU_OP_JUMP,
    XXBYTE_LUAU_OP_JUMPBACK,
    XXBYTE_LUAU_OP_JUMPIF,
    XXBYTE_LUAU_OP_JUMPIFNOT,
    XXBYTE_LUAU_OP_JUMPIFEQ,
    XXBYTE_LUAU_OP_JUMPIFLE,
    XXBYTE_LUAU_OP_JUMPIFLT,
    XXBYTE_LUAU_OP_JUMPIFNOTEQ,
    XXBYTE_LUAU_OP_JUMPIFNOTLE,
    XXBYTE_LUAU_OP_JUMPIFNOTLT,
    XXBYTE_LUAU_OP_ADD,
    XXBYTE_LUAU_OP_SUB,
    XXBYTE_LUAU_OP_MUL,
    XXBYTE_LUAU_OP_DIV,
    XXBYTE_LUAU_OP_MOD,
    XXBYTE_LUAU_OP_POW,
    XXBYTE_LUAU_OP_ADDK,
    XXBYTE_LUAU_OP_SUBK,
    XXBYTE_LUAU_OP_MULK,
    XXBYTE_LUAU_OP_DIVK,
    XXBYTE_LUAU_OP_MODK,
    XXBYTE_LUAU_OP_POWK,
    XXBYTE_LUAU_OP_AND,
    XXBYTE_LUAU_OP_OR,
    XXBYTE_LUAU_OP_ANDK,
    XXBYTE_LUAU_OP_ORK,
    XXBYTE_LUAU_OP_CONCAT,
    XXBYTE_LUAU_OP_NOT,
    XXBYTE_LUAU_OP_MINUS,
    XXBYTE_LUAU_OP_LENGTH,
    XXBYTE_LUAU_OP_NEWTABLE,
    XXBYTE_LUAU_OP_DUPTABLE,
    XXBYTE_LUAU_OP_SETLIST,
    XXBYTE_LUAU_OP_FORNPREP,
    XXBYTE_LUAU_OP_FORNLOOP,
    XXBYTE_LUAU_OP_FORGLOOP,
    XXBYTE_LUAU_OP_FORGPREP_INEXT,
    XXBYTE_LUAU_OP_FASTCALL3,
    XXBYTE_LUAU_OP_FORGPREP_NEXT,
    XXBYTE_LUAU_OP_NATIVECALL,
    XXBYTE_LUAU_OP_GETVARARGS,
    XXBYTE_LUAU_OP_DUPCLOSURE,
    XXBYTE_LUAU_OP_PREPVARARGS,
    XXBYTE_LUAU_OP_LOADKX,
    XXBYTE_LUAU_OP_JUMPX,
    XXBYTE_LUAU_OP_FASTCALL,
    XXBYTE_LUAU_OP_COVERAGE,
    XXBYTE_LUAU_OP_CAPTURE,
    XXBYTE_LUAU_OP_SUBRK,
    XXBYTE_LUAU_OP_DIVRK,
    XXBYTE_LUAU_OP_FASTCALL1,
    XXBYTE_LUAU_OP_FASTCALL2,
    XXBYTE_LUAU_OP_FASTCALL2K,
    XXBYTE_LUAU_OP_FORGPREP,
    XXBYTE_LUAU_OP_JUMPXEQKNIL,
    XXBYTE_LUAU_OP_JUMPXEQKB,
    XXBYTE_LUAU_OP_JUMPXEQKN,
    XXBYTE_LUAU_OP_JUMPXEQKS,
    XXBYTE_LUAU_OP_IDIV,
    XXBYTE_LUAU_OP_IDIVK,
    XXBYTE_LUAU_OP_GETUDATAKS,
    XXBYTE_LUAU_OP_SETUDATAKS,
    XXBYTE_LUAU_OP_NAMECALLUDATA,
    XXBYTE_LUAU_OP_NEWCLASSMEMBER,
    XXBYTE_LUAU_OP_CALLFB,
    XXBYTE_LUAU_OP_CMPPROTO,
    XXBYTE_LUAU_OP_FASTPCALL,
    XXBYTE_LUAU_OP_NEWCLASS,
    XXBYTE_LUAU_OP_CONSTRUCT,
    XXBYTE_LUAU_OP_FINCONSTRUCT,
    XXBYTE_LUAU_OP_GETPRIVATEFIELD,
    XXBYTE_LUAU_OP_SETPRIVATEFIELD,
    XXBYTE_LUAU_OP_COUNT
};

/*
 * One opcode, for assemblers. syntax lists the printed items in order, one
 * character each (spaces separate them in the text):
 *   a b c      R<n>: the A, B or C byte
 *   x          R<n>: the whole AUX word (printed as a signed 32-bit number)
 *   y z        R<n>: AUX bits 0-7, AUX bits 8-15 (FASTCALL3)
 *   u v        U<n>: B, C
 *   k K j      K<n>: D (signed), C, B; j is annotated in place (SUBRK)
 *   q Q w      K<n>: the AUX word (signed), AUX bits 0-23, AUX bits 0-15
 *   p          P<n>: D
 *   g          <D> then the import path of the AUX word (GETIMPORT)
 *   A B D      the A byte, the B byte, D (signed)
 *   1 2 3      B - 1, C - 1, C + 1
 *   n          the NEWTABLE hash size, 0 or 1 << (B - 1)
 *   N          the AUX word (signed)
 *   s          [<AUX>] (signed; SETLIST, CALLFB)
 *   L          the branch target
 *   l          +<C> when C != 0 (LOADB)
 *   f          <AUX bits 0-7>, then " [inext]" when AUX bit 31 is set
 *   o          <AUX bit 0> (JUMPXEQKB)
 *   !          " NOT" when AUX bit 31 is set
 *   h          #<AUX> (CMPPROTO, signed)
 *   T          VAL R<B>, REF R<B> or UPVAL U<B> for A = 0, 1, 2 (CAPTURE)
 *   F          pcall or xpcall for A = 0, 1 (FASTPCALL)
 *   @ # H      slot=<C>, args=<B>, hits=<E> extras (see above)
 *   M X Z G S  NEWCLASSMEMBER, NEWCLASS, CONSTRUCT, GETPRIVATEFIELD and
 *              SETPRIVATEFIELD tails (see the Luau text above)
 * annotated is nonzero when luau prints a constant annotation for the
 * opcode. word_mask and aux_mask are the bits the opcode uses (xxasm writes
 * the others as zero); a GETIMPORT AUX uses the import ids up to its
 * count.
 */
typedef struct xxbyte_luau_opcode_info {
    const char *name;
    const char *syntax;
    uint32_t opcode;
    uint32_t words;       /* 1, or 2 with AUX */
    uint32_t min_version; /* 3 .. 14, or 100 */
    uint32_t word_mask;
    uint32_t aux_mask;
    int annotated;
} xxbyte_luau_opcode_info;

/* Nonzero when opcode exists in mode; fills *info (may be NULL). */
XXBYTE_API int xxbyte_luau_opcode_info_get(uint32_t mode, uint32_t opcode, xxbyte_luau_opcode_info *info);
/* The opcode named name (case-insensitive) in mode, or -1. */
XXBYTE_API int32_t xxbyte_luau_opcode_from_name(uint32_t mode, const char *name);

/* BytecodeBuilder::getStringHash: the Lua 5.1 string hash the compiler's
 * slot predictions use (its low byte is the slot field). */
XXBYTE_API uint32_t xxbyte_luau_string_hash(const uint8_t *data, size_t size);

/*
 * The string of an annotation as luau prints a string constant
 * ("'text'", with \xNN for bytes below 0x20 when the string has any):
 * writes up to capacity bytes to out and sets *size. Returns 0 when text is
 * not a complete quoted string (not quoted, or cut at 32 characters with
 * "..."), 1 otherwise. Used to recompute slot hints.
 */
XXBYTE_API int xxbyte_luau_annotation_string(const char *text, size_t length, uint8_t *out, size_t capacity, size_t *size);

#ifdef __cplusplus
}
#endif

#endif
