/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_PICKLE_H
#define XXBYTE_XXBYTE_PICKLE_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_PICKLE
#error "the Python pickle decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Python pickle streams, protocols 0-5 (the "pickletools" opcode set of
 * CPython 3.8 and later: 68 opcodes). One decoded instruction is one opcode
 * byte and its inline argument; arguments are byte aligned and
 * little-endian, except BINFLOAT (big-endian) and the newline-terminated
 * text arguments of protocol 0.
 *
 * Mode: the highest protocol whose opcodes are accepted, 0-5
 * (XXBYTE_PICKLE_MODE_PROTOCOL_0 .. _5). An opcode introduced by a later
 * protocol (pickletools' "proto") is XXBYTE_STATUS_INVALID_INSTRUCTION in a
 * lower mode. The default is 5, which accepts everything, as pickletools
 * and the CPython unpickler do; the file listing always uses 5 and records
 * the PROTO opcode and the highest protocol among the opcodes.
 *
 * Mnemonics are the pickletools names ("PROTO", "SHORT_BINUNICODE",
 * "STACK_GLOBAL"); opcode and id are the opcode byte.
 *
 * Arguments are decoded as pickletools.genops (CPython 3.13, 3.14) decodes them,
 * and an argument it rejects is rejected (XXBYTE_STATUS_INVALID_INSTRUCTION,
 * or _TRUNCATED when the input ends first):
 *   PROTO, BININT1, BININT2, BININT, EXT1, EXT2, EXT4, FRAME
 *                IMMEDIATE (BININT and EXT4 SIGNED); EXT* are INDEX
 *                XXBYTE_PICKLE_INDEX_EXTENSION (copyreg extension codes)
 *   BINPUT, LONG_BINPUT, BINGET, LONG_BINGET
 *                INDEX XXBYTE_PICKLE_INDEX_MEMO
 *   INT, LONG, PUT, GET (text, int() of the line, "00"/"01" are False/True
 *                for INT, PUT and GET, LONG drops one trailing "L")
 *                IMMEDIATE (SIGNED; INDEX _MEMO for PUT and GET) when the
 *                value fits 64 bits, with XXBYTE_PICKLE_OPERAND_FLAG_BOOL
 *                for False/True; otherwise BYTES of kind
 *                XXBYTE_PICKLE_TEXT_DECIMAL (the line). Lines of more than
 *                4300 digits are rejected, as int() rejects them
 *   FLOAT (text, float() of the line), BINFLOAT
 *                FLOAT, size 8
 *   LONG1, LONG4 IMMEDIATE (SIGNED) when the two's complement payload is
 *                at most 8 bytes; otherwise BYTES of kind _LONG (the
 *                payload)
 *   STRING       BYTES of kind _STRINGNL: the text between the quotes,
 *                with Python bytes escapes, read as Latin-1
 *   BINSTRING, SHORT_BINSTRING
 *                BYTES of kind _LATIN1
 *   BINBYTES, SHORT_BINBYTES, BINBYTES8, BYTEARRAY8
 *                BYTES of kind _BINARY
 *   UNICODE      BYTES of kind _RAW_UNICODE (raw-unicode-escape)
 *   BINUNICODE, SHORT_BINUNICODE, BINUNICODE8
 *                BYTES of kind _UTF8 (UTF-8, surrogates allowed)
 *   GLOBAL, INST two BYTES of kind _NAME (module and name lines: bytes
 *                escapes, then strict UTF-8, as pickletools reads them)
 *   PERSID       one BYTES of kind _NAME
 * BYTES operands keep the xxbyte meaning (value = offset from the opcode
 * byte, size = byte count); their kind field holds the XXBYTE_PICKLE_TEXT_*
 * encoding. A string is printed as Python's ascii() prints it ('a\n',
 * "it's", '\xe9€'), bytes as b'...', numbers as repr() prints them
 * (True, 12, -3, 1.5, 1e+16, nan, inf), and GLOBAL as 'module', 'name'.
 *
 * Exact text: when the argument bytes are not the canonical ones for the
 * printed value (those CPython's pickler writes: repr() of an int or float,
 * the ascii() literal for STRING, pickle's raw-unicode-escape for UNICODE,
 * minimal LONG1/LONG4 payloads, the NaN 7FF8000000000000; for GLOBAL, INST
 * and PERSID the UTF-8 with backslash and newline escaped, since
 * pickletools reads those lines with escapes) - an INT line " 012", a FLOAT
 * "1e1", a STRING in double quotes, a non-minimal LONG1, a NaN with a
 * payload, a GLOBAL line with a backslash - the decoder adds a last
 * operand, BYTES of kind
 * XXBYTE_PICKLE_TEXT_RAW (the line without its newline, or the payload of
 * LONG1/LONG4, or the 8 BINFLOAT bytes), printed as ", raw=b'...'". So the
 * printed text always assembles back to the same bytes (xxasm "pickle").
 *
 * Groups: XXBYTE_GROUP_CALL for the opcodes that import or call
 * (GLOBAL, STACK_GLOBAL, INST, OBJ, REDUCE, NEWOBJ, NEWOBJ_EX, BUILD,
 * EXT1, EXT2, EXT4, PERSID, BINPERSID); STOP is RETURN | STOP. APPEND,
 * APPENDS, SETITEM, SETITEMS and ADDITEMS also call methods when the target
 * is not a builtin container; they are not grouped.
 *
 * An instruction is at most 4 GiB - 1 bytes: a longer BINBYTES8,
 * BINUNICODE8 or BYTEARRAY8 is XXBYTE_STATUS_LIMIT_REACHED here (the file
 * listing still lists it).
 */
#define XXBYTE_PICKLE_MODE_PROTOCOL_0 0u
#define XXBYTE_PICKLE_MODE_PROTOCOL_1 1u
#define XXBYTE_PICKLE_MODE_PROTOCOL_2 2u
#define XXBYTE_PICKLE_MODE_PROTOCOL_3 3u
#define XXBYTE_PICKLE_MODE_PROTOCOL_4 4u
#define XXBYTE_PICKLE_MODE_PROTOCOL_5 5u
#define XXBYTE_PICKLE_MODE_DEFAULT XXBYTE_PICKLE_MODE_PROTOCOL_5

#define XXBYTE_PICKLE_INDEX_MEMO (XXBYTE_INDEX_FAMILY_FIRST + 0)
#define XXBYTE_PICKLE_INDEX_EXTENSION (XXBYTE_INDEX_FAMILY_FIRST + 1)

/* INT, PUT or GET line "00" / "01": the value is False / True (0 / 1). */
#define XXBYTE_PICKLE_OPERAND_FLAG_BOOL 0x1000u

/* Encodings of BYTES operands (the operand's kind field). */
#define XXBYTE_PICKLE_TEXT_BINARY 1u      /* bytes */
#define XXBYTE_PICKLE_TEXT_LATIN1 2u      /* str, one character per byte */
#define XXBYTE_PICKLE_TEXT_STRINGNL 3u    /* str: bytes escapes, then Latin-1 */
#define XXBYTE_PICKLE_TEXT_NAME 4u        /* str: bytes escapes, then UTF-8 */
#define XXBYTE_PICKLE_TEXT_RAW_UNICODE 5u /* str: raw-unicode-escape */
#define XXBYTE_PICKLE_TEXT_UTF8 6u        /* str: UTF-8 with surrogates */
#define XXBYTE_PICKLE_TEXT_DECIMAL 7u     /* int: an int() line */
#define XXBYTE_PICKLE_TEXT_LONG 8u        /* int: little-endian two's complement */
#define XXBYTE_PICKLE_TEXT_RAW 9u         /* the exact argument bytes */

/* Argument kinds (pickletools' ArgumentDescriptor names). */
typedef enum xxbyte_pickle_arg {
    XXBYTE_PICKLE_ARG_NONE = 0,
    XXBYTE_PICKLE_ARG_UINT1,
    XXBYTE_PICKLE_ARG_UINT2,
    XXBYTE_PICKLE_ARG_INT4,
    XXBYTE_PICKLE_ARG_UINT4,
    XXBYTE_PICKLE_ARG_UINT8,
    XXBYTE_PICKLE_ARG_DECIMALNL_SHORT,
    XXBYTE_PICKLE_ARG_DECIMALNL_LONG,
    XXBYTE_PICKLE_ARG_FLOATNL,
    XXBYTE_PICKLE_ARG_FLOAT8,
    XXBYTE_PICKLE_ARG_STRINGNL,
    XXBYTE_PICKLE_ARG_STRINGNL_NOESCAPE,
    XXBYTE_PICKLE_ARG_STRINGNL_NOESCAPE_PAIR,
    XXBYTE_PICKLE_ARG_STRING1,
    XXBYTE_PICKLE_ARG_STRING4,
    XXBYTE_PICKLE_ARG_BYTES1,
    XXBYTE_PICKLE_ARG_BYTES4,
    XXBYTE_PICKLE_ARG_BYTES8,
    XXBYTE_PICKLE_ARG_BYTEARRAY8,
    XXBYTE_PICKLE_ARG_UNICODESTRINGNL,
    XXBYTE_PICKLE_ARG_UNICODESTRING1,
    XXBYTE_PICKLE_ARG_UNICODESTRING4,
    XXBYTE_PICKLE_ARG_UNICODESTRING8,
    XXBYTE_PICKLE_ARG_LONG1,
    XXBYTE_PICKLE_ARG_LONG4
} xxbyte_pickle_arg;

/*
 * Opcode table: the name of an opcode byte, or NULL when the byte is not an
 * opcode; its argument kind and the protocol that introduced it.
 */
XXBYTE_API const char *xxbyte_pickle_opcode_name(uint32_t opcode);
XXBYTE_API int xxbyte_pickle_opcode_info(uint32_t opcode, xxbyte_pickle_arg *arg, uint32_t *protocol);
/* Opcode byte of a name, case-insensitive; -1 when unknown. */
XXBYTE_API int32_t xxbyte_pickle_opcode_from_name(const char *name);

/*
 * The decoded value of a string operand (kinds _LATIN1, _STRINGNL, _NAME,
 * _RAW_UNICODE, _UTF8: UTF-8, lone surrogates as their 3-byte form) or the
 * bytes of a _BINARY / _RAW operand. Writes at most capacity bytes to
 * buffer (which may be NULL when capacity is 0) and stores the full length
 * in *length. instruction->code must still be valid.
 */
XXBYTE_API xxbyte_status xxbyte_pickle_operand_string(const xxbyte_instruction *instruction, uint32_t operand_index, uint8_t *buffer, size_t capacity,
                                                      size_t *length);

/* Mode name "protocol0" .. "protocol5"; NULL for an invalid mode. The
 * parser also takes "0".."5", "pickle0".."pickle5" and "pickle" (5). */
XXBYTE_API const char *xxbyte_pickle_mode_name(uint32_t mode);
XXBYTE_API xxbyte_status xxbyte_pickle_mode_from_name(const char *name, uint32_t *mode);

/*
 * Container listing. xxbyte_disasm_file(XXBYTE_FAMILY_PICKLE, ...) lists
 *   - a raw pickle (.pkl, .pickle, joblib/legacy torch.save files): every
 *     pickle in the file, one after another while the next one starts with
 *     a PROTO opcode, then the count of bytes left;
 *   - a ZIP archive (PyTorch torch.save, TorchScript): every member whose
 *     name ends in ".pkl" or ".debug_pkl" ("archive/data.pkl",
 *     "constants.pkl"), stored or deflated (ZIP64 included).
 * Each line is an instruction as xxbyte_format prints it, indented by MARK
 * depth, with comments for what pickletools.dis reports: the memo index of
 * MEMOIZE, the MARK that a mark opcode pops, frames, the highest protocol,
 * and the errors of its stack and memo checks (the listing goes on after
 * them: the unpickler does not make those checks). Imports (GLOBAL, INST,
 * STACK_GLOBAL with known strings) and the calls made on them are named in
 * comments and summed up at the end of each pickle.
 * With XXBYTE_LISTING_EXACT long arguments are printed in full; otherwise
 * strings and bytes over 1024 bytes are shown as their first 64 bytes.
 */

#ifdef __cplusplus
}
#endif

#endif
