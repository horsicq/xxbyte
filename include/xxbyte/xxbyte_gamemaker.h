/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_GAMEMAKER_H
#define XXBYTE_XXBYTE_GAMEMAKER_H

#include "xxbyte_common.h"
#include "xxbyte_xxfc.h"

#if !XXBYTE_USE_GAMEMAKER
#error "the GameMaker VM bytecode decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * GameMaker VM bytecode: the GML code of the CODE chunk of a GameMaker
 * data file (data.win, game.unx, game.ios, game.droid), bytecode versions
 * 13 to 17 (GameMaker: Studio 1.x to GameMaker 2.3 and later). Code is a
 * sequence of little-endian 32-bit words; an instruction is one word,
 * opcode << 24 | type2 << 20 | type1 << 16 | a 16-bit field, and 0, 1 or
 * 2 operand words.
 *
 * Modes: the bytecode version, XXBYTE_GAMEMAKER_MODE_BC13 (13) to
 * XXBYTE_GAMEMAKER_MODE_BC17 (17, the default). Versions 13 and 14 use the
 * old opcode numbers (cmp has one opcode per comparison, 0x11..0x16) and
 * have no pushloc/pushglb/pushbltn/pushi/callv; the decoder of those modes
 * also takes the newer numbers that do not collide with an old one (0x45
 * pop, 0x84 pushi, 0x86 dup, 0x99 callv, 0x9C ret, 0xB6 b, 0xBA pushenv,
 * 0xC1-0xC3, 0xD9 call), as UndertaleModTool reads such files. The
 * extended opcodes (break, opcode 0xFF: chkindex .. pushref) with an Int32
 * type carry an operand word in version 17 only.
 *
 * Text is UndertaleModTool's (UTMT) disassembly syntax: the mnemonic with
 * one or two type letters ("conv.i.v", "push.s", "pop.v.v") - d f i l b v
 * s for Double Float Int32 Int64 Boolean Variable String, e for Int16,
 * "instance" "delete" "undefined" "unsignedint" for 7..10 and the number
 * for 11..14 - then the operands:
 *   cmp            the comparison: LT LTE EQ NEQ GTE GT, or its number
 *   dup            the count (low byte of the 16-bit field), then, when the
 *                  high byte is nonzero, its low 7 bits ("dup.v 1 5")
 *   pop.e.T        the 16-bit field, unsigned (a swap)
 *   pop, push.v,   a variable reference: instance "." [vartype] name, the
 *   pushloc ...    instance "self" "other" "all" "noone" "global"
 *                  "builtin" "local" "stacktop" "arg" "static" or a number,
 *                  nothing (and no ".") for 0; pop with a type1 other than
 *                  Variable prints no instance, pop.v with vartype
 *                  [instance] prints it as a number; vartype "[array]"
 *                  "[stacktop]" "[instance]" "[arraypushaf]" "[arraypopaf]"
 *                  or "[N]" followed by the variable's own instance type
 *                  and "." ("undefined." for 0), nothing for a normal
 *                  variable (0xA0)
 *   push.d         the double, shortest round-trip digits, positional for
 *                  decimal exponents -4..16 ("0.1", "-0", "100"), else
 *                  "1E+17" / "1.5E-05"; "NaN", "Infinity", "-Infinity"
 *   push.i, push.l the signed number; with a decode context an Int32 that
 *                  is a function or variable reference prints as
 *                  "[function]name" / "[variable]name"
 *   push.e         the signed 16-bit field
 *   push.s         the string, quoted, '"' '\' CR LF escaped, then "@index"
 *   push.f, .b ... no operand word (UTMT reads none)
 *   b bt bf        the branch target, or "<drop>" for the offset -0x100000
 *   pushenv popenv (the field 0xF00000; in 15+ also 0x700000). The offset
 *                  is in words, the low 24 bits: 24-bit signed in versions
 *                  13/14; in 15+ sign-extended from bit 22, bit 23 kept as
 *                  a value bit of a positive offset (as UTMT reads it)
 *   call           function "(argc=" count ")", the count unsigned 16-bit
 *   callv          the low byte of the 16-bit field
 *   chkindex ...   nothing, or the Int32 operand (version 17)
 *
 * Without a decode context (xxbyte_decode), xxbyte prints a lossless text
 * that xxasm assembles back to the same bytes:
 *   - variable references show the reference word's chain field (the
 *     low 27 bits: the offset to the next use, or the name's string index
 *     in the last use) as "#N" after the vartype: "push.v self.#16",
 *     "pop.v.v global.[array]#0"; function references the whole word:
 *     "call.i #12(argc=2)"; pop with a non-Variable type1 keeps its
 *     instance ("pop.i.v self.#8");
 *   - strings are "@index" ("push.s @3");
 *   - branches are the signed word offset ("b +3", "bf -12", "b +0"),
 *     or "<drop>";
 *   - a double that is a NaN other than 0xFFF8000000000000 prints its
 *     bits, "#0x7FF8000000000001";
 *   - push.f, push.b etc. print no trailing blank;
 *   - break codes UTMT does not name print as "break.T N";
 *   - a word with bits the text does not show (a nonzero 16-bit field of
 *     conv, a type2 of push, an alias opcode of version 13/14, bit 23 of a
 *     negative branch offset in 15+, ...) gets " {0xWWWWWWWW}", the whole word.
 * With a decode context (xxbyte_decode_ex) the text is UTMT's line:
 * names, string text, the trailing blank of "push.f ", no "{...}" - except
 * that branches still print the word offset (the listing prints labels).
 *
 * Operands: type1 and type2 are IMPLICIT IMMEDIATEs with
 * XXBYTE_GAMEMAKER_OPERAND_FLAG_TYPE (value 0..15); then, by instruction:
 * cmp IMMEDIATE ..._FLAG_COMPARISON; dup IMMEDIATE count and, if printed,
 * IMMEDIATE ..._FLAG_EXTRA; instance IMMEDIATE SIGNED ..._FLAG_INSTANCE;
 * variable INDEX XXBYTE_INDEX_VARIABLE, function INDEX
 * XXBYTE_INDEX_FUNCTION (value: the chain field, or with a context that
 * resolves the reference the table index and ..._FLAG_RESOLVED; extra: the
 * reference word, whose top 5 bits are the vartype); push values FLOAT 8,
 * IMMEDIATE SIGNED 4 / 8 / 2 (Int16, in the instruction word), INDEX
 * XXBYTE_INDEX_STRING; branches BRANCH (value address + 4 * offset, extra
 * the offset in words) or IMMEDIATE ..._FLAG_DROP; call/callv IMMEDIATE
 * ..._FLAG_ARGC; break the code IMMEDIATE SIGNED IMPLICIT ..._FLAG_BREAK.
 *
 * Groups: b JUMP | STOP; bt, bf, pushenv, popenv CONDITIONAL (popenv
 * <drop> and pushenv <drop> none); ret, exit RETURN | STOP; call, callv
 * CALL.
 */
#define XXBYTE_GAMEMAKER_MODE_BC13 13u
#define XXBYTE_GAMEMAKER_MODE_BC14 14u
#define XXBYTE_GAMEMAKER_MODE_BC15 15u
#define XXBYTE_GAMEMAKER_MODE_BC16 16u
#define XXBYTE_GAMEMAKER_MODE_BC17 17u
#define XXBYTE_GAMEMAKER_MODE_DEFAULT XXBYTE_GAMEMAKER_MODE_BC17

#define XXBYTE_GAMEMAKER_OPERAND_FLAG_TYPE 0x1000u       /* type1/type2 */
#define XXBYTE_GAMEMAKER_OPERAND_FLAG_INSTANCE 0x2000u   /* instance type */
#define XXBYTE_GAMEMAKER_OPERAND_FLAG_RESOLVED 0x4000u   /* value is a table index */
#define XXBYTE_GAMEMAKER_OPERAND_FLAG_COMPARISON 0x8000u /* cmp kind */
/* Combinations of the bits above on IMMEDIATE operands (never with TYPE). */
#define XXBYTE_GAMEMAKER_OPERAND_FLAG_ARGC (0x1000u | 0x4000u)
#define XXBYTE_GAMEMAKER_OPERAND_FLAG_EXTRA (0x1000u | 0x8000u)
#define XXBYTE_GAMEMAKER_OPERAND_FLAG_DROP (0x2000u | 0x8000u)
#define XXBYTE_GAMEMAKER_OPERAND_FLAG_BREAK (0x2000u | 0x4000u)
#define XXBYTE_GAMEMAKER_OPERAND_FLAG_SWAP (0x1000u | 0x2000u)

/* Data types (the 4-bit type fields). */
#define XXBYTE_GAMEMAKER_TYPE_DOUBLE 0u
#define XXBYTE_GAMEMAKER_TYPE_FLOAT 1u
#define XXBYTE_GAMEMAKER_TYPE_INT32 2u
#define XXBYTE_GAMEMAKER_TYPE_INT64 3u
#define XXBYTE_GAMEMAKER_TYPE_BOOLEAN 4u
#define XXBYTE_GAMEMAKER_TYPE_VARIABLE 5u
#define XXBYTE_GAMEMAKER_TYPE_STRING 6u
#define XXBYTE_GAMEMAKER_TYPE_INT16 15u

/* Instruction ids (xxbyte_instruction.id). */
enum {
    XXBYTE_GAMEMAKER_ID_CONV = 1,
    XXBYTE_GAMEMAKER_ID_MUL,
    XXBYTE_GAMEMAKER_ID_DIV,
    XXBYTE_GAMEMAKER_ID_REM,
    XXBYTE_GAMEMAKER_ID_MOD,
    XXBYTE_GAMEMAKER_ID_ADD,
    XXBYTE_GAMEMAKER_ID_SUB,
    XXBYTE_GAMEMAKER_ID_AND,
    XXBYTE_GAMEMAKER_ID_OR,
    XXBYTE_GAMEMAKER_ID_XOR,
    XXBYTE_GAMEMAKER_ID_NEG,
    XXBYTE_GAMEMAKER_ID_NOT,
    XXBYTE_GAMEMAKER_ID_SHL,
    XXBYTE_GAMEMAKER_ID_SHR,
    XXBYTE_GAMEMAKER_ID_CMP,
    XXBYTE_GAMEMAKER_ID_POP,
    XXBYTE_GAMEMAKER_ID_PUSHI,
    XXBYTE_GAMEMAKER_ID_DUP,
    XXBYTE_GAMEMAKER_ID_CALLV,
    XXBYTE_GAMEMAKER_ID_RET,
    XXBYTE_GAMEMAKER_ID_EXIT,
    XXBYTE_GAMEMAKER_ID_POPZ,
    XXBYTE_GAMEMAKER_ID_B,
    XXBYTE_GAMEMAKER_ID_BT,
    XXBYTE_GAMEMAKER_ID_BF,
    XXBYTE_GAMEMAKER_ID_PUSHENV,
    XXBYTE_GAMEMAKER_ID_POPENV,
    XXBYTE_GAMEMAKER_ID_PUSH,
    XXBYTE_GAMEMAKER_ID_PUSHLOC,
    XXBYTE_GAMEMAKER_ID_PUSHGLB,
    XXBYTE_GAMEMAKER_ID_PUSHBLTN,
    XXBYTE_GAMEMAKER_ID_CALL,
    XXBYTE_GAMEMAKER_ID_CHKINDEX, /* break -1 .. -11 */
    XXBYTE_GAMEMAKER_ID_PUSHAF,
    XXBYTE_GAMEMAKER_ID_POPAF,
    XXBYTE_GAMEMAKER_ID_PUSHAC,
    XXBYTE_GAMEMAKER_ID_SETOWNER,
    XXBYTE_GAMEMAKER_ID_ISSTATICOK,
    XXBYTE_GAMEMAKER_ID_SETSTATIC,
    XXBYTE_GAMEMAKER_ID_SAVEAREF,
    XXBYTE_GAMEMAKER_ID_RESTOREAREF,
    XXBYTE_GAMEMAKER_ID_CHKNULLISH,
    XXBYTE_GAMEMAKER_ID_PUSHREF,
    XXBYTE_GAMEMAKER_ID_BREAK, /* any other break code */
    XXBYTE_GAMEMAKER_ID_COUNT
};

/* Mnemonic of an id ("conv", "chkindex"); NULL for an invalid id. */
XXBYTE_API const char *xxbyte_gamemaker_id_name(uint32_t id);
/* Opcode byte of id in mode (0xFF for the break codes), or -1 when the
 * mode has no such instruction. For cmp in versions 13/14 this is 0x11
 * (LT); add the comparison - 1. */
XXBYTE_API int32_t xxbyte_gamemaker_opcode(uint32_t mode, uint32_t id);
/* The break code of a break id (-1 for chkindex .. -11 for pushref), 0 otherwise. */
XXBYTE_API int32_t xxbyte_gamemaker_break_code(uint32_t id);
/* Type name: "d" .. "e"; NULL past 15. */
XXBYTE_API const char *xxbyte_gamemaker_type_name(uint32_t type);
/* Comparison name, 1..6 = "LT" .. "GT"; NULL otherwise. */
XXBYTE_API const char *xxbyte_gamemaker_comparison_name(uint32_t kind);
/* Instance name (-1 "self" .. -16 "static"); NULL for others. */
XXBYTE_API const char *xxbyte_gamemaker_instance_name(int32_t instance);
/* Vartype name (0x00 "array", 0x10 "arraypushaf", 0x80 "stacktop",
 * 0x90 "arraypopaf", 0xE0 "instance"); NULL for others (0xA0 is normal). */
XXBYTE_API const char *xxbyte_gamemaker_vartype_name(uint32_t vartype);

/* A counted UTF-8 string (GameMaker strings may hold NUL). */
typedef struct xxbyte_gamemaker_string {
    const char *data;
    uint32_t size;
} xxbyte_gamemaker_string;

typedef struct xxbyte_gamemaker_variable {
    xxbyte_gamemaker_string name;
    int32_t instance_type; /* 0 in versions 13/14 */
    int32_t var_id;
} xxbyte_gamemaker_variable;

#define XXBYTE_GAMEMAKER_REF_VARIABLE 1u
#define XXBYTE_GAMEMAKER_REF_FUNCTION 2u

/* One use of a variable or function: the address of the instruction. */
typedef struct xxbyte_gamemaker_ref {
    uint64_t address;
    uint32_t kind; /* XXBYTE_GAMEMAKER_REF_* */
    uint32_t index;
} xxbyte_gamemaker_ref;

/*
 * Decode context: the tables of a data file. refs is sorted by address
 * (the addresses the instructions are decoded at, normally file offsets);
 * an instruction whose address is in refs takes the name from there.
 */
typedef struct xxbyte_gamemaker_context {
    const xxbyte_gamemaker_string *strings;
    uint32_t string_count;
    const xxbyte_gamemaker_variable *variables;
    uint32_t variable_count;
    const xxbyte_gamemaker_string *functions;
    uint32_t function_count;
    const xxbyte_gamemaker_ref *refs;
    uint32_t ref_count;
} xxbyte_gamemaker_context;

/*
 * Container: a GameMaker data file, "FORM" + size and its chunks. GEN8
 * gives the bytecode version (byte 1); CODE the code entries (versions
 * 13/14: name, length and the code inline; 15+: name, length, u16 locals,
 * u16 arguments, the code's address relative to that field, and the
 * offset of a 2.3 child function in its parent's code), VARI the variables
 * (15+: three counts, then name, instance type, id, uses, first use;
 * 13/14: name, uses, first use), FUNC the functions (15+: count first,
 * then the code locals) and STRG the strings. The uses of a variable or
 * function form a chain through the instructions' reference words.
 */
typedef struct xxbyte_gamemaker_local {
    uint32_t index;
    xxbyte_gamemaker_string name;
} xxbyte_gamemaker_local;

typedef struct xxbyte_gamemaker_code {
    xxbyte_gamemaker_string name;
    uint64_t address;   /* file offset of the code (the parent's for a child) */
    uint32_t size;      /* code bytes (the parent's for a child) */
    uint32_t offset;    /* a child's start in its parent's code, in bytes */
    uint32_t locals;    /* the locals count field */
    uint32_t arguments; /* the arguments field */
    int32_t parent;     /* index of the parent entry, -1 for none */
    const xxbyte_gamemaker_local *local_names; /* the code locals of FUNC */
    uint32_t local_count;
    int has_locals; /* FUNC has code locals for this entry */
} xxbyte_gamemaker_code;

typedef struct xxbyte_gamemaker_file xxbyte_gamemaker_file;

/* Parses a data file; the file borrows data (keep it alive).
 * XXBYTE_STATUS_INVALID_INSTRUCTION for something else or a malformed file,
 * _TRUNCATED when it is cut short, _UNSUPPORTED_MODE for a bytecode
 * version outside 13..17. */
XXBYTE_API xxbyte_status xxbyte_gamemaker_parse_file(const uint8_t *data, size_t size, xxbyte_gamemaker_file **file);
XXBYTE_API void xxbyte_gamemaker_free_file(xxbyte_gamemaker_file *file);
XXBYTE_API uint32_t xxbyte_gamemaker_file_mode(const xxbyte_gamemaker_file *file);
XXBYTE_API uint32_t xxbyte_gamemaker_file_code_count(const xxbyte_gamemaker_file *file);
XXBYTE_API const xxbyte_gamemaker_code *xxbyte_gamemaker_file_code(const xxbyte_gamemaker_file *file, uint32_t index);
/* The tables of the file as a decode context. */
XXBYTE_API const xxbyte_gamemaker_context *xxbyte_gamemaker_file_context(const xxbyte_gamemaker_file *file);

/*
 * Lists code entry index as UTMT's disassembler prints it: the
 * ".localvar N name" lines (or the "; WARNING: Missing code locals" line)
 * and a blank line in versions 15+, then the instructions in blocks, a
 * block starting at offset 0, at every branch target (also the <drop>
 * target of b/bt/bf/pushenv), after b/bt/bf/pushenv/ret/exit, each block
 * under ":[n]" after a blank line (blocks numbered by address, unsigned,
 * including targets outside the code), branch targets printed as "[n]",
 * a target equal to the code length in words as "[end]". Addresses are
 * UTMT's: it counts two words for push.f, push.b and the pushes of types
 * 7..14 although it reads one. A child function (2.3) starting at an
 * instruction gets a blank line and "> name (locals=N, argc=N)" before
 * it (argc: the low 15 bits of the arguments field; before its ":[n]",
 * without a second blank line); a child entry lists no instructions. An
 * entry without code locals whose arguments field has bit 15 set gets no
 * WARNING line (and no blank line), as in UTMT. Code that does not decode is listed
 * as "; invalid 0xWWWWWWWW" lines. With listing_flags without
 * XXBYTE_LISTING_NO_ADDRESS / _NO_BYTES each instruction line starts with
 * its offset in the code and its words.
 */
XXBYTE_API xxbyte_status xxbyte_gamemaker_list_code(const xxbyte_gamemaker_file *file, uint32_t mode, uint32_t index, uint32_t listing_flags, xx_buf_t *out);

/*
 * xxbyte_disasm_file(XXBYTE_FAMILY_GAMEMAKER, ...) lists every code entry
 * as "=== name\n" + xxbyte_gamemaker_list_code + "\n", in the file's
 * version (XXBYTE_MODE_AUTO) or the mode given.
 */

#ifdef __cplusplus
}
#endif

#endif
