/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_LINGO_H
#define XXBYTE_XXBYTE_LINGO_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_LINGO
#error "the Director Lingo bytecode decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Macromedia/Adobe Director Lingo bytecode: the compiled handlers of the
 * Lscr script chunks of Director 4 to 12 movies and casts. One decoded
 * instruction is one bytecode. An opcode byte below 0x40 has no operand;
 * from 0x40 the instruction is 0x40 + (byte % 0x40) with an operand of 1
 * (0x40-0x7F), 2 (0x80-0xBF) or 4 (0xC0-0xFF) bytes, big-endian in every
 * file. The operand is read as ProjectorRays reads it: 4 bytes signed; 2
 * bytes signed for pushint8 and pushint16, unsigned otherwise; 1 byte
 * signed for pushint8, unsigned otherwise.
 *
 * Modes are Director versions in the style of Lingo's "the fileVersion":
 * 200 300 310 400 404 500 600 700 800 850 1000 1100 1150 1200 (default).
 * The bytecode itself is the same in all of them; the version selects the
 * script chunk layout (and the variable slot size) in file listings.
 *
 * opcode is the raw byte; id is 0x100 + the 0x40-based opcode
 * (XXBYTE_LINGO_ID). Mnemonics are ProjectorRays' names ("pushint8",
 * "jmpifz", "extcall"); the bytes with no known meaning decode as
 * "unkXX" (XX the 0x40-based opcode in hex, "unk3F", "unk47"), sized like
 * the others - Director never writes them, but ProjectorRays reads them so.
 *
 * Operands (one at most; operand.size is the encoded width, operand.extra
 * the encoded width as well, which is 4 for a FLOAT's size):
 *   jmp, jmpifz      BRANCH: address + operand
 *   endrepeat        BRANCH: address - operand (a loop's start)
 *   pushfloat32      FLOAT, the operand's 32 bits as an IEEE single
 *   pushcons         INDEX XXBYTE_INDEX_CONSTANT (literal number times
 *                    the slot size: 6 before Director 5, 8 before 8.5, 1)
 *   getparam setparam  INDEX XXBYTE_INDEX_ARGUMENT (slot times slot size)
 *   getlocal setlocal  INDEX XXBYTE_INDEX_LOCAL (slot times slot size)
 *   localcall        INDEX XXBYTE_INDEX_FUNCTION (the script's handler)
 *   pushsymb pushvarref getglobal getglobal2 setglobal setglobal2 getprop
 *   setprop extcall tellcall getmovieprop setmovieprop getobjprop
 *   setobjprop thebuiltin objcall getchainedprop gettoplevelprop newobj
 *                    INDEX XXBYTE_LINGO_INDEX_NAME (the Lnam name table)
 *   the others       IMMEDIATE (argument counts, stack slots, property
 *                    and variable types); XXBYTE_OPERAND_FLAG_SIGNED for
 *                    the signed reads above
 * Groups: ret and retfactory RETURN | STOP; jmp and endrepeat JUMP | STOP;
 * jmpifz CONDITIONAL; localcall, extcall, objcall, objcallv4 and tellcall
 * CALL.
 *
 * Text. The default is ProjectorRays' bytecode listing: "pushint8 5",
 * "jmpifz [ 12]" (targets as "[%3d]" of their 32-bit position),
 * "pushfloat32 0.5" (the fewest fixed-point decimals that read back as
 * the same double, "1000.0"; "nan", "-inf"), "unk40" (that one byte's
 * operand is not shown). Different encodings can print the same.
 * XXBYTE_FORMAT_EXACT makes the text lossless, for xxasm:
 *   - an operand encoded in another width than the assembler's choice
 *     (XXBYTE_LINGO_DEFAULT_WIDTH) puts the width after the mnemonic,
 *     "pushint8.2 5", "jmpifz.4 [ 12]", "pushfloat32.1 1.4e-44";
 *   - unk40 shows its operand;
 *   - branch targets are not wrapped to 32 bits;
 *   - a float that no fixed-point text reads back as (tiny magnitudes,
 *     NaNs other than the quiet ones) prints as the shortest exponent
 *     form ("1e-30") or, for a NaN, its bits ("0x7FA00001").
 * The resolver is called for INDEX and BRANCH operands.
 */
#define XXBYTE_LINGO_MODE_DEFAULT 1200u

#define XXBYTE_LINGO_INDEX_NAME (XXBYTE_INDEX_FAMILY_FIRST + 0)

/* id of a 0x40-based opcode. */
#define XXBYTE_LINGO_ID(op) (0x100u + (uint32_t)(op))

/* The 0x40-based opcodes. */
enum {
    XXBYTE_LINGO_RET = 0x01,
    XXBYTE_LINGO_RETFACTORY = 0x02,
    XXBYTE_LINGO_PUSHZERO = 0x03,
    XXBYTE_LINGO_MUL = 0x04,
    XXBYTE_LINGO_ADD = 0x05,
    XXBYTE_LINGO_SUB = 0x06,
    XXBYTE_LINGO_DIV = 0x07,
    XXBYTE_LINGO_MOD = 0x08,
    XXBYTE_LINGO_INV = 0x09,
    XXBYTE_LINGO_JOINSTR = 0x0A,
    XXBYTE_LINGO_JOINPADSTR = 0x0B,
    XXBYTE_LINGO_LT = 0x0C,
    XXBYTE_LINGO_LTEQ = 0x0D,
    XXBYTE_LINGO_NTEQ = 0x0E,
    XXBYTE_LINGO_EQ = 0x0F,
    XXBYTE_LINGO_GT = 0x10,
    XXBYTE_LINGO_GTEQ = 0x11,
    XXBYTE_LINGO_AND = 0x12,
    XXBYTE_LINGO_OR = 0x13,
    XXBYTE_LINGO_NOT = 0x14,
    XXBYTE_LINGO_CONTAINSSTR = 0x15,
    XXBYTE_LINGO_CONTAINS0STR = 0x16,
    XXBYTE_LINGO_GETCHUNK = 0x17,
    XXBYTE_LINGO_HILITECHUNK = 0x18,
    XXBYTE_LINGO_ONTOSPR = 0x19,
    XXBYTE_LINGO_INTOSPR = 0x1A,
    XXBYTE_LINGO_GETFIELD = 0x1B,
    XXBYTE_LINGO_STARTTELL = 0x1C,
    XXBYTE_LINGO_ENDTELL = 0x1D,
    XXBYTE_LINGO_PUSHLIST = 0x1E,
    XXBYTE_LINGO_PUSHPROPLIST = 0x1F,
    XXBYTE_LINGO_SWAP = 0x21,
    XXBYTE_LINGO_PUSHINT8 = 0x41,
    XXBYTE_LINGO_PUSHARGLISTNORET = 0x42,
    XXBYTE_LINGO_PUSHARGLIST = 0x43,
    XXBYTE_LINGO_PUSHCONS = 0x44,
    XXBYTE_LINGO_PUSHSYMB = 0x45,
    XXBYTE_LINGO_PUSHVARREF = 0x46,
    XXBYTE_LINGO_GETGLOBAL2 = 0x48,
    XXBYTE_LINGO_GETGLOBAL = 0x49,
    XXBYTE_LINGO_GETPROP = 0x4A,
    XXBYTE_LINGO_GETPARAM = 0x4B,
    XXBYTE_LINGO_GETLOCAL = 0x4C,
    XXBYTE_LINGO_SETGLOBAL2 = 0x4E,
    XXBYTE_LINGO_SETGLOBAL = 0x4F,
    XXBYTE_LINGO_SETPROP = 0x50,
    XXBYTE_LINGO_SETPARAM = 0x51,
    XXBYTE_LINGO_SETLOCAL = 0x52,
    XXBYTE_LINGO_JMP = 0x53,
    XXBYTE_LINGO_ENDREPEAT = 0x54,
    XXBYTE_LINGO_JMPIFZ = 0x55,
    XXBYTE_LINGO_LOCALCALL = 0x56,
    XXBYTE_LINGO_EXTCALL = 0x57,
    XXBYTE_LINGO_OBJCALLV4 = 0x58,
    XXBYTE_LINGO_PUT = 0x59,
    XXBYTE_LINGO_PUTCHUNK = 0x5A,
    XXBYTE_LINGO_DELETECHUNK = 0x5B,
    XXBYTE_LINGO_GET = 0x5C,
    XXBYTE_LINGO_SET = 0x5D,
    XXBYTE_LINGO_GETMOVIEPROP = 0x5F,
    XXBYTE_LINGO_SETMOVIEPROP = 0x60,
    XXBYTE_LINGO_GETOBJPROP = 0x61,
    XXBYTE_LINGO_SETOBJPROP = 0x62,
    XXBYTE_LINGO_TELLCALL = 0x63,
    XXBYTE_LINGO_PEEK = 0x64,
    XXBYTE_LINGO_POP = 0x65,
    XXBYTE_LINGO_THEBUILTIN = 0x66,
    XXBYTE_LINGO_OBJCALL = 0x67,
    XXBYTE_LINGO_PUSHCHUNKVARREF = 0x6D,
    XXBYTE_LINGO_PUSHINT16 = 0x6E,
    XXBYTE_LINGO_PUSHINT32 = 0x6F,
    XXBYTE_LINGO_GETCHAINEDPROP = 0x70,
    XXBYTE_LINGO_PUSHFLOAT32 = 0x71,
    XXBYTE_LINGO_GETTOPLEVELPROP = 0x72,
    XXBYTE_LINGO_NEWOBJ = 0x73
};

/* Name of a 0x40-based opcode (0..0x7F): ProjectorRays' name, or "unkXX"
 * for the ones without a meaning. NULL above 0x7F. */
XXBYTE_API const char *xxbyte_lingo_opcode_name(uint32_t op);
/* 0x40-based opcode of a name (case-insensitive; "unkXX" only for the
 * opcodes named so), or -1. */
XXBYTE_API int32_t xxbyte_lingo_opcode_from_name(const char *name);
/*
 * The operand width (1, 2 or 4) xxasm encodes value in for a 0x40-based
 * opcode from 0x40, and that XXBYTE_FORMAT_EXACT leaves unmarked:
 * jmp and jmpifz 2 when 0 <= value <= 0xFFFF, else 4 (Director's compiler
 * leaves room for a 2-byte offset); pushfloat32 4; unk40 2 when value
 * fits, else 4 (its 1-byte form, byte 0x40, prints without the operand,
 * so the plain text "unk40 5" names the 2-byte form and "unk40" the 1-byte
 * one); the others the narrowest width whose read gives value back. 0
 * below 0x40, and for a value no width holds.
 */
XXBYTE_API uint32_t xxbyte_lingo_default_width(uint32_t op, int64_t value);
/* Nonzero when the operand of op in width (1, 2, 4) is read signed. */
XXBYTE_API int xxbyte_lingo_operand_signed(uint32_t op, uint32_t width);
/*
 * ProjectorRays' text of a pushfloat32 operand (the 32 bits as a single):
 * with exact = 0 exactly what it prints, with exact nonzero the lossless
 * text described above. Same buffer contract as xxbyte_format; returns the
 * full length.
 */
XXBYTE_API size_t xxbyte_lingo_float_text(uint32_t bits, int exact, char *buffer, size_t buffer_size);

/* Mode name ("1200", "850"); NULL for an invalid mode. */
XXBYTE_API const char *xxbyte_lingo_mode_name(uint32_t mode);
/* Accepts the mode numbers and "d4" .. "d12", "d8.5", "d11.5". */
XXBYTE_API xxbyte_status xxbyte_lingo_mode_from_name(const char *name, uint32_t *mode);

/*
 * Container listing. xxbyte_disasm_file(XXBYTE_FAMILY_LINGO, ...) lists the
 * scripts of a Director movie or cast: RIFX (big-endian) or XFIR
 * (little-endian) files with an mmap (.dir .dxr .cst .cxt, codecs MV93 and
 * MC95) and their Afterburner (zlib) forms (.dcr .cct, FGDM and FGDC). The
 * casts are found as ProjectorRays finds them (KEY*, MCsL from Director 5,
 * CAS*, CASt), each with its Lctx/LctX script context and Lnam names;
 * script contexts no cast owns are listed after them. Per script: lines
 * starting with "; " (the script, its member, flags, literals, and each
 * handler's locals and globals), then the script's bytecode listing as
 * ProjectorRays' .lasm files hold it, without the decompiled " ..."
 * part: "property"/"global" lines, "factory" scripts with their methods
 * inside their parent's text, "on name args" ... "end" per handler (none
 * for a script's first, nameless event handler), one "[pos] text" line
 * per bytecode, positions from the handler's start, names from the Lnam
 * chunk ("UNKNOWN_NAME_n" otherwise). The last bytecode may run past the
 * handler's length, as it does in ProjectorRays.
 * With XXBYTE_LISTING_NO_ADDRESS | XXBYTE_LISTING_NO_BYTES the bytecode
 * lines are exactly ProjectorRays'; otherwise each starts with the file
 * offset and the bytes. XXBYTE_LISTING_EXACT gives the lossless
 * instruction text. A mode other than XXBYTE_MODE_AUTO overrides the
 * file's Director version.
 */

#ifdef __cplusplus
}
#endif

#endif
