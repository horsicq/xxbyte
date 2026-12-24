/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_HARBOUR_H
#define XXBYTE_XXBYTE_HARBOUR_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_HARBOUR
#error "the Harbour p-code decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Harbour p-code: the stack-machine code that the Harbour compiler (the
 * open-source Clipper successor) produces for every function of a .prg
 * module, in portable HRB files ("harbour -gh") and as the pcode[] arrays of
 * the C it generates for executables ("harbour -gc0..2"). One decoded
 * instruction is one p-code: an opcode byte and its operands, byte aligned
 * and little-endian.
 *
 * Mode: XXBYTE_HARBOUR_MODE_V3, the p-code of Harbour 3.x (the compiler
 * reports "PCode version: 0.3"; HRB files carry version 2). The opcode
 * numbers and operand layouts were taken from what the Harbour 3.2
 * compiler writes (see tools/harbour/README.md). Clipper 5.x object code
 * and xHarbour p-code are different encodings and are not decoded.
 *
 * Mnemonics are the Harbour p-code names in lowercase without the prefix
 * ("pushlocalnear", "jumpfalsefar", "sendshort"); id is the opcode + 1.
 * Opcodes the compiler never writes into modules (runtime macro-compiler
 * codes and retired numbers: 14, 52-64, 67, 125, 159, 160) and every byte
 * above 180 are XXBYTE_STATUS_INVALID_INSTRUCTION.
 *
 * Operands, in the order printed:
 *   local variables      INDEX XXBYTE_INDEX_LOCAL, SIGNED: 1..n are the
 *                        parameters then the locals of the function; in a
 *                        code block 1..n are its parameters and -1..-n the
 *                        enclosing locals it detached (pushlocalnear -1)
 *   symbols              INDEX XXBYTE_HARBOUR_INDEX_SYMBOL, 0-based index
 *                        in the module symbol table (functions, messages,
 *                        memvars, fields, aliases)
 *   statics              INDEX XXBYTE_HARBOUR_INDEX_STATIC, 1-based index
 *                        in the module's statics array
 *   jumps                BRANCH, absolute target (offsets count from the
 *                        opcode byte): 8, 16 and 24-bit for jumpnear, jump
 *                        and jumpfar, the same for jumpfalse* / jumptrue*;
 *                        seqbegin (the RECOVER code), seqend (past it),
 *                        seqalways (the ALWAYS code) and alwaysbegin (its
 *                        end) take 24-bit offsets
 *   numbers              IMMEDIATE: pushbyte (8), pushint (16), pushlong
 *                        (32) and pushlonglong (64) are SIGNED; counts
 *                        (function/do/send arguments, arraygen, hashgen,
 *                        arraydim, macro counts, frame sizes), line numbers
 *                        and the macro compile flags are unsigned
 *   pushdouble           FLOAT (8 bytes), IMMEDIATE display width, IMMEDIATE
 *                        decimals: "pushdouble 1.5, 10, 1"
 *   pushdate             IMMEDIATE Julian day number, printed as a Harbour
 *                        date literal "0d20240101" (0 and days outside
 *                        years 1..9999 as the number)
 *   pushtimestamp        IMMEDIATE Julian day, IMMEDIATE milliseconds of the
 *                        day: t"2024-01-02 10:20:30.400" (else "day, ms")
 *   strings              BYTES. pushstrshort/pushstr/pushstrlarge hold
 *                        8/16/24-bit length then the bytes including a
 *                        terminating NUL, printed as "text" (printable
 *                        ASCII as is, \\ and \" escaped, other bytes \xNN),
 *                        a non-zero last byte as a second operand ", 0xNN".
 *                        pushstrhidden: IMMEDIATE type then 16-bit length
 *                        and the bytes; type 1 (the only one the compiler
 *                        writes) XORs every byte with 0xF3 and prints the
 *                        plain text, other types the raw bytes x"9B9A"
 *   pushblockshort       BRANCH end of the block (opcode address + 8-bit
 *   pushblock            size, 16-bit, or 24-bit for pushblocklarge), then
 *   pushblocklarge       for pushblock/pushblocklarge IMMEDIATE parameter
 *                        count and the detached locals as a table
 *                        (table_count 16-bit entries at table_offset):
 *                        "pushblock 0x0045, 2, [4, 5]". The block body
 *                        follows the instruction and ends with endblock;
 *                        the enclosing code goes on at the end address
 *   switch               IMMEDIATE case count. When the cases follow (a
 *                        constant push - pushlong, pushlonglong, pushstr*,
 *                        pushnil for OTHERWISE - and a jump each), they are
 *                        part of the instruction (table_count cases at
 *                        table_offset 3, group SWITCH) and print as
 *                        "switch 2 [pushlong 1: jumpnear 0x0010]
 *                        [pushnil: jump 0x0120]"; see
 *                        xxbyte_harbour_switch_case. A switch whose cases do
 *                        not decode is the 3-byte instruction alone
 *   frame / vframe       IMMEDIATE locals, IMMEDIATE parameters (largeframe,
 *                        largevframe: 16-bit locals)
 *   sframe               INDEX _SYMBOL of the statics-initialisation symbol
 *   statics              INDEX _SYMBOL, IMMEDIATE count of statics
 *   threadstatics        the static indexes as a table: "threadstatics [1, 3]"
 *   localnearaddint      local (8-bit), SIGNED 16-bit addend (localaddint:
 *                        16-bit local)
 *   parameter            INDEX _SYMBOL (memvar), IMMEDIATE parameter number
 *   enumstart            IMMEDIATE variable count, IMMEDIATE direction
 *                        (1 ascending, 0 DESCEND)
 *   swap                 IMMEDIATE depth
 *   withobjectmessage    INDEX _SYMBOL, 65535 when there is none
 *   localname            debug info (-b): IMMEDIATE local, BYTES name;
 *   staticname           IMMEDIATE scope byte, INDEX _STATIC, BYTES name;
 *   modulename           BYTES "file.prg:FUNCTION" (NUL-terminated names)
 *
 * Groups: function/do/send (and the short, macro forms) are CALL; jump*
 * and seqend are JUMP | STOP; jumpfalse* / jumptrue* and seqbegin /
 * seqalways (a BREAK reaches the RECOVER / ALWAYS code) are CONDITIONAL;
 * switch is SWITCH; endproc and endblock are RETURN | STOP (retvalue only
 * sets the return value).
 */
#define XXBYTE_HARBOUR_MODE_V3 3u
#define XXBYTE_HARBOUR_MODE_DEFAULT XXBYTE_HARBOUR_MODE_V3

#define XXBYTE_HARBOUR_INDEX_SYMBOL (XXBYTE_INDEX_FAMILY_FIRST + 0)
#define XXBYTE_HARBOUR_INDEX_STATIC (XXBYTE_INDEX_FAMILY_FIRST + 1)

/* The highest opcode number Harbour 3.x defines. */
#define XXBYTE_HARBOUR_OPCODE_MAX 180u

/* Name of an opcode ("pushlocalnear") or NULL. */
XXBYTE_API const char *xxbyte_harbour_opcode_name(uint32_t opcode);
/* Opcode of a mnemonic, case-insensitive; -1 when unknown. */
XXBYTE_API int32_t xxbyte_harbour_opcode_from_name(const char *name);
/*
 * Operand shape of an opcode (NULL when the opcode is not defined), for
 * assemblers: "" (none), "u8", "u16" (counts, line, macro flags), "s8",
 * "s16", "s32", "s64", "local8", "local16", "sym8", "sym16", "static16",
 * "jump8", "jump16", "jump24", "frame" (u8 locals, u8 params),
 * "largeframe" (u16, u8), "double", "date", "timestamp", "str8", "str16",
 * "str24", "strhidden", "block8", "block16", "block24", "localname",
 * "modulename", "staticname", "parameter" (sym16, u8), "statics" (sym16,
 * u16), "threadstatics", "localnearaddint" (local8, s16), "localaddint"
 * (local16, s16), "enumstart" (u8, u8), "switch".
 */
XXBYTE_API const char *xxbyte_harbour_opcode_operands(uint32_t opcode);

/* One case of a switch table. */
typedef enum xxbyte_harbour_case_kind {
    XXBYTE_HARBOUR_CASE_INTEGER = 1, /* pushlong, pushlonglong: value */
    XXBYTE_HARBOUR_CASE_STRING = 2,  /* pushstr*: text, length (no NUL) */
    XXBYTE_HARBOUR_CASE_OTHERWISE = 3 /* pushnil */
} xxbyte_harbour_case_kind;

typedef struct xxbyte_harbour_case {
    xxbyte_harbour_case_kind kind;
    int64_t value;
    const uint8_t *text; /* borrowed from the instruction's code */
    uint32_t length;
    uint64_t target;      /* absolute address of the case code */
    uint32_t push_offset; /* offsets of the case's push and jump from code */
    uint32_t jump_offset;
} xxbyte_harbour_case;

/*
 * Case index (< table_count) of a switch. xxbyte_switch_entry gives the
 * same target, with key the integer value of an INTEGER case and 0 for
 * the others.
 */
XXBYTE_API xxbyte_status xxbyte_harbour_switch_case(const xxbyte_instruction *instruction, uint32_t index, xxbyte_harbour_case *info);

/* Detached local index (< table_count) of pushblock / pushblocklarge, or
 * static index of threadstatics. */
XXBYTE_API xxbyte_status xxbyte_harbour_table_entry(const xxbyte_instruction *instruction, uint32_t index, uint32_t *value);

/* Mode name "harbour3"; NULL for an invalid mode. */
XXBYTE_API const char *xxbyte_harbour_mode_name(uint32_t mode);
XXBYTE_API xxbyte_status xxbyte_harbour_mode_from_name(const char *name, uint32_t *mode);

/*
 * Container listing. xxbyte_disasm_file(XXBYTE_FAMILY_HARBOUR, ...) reads
 *   - an HRB file (magic "\xC0HRB", version 2): the symbol table (name,
 *     scope flags, kind: local function, external, deferred), then every
 *     function under a "; function NAME (offset 0xN, N bytes)" header with
 *     its p-code, the symbol operands followed by " ; NAME" comments;
 *   - any other file (a Harbour-built executable or library, .o, .exe,
 *     .dll, ELF, PE, Mach-O): the p-code functions found by a scan, at
 *     their file offsets. A function is listed when it starts with a frame
 *     (frame, vframe, largeframe, largevframe, sframe), modulename or
 *     statics, looks like compiler output (no frame further in, a module
 *     name with a ':', the second p-code one the compiler puts there,
 *     at least 12 bytes without line numbers), decodes without a gap up to endproc, its blocks nest and close, and
 *     every jump lands on an instruction of it. Symbol names are not known
 *     there (the symbol tables of executables hold pointers). Functions that start with a line number (and
 *     no frame) are not looked for, and data that happens to look like a
 *     frame in front of real p-code can give a few bytes of false start.
 * Addresses are offsets in the function (HRB) or in the file (scan).
 */

#ifdef __cplusplus
}
#endif

#endif
