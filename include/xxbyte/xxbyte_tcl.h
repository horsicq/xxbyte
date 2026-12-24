/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_TCL_H
#define XXBYTE_XXBYTE_TCL_H

#include "xxbyte_common.h"
#include "xxbyte_xxfc.h"

#if !XXBYTE_USE_TCL
#error "the Tcl bytecode decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Tcl bytecode: the instructions of Tcl's bytecode engine (tclExecute.c),
 * as the compiler of Tcl 8.6 or 9.0 leaves them in a ByteCode structure.
 * One instruction is an opcode byte and its operands; 4-byte operands are
 * big-endian (TclGetInt4AtPtr). Opcode numbers differ between 8.6 and 9.0
 * (9.0 drops lor, land, callBuiltinFunc1, callFunc1, foreach_start4,
 * foreach_step4 and dictDone and adds dictGetDef, strlt, strgt, strle,
 * strge, lreplace4, constImm and constStk); the instruction table of each
 * mode is the library's own (TclGetInstructionTable of libtcl 8.6.15/8.6.18
 * and 9.0.4), so every opcode both releases define decodes. Tcl 8.5 and
 * earlier are not supported (no oracle was available).
 *
 * Modes: XXBYTE_TCL_MODE_86 (0x0806) and XXBYTE_TCL_MODE_90 (0x0900, the
 * default), (major << 8) | minor.
 *
 * Mnemonics are the instruction table's names ("push1", "jumpTrue4",
 * "foreach_start"); id is a family-wide number for the name (the same in
 * both modes). Text follows tcl::unsupported::disassemble, without the
 * "(pc) " prefix, operands separated by single spaces:
 *   INT1, INT4      IMMEDIATE, SIGNED | XXBYTE_TCL_OPERAND_FLAG_PLUS:
 *                   "+1", "-5", "+0"
 *   UINT1, UINT4    IMMEDIATE: "2"; a UINT4 >= 2^31 prints as Tcl 8.6
 *                   prints it, sign-extended to 64 bits
 *                   ("18446744073709551615" for 0xFFFFFFFF), and as an
 *                   unsigned 32-bit number in 9.0 ("4294967295"); value is
 *                   the raw unsigned field
 *   IDX4            IMMEDIATE, SIGNED | XXBYTE_TCL_OPERAND_FLAG_END: the
 *                   encoded list index: "0", "-1", "end" (-2), "end-1"
 *                   (-3), "end-N" (-2 - N)
 *   LVT1, LVT4      INDEX XXBYTE_INDEX_LOCAL: "%v3", the compiled local
 *   AUX4            INDEX XXBYTE_TCL_INDEX_AUX: "0", the aux data item
 *   OFFSET1, OFFSET4 BRANCH: value is address + offset; the text is the
 *                   signed offset, "+13" / "-9" (extra holds it too)
 *   LIT1, LIT4      INDEX XXBYTE_INDEX_CONSTANT: "0", the literal
 *   SCLS1           IMMEDIATE | XXBYTE_TCL_OPERAND_FLAG_CLASS: the string
 *                   class of "string is" ("alnum" .. "xdigit"); a class
 *                   number above 12 is rejected (the VM indexes a 13-entry
 *                   table with it)
 * The comment the disassembler adds after the operands follows a tab:
 * "\t# pc 45" for jumps (the target as a 32-bit unsigned number),
 * "\t# next cmd at pc 19, 1 cmds start here" for startCommand and, when the
 * instruction was decoded with a context, "\t# \"puts\"" for a literal and
 * "\t# var \"x\"" or "\t# temp var 16" for a local (strings printed as the
 * disassembler prints them: at most as many output characters as the
 * string has bytes in Tcl's internal UTF-8, and 40, then "..."; '"' and
 * \f \n \r \t \v escaped, other characters below 0x20 or from 0x7F as
 * \uXXXX or \UXXXXXXXX). A resolver that names an INDEX or BRANCH operand
 * replaces the operand text (the comment stays).
 *
 * Decode context (xxbyte_decode_ex, xxbyte_disasm_buf_ex): a const
 * xxbyte_tcl_context *, the literals, compiled locals and aux data of the
 * ByteCode. With one, a literal, local or aux index past its table is
 * rejected (XXBYTE_STATUS_INVALID_INSTRUCTION), LIT, LVT and AUX operands
 * get the context pointer in extra (keep the context alive while using
 * the instruction) and a jumpTable whose aux item is a jump table gets
 * group XXBYTE_GROUP_SWITCH, table_count = the number of cases and
 * table_offset 0 (the table is not inline); xxbyte_switch_entry gives
 * the case index as key (the string is
 * xxbyte_tcl_jump_entry's) and the absolute target, address + the case's
 * offset. Without a context every index decodes and jumpTable has no
 * table.
 *
 * Groups: jump1/jump4 JUMP | STOP; jumpTrue*, jumpFalse* and
 * returnCodeBranch CONDITIONAL; jumpTable SWITCH (with a jump table, see
 * above: a value that matches no case falls through); done, returnImm and
 * returnStk RETURN | STOP; tailcall CALL | RETURN | STOP; invokeStk1,
 * invokeStk4, invokeExpanded, invokeReplace, evalStk, exprStk, tclooNext,
 * tclooNextClass, yield and yieldToInvoke CALL; syntax, break and continue
 * THROW | STOP (they raise an error, TCL_BREAK or TCL_CONTINUE that the
 * enclosing exception range handles).
 */
#define XXBYTE_TCL_MODE_86 0x0806u
#define XXBYTE_TCL_MODE_90 0x0900u
#define XXBYTE_TCL_MODE_DEFAULT XXBYTE_TCL_MODE_90

#define XXBYTE_TCL_INDEX_AUX (XXBYTE_INDEX_FAMILY_FIRST + 0)

#define XXBYTE_TCL_OPERAND_FLAG_PLUS 0x1000u  /* printed with a sign */
#define XXBYTE_TCL_OPERAND_FLAG_END 0x2000u   /* an encoded list index (IDX4) */
#define XXBYTE_TCL_OPERAND_FLAG_CLASS 0x4000u /* a string class (SCLS1) */

/* Operand types of the instruction table (InstOperandType). */
#define XXBYTE_TCL_OPERAND_NONE 0u
#define XXBYTE_TCL_OPERAND_INT1 1u
#define XXBYTE_TCL_OPERAND_INT4 2u
#define XXBYTE_TCL_OPERAND_UINT1 3u
#define XXBYTE_TCL_OPERAND_UINT4 4u
#define XXBYTE_TCL_OPERAND_IDX4 5u
#define XXBYTE_TCL_OPERAND_LVT1 6u
#define XXBYTE_TCL_OPERAND_LVT4 7u
#define XXBYTE_TCL_OPERAND_AUX4 8u
#define XXBYTE_TCL_OPERAND_OFFSET1 9u
#define XXBYTE_TCL_OPERAND_OFFSET4 10u
#define XXBYTE_TCL_OPERAND_LIT1 11u
#define XXBYTE_TCL_OPERAND_LIT4 12u
#define XXBYTE_TCL_OPERAND_SCLS1 13u

#define XXBYTE_TCL_STACK_VARIABLE (-128) /* the effect depends on an operand */

typedef struct xxbyte_tcl_opcode_info {
    const char *name;
    uint32_t id;
    uint32_t size;            /* bytes, opcode included */
    int32_t stack_effect;     /* XXBYTE_TCL_STACK_VARIABLE when variable */
    uint32_t operand_count;   /* 0..2 */
    uint32_t operand_type[2]; /* XXBYTE_TCL_OPERAND_* */
} xxbyte_tcl_opcode_info;

/* Instruction table entry of opcode in mode; XXBYTE_STATUS_INVALID_INSTRUCTION
 * for an opcode the mode does not define. */
XXBYTE_API xxbyte_status xxbyte_tcl_opcode_info_get(uint32_t mode, uint32_t opcode, xxbyte_tcl_opcode_info *info);
/* Opcode of a mnemonic in mode (case-sensitive, as Tcl spells them), or -1. */
XXBYTE_API int32_t xxbyte_tcl_opcode_from_name(uint32_t mode, const char *name);
/* The 13 string class names ("alnum" .. "xdigit"); NULL past them. */
XXBYTE_API const char *xxbyte_tcl_class_name(uint32_t index);
/* "8.6" / "9.0"; NULL for an invalid mode. */
XXBYTE_API const char *xxbyte_tcl_mode_name(uint32_t mode);
/* Accepts "8.6", "86", "tcl86", "9.0", "90", "tcl90". */
XXBYTE_API xxbyte_status xxbyte_tcl_mode_from_name(const char *name, uint32_t *mode);

/* A counted UTF-8 string (Tcl strings may hold NUL). */
typedef struct xxbyte_tcl_string {
    const char *data;
    uint32_t size;
} xxbyte_tcl_string;

/* A compiled local: flags as the disassembler lists them ("scalar, arg"),
 * name empty for a temporary. */
typedef struct xxbyte_tcl_local {
    xxbyte_tcl_string flags;
    xxbyte_tcl_string name;
} xxbyte_tcl_local;

typedef struct xxbyte_tcl_jump_entry {
    xxbyte_tcl_string key;
    int32_t offset; /* from the jumpTable instruction */
} xxbyte_tcl_jump_entry;

#define XXBYTE_TCL_AUX_JUMPTABLE 1u   /* JumptableInfo: switch -exact */
#define XXBYTE_TCL_AUX_FOREACH 2u     /* NewForeachInfo: foreach, lmap */
#define XXBYTE_TCL_AUX_DICT_UPDATE 4u /* DictUpdateInfo: dict update, dict with */

typedef struct xxbyte_tcl_aux {
    uint32_t type;                        /* XXBYTE_TCL_AUX_* */
    uint32_t count;                       /* cases, foreach lists, or variables */
    const xxbyte_tcl_jump_entry *entries; /* JUMPTABLE: count cases, in the table's order */
    int32_t jump_offset;                  /* FOREACH: the loop's backward jump */
    const uint32_t *list_sizes;           /* FOREACH: variables per list */
    const uint32_t *slots;                /* FOREACH: the lists' variables, concatenated;
                                             DICT_UPDATE: count variables */
} xxbyte_tcl_aux;

/* The decode context: the tables of one ByteCode. */
typedef struct xxbyte_tcl_context {
    const xxbyte_tcl_string *literals;
    uint32_t literal_count;
    const xxbyte_tcl_local *locals;
    uint32_t local_count;
    const xxbyte_tcl_aux *aux;
    uint32_t aux_count;
} xxbyte_tcl_context;

/* Case index of a jumpTable decoded with a context (see above). */
XXBYTE_API xxbyte_status xxbyte_tcl_jump_entry_get(const xxbyte_instruction *instruction, uint32_t index, xxbyte_tcl_jump_entry *entry);

/*
 * Container: the xxbyte "TclBC" dump of compiled units, written by
 * tools/tcl/tcl_dump.tcl (Tcl keeps bytecode in memory only; TclPro's
 * .tbc files are not read). Little-endian:
 *   magic "TclBC\r\n\x1A", u16 version 1, u16 mode, u32 unit count, then
 *   per unit u32 size and: u8 kind (0 script, 1 proc, 2 lambda,
 *   3 method), 3 zero bytes, str name, str namespace, u32 code size + code, u32 count + str
 *   literals, u32 count + locals (str flags, str name), u32 count +
 *   exception ranges (u8 type 0 loop / 1 catch, 3 zero bytes, u32 level,
 *   from, to (inclusive), continue (0xFFFFFFFF for a catch), break or
 *   catch target), u32 count + aux items (u8 type, 3 zero bytes; jump
 *   table: u32 count, count * (str key, i32 offset); foreach: i32 jump
 *   offset, u32 lists, per list u32 count + u32 slots; dict update: u32
 *   count + u32 slots), u32 count + command locations (u32 code from,
 *   code to, source from, source to (inclusive), str command text), str
 *   source, u32 stack depth, u32 exception depth.
 *   str = u32 byte count + UTF-8 bytes. Source offsets count bytes of
 *   the interpreter's string representation, as the ByteCode does (NUL
 *   2 bytes, a character above U+FFFF 6 bytes in 8.6 and 4 in 9.0).
 */
#define XXBYTE_TCL_UNIT_SCRIPT 0u
#define XXBYTE_TCL_UNIT_PROC 1u
#define XXBYTE_TCL_UNIT_LAMBDA 2u
#define XXBYTE_TCL_UNIT_METHOD 3u /* a TclOO method */

typedef struct xxbyte_tcl_range {
    uint32_t type; /* 0 loop, 1 catch */
    uint32_t level;
    uint32_t from;
    uint32_t to;
    uint32_t continue_target; /* loops */
    uint32_t target;          /* break (loop) or catch target */
} xxbyte_tcl_range;

typedef struct xxbyte_tcl_command {
    uint32_t code_from;
    uint32_t code_to;
    uint32_t source_from;
    uint32_t source_to;
    xxbyte_tcl_string text;
} xxbyte_tcl_command;

typedef struct xxbyte_tcl_unit {
    uint32_t kind; /* XXBYTE_TCL_UNIT_* */
    xxbyte_tcl_string name;
    xxbyte_tcl_string name_space;
    const uint8_t *code;
    uint32_t code_size;
    xxbyte_tcl_context context;
    const xxbyte_tcl_range *ranges;
    uint32_t range_count;
    const xxbyte_tcl_command *commands;
    uint32_t command_count;
    xxbyte_tcl_string source;
    uint32_t stack_depth;
    uint32_t except_depth;
} xxbyte_tcl_unit;

typedef struct xxbyte_tcl_file xxbyte_tcl_file;

/* Parses a TclBC container; the file borrows data (keep it alive). Returns
 * XXBYTE_STATUS_INVALID_INSTRUCTION for a malformed or unknown container,
 * _TRUNCATED when it is cut short, _UNSUPPORTED_MODE for a mode other than
 * 8.6 and 9.0. */
XXBYTE_API xxbyte_status xxbyte_tcl_parse_file(const uint8_t *data, size_t size, xxbyte_tcl_file **file);
XXBYTE_API void xxbyte_tcl_free_file(xxbyte_tcl_file *file);
XXBYTE_API uint32_t xxbyte_tcl_file_mode(const xxbyte_tcl_file *file);
XXBYTE_API uint32_t xxbyte_tcl_file_unit_count(const xxbyte_tcl_file *file);
XXBYTE_API const xxbyte_tcl_unit *xxbyte_tcl_file_unit(const xxbyte_tcl_file *file, uint32_t index);

/*
 * Lists a unit as tcl::unsupported::disassemble prints it, for the code
 * given (normally unit->code): a "ByteCode" line with the unit's kind and
 * name (where Tcl prints addresses), the source, the counts (without the
 * code/src ratio), for procs and lambdas the compiled locals, the
 * exception ranges, the command table and then every instruction as
 * "    (pc) text" with the command headers before them and the aux data
 * of AUX4 operands on the next line ("\t\t[\"a\"->pc 10, ...]",
 * "\t\t[jumpOffset=-14, vars=[%v4,%v5],[%v6]]", "\t\t[%v9, %v10]").
 * Code that does not decode lists as "    (pc) db 0xNN" lines.
 */
XXBYTE_API xxbyte_status xxbyte_tcl_list_unit(uint32_t mode, const xxbyte_tcl_unit *unit, const uint8_t *code, size_t code_size, xx_buf_t *out);

/*
 * xxbyte_disasm_file(XXBYTE_FAMILY_TCL, ...) lists every unit of a TclBC
 * container with xxbyte_tcl_list_unit, separated by blank lines, in the
 * container's mode (XXBYTE_MODE_AUTO) or the mode given.
 */

#ifdef __cplusplus
}
#endif

#endif
