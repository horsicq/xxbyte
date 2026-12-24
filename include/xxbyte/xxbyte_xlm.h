/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_XLM_H
#define XXBYTE_XXBYTE_XLM_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_XLM
#error "the Excel 4.0 macro (XLM) formula decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Excel 4.0 macros (XLM): the parsed formulas of the cells of a macro sheet
 * in a BIFF8 workbook (Excel 97-2003 .xls). A formula is stored as a token
 * stream in reverse Polish order ([MS-XLS] 2.5.198, "Rgce"): each token
 * ("Ptg") starts with one byte, 0x01-0x1F for operators and constants and
 * 0x20-0x7F for operands and functions, whose bits 5-6 give the token's
 * class (0x2_ reference, 0x4_ value, 0x6_ array: "ptgRef", "ptgRefV",
 * "ptgRefA"). One decoded instruction is one token; tokens are byte
 * aligned and little-endian.
 *
 * Mode: XXBYTE_XLM_MODE_BIFF8 (the only one; Excel 97 and later).
 *
 * Mnemonics are the [MS-XLS] token names with the "Ptg" prefix written
 * "ptg" ("ptgStr", "ptgFuncVarV", "ptgArea3dA"); ptgAttr tokens are named
 * after their type ("ptgAttrSemi", "ptgAttrIf", "ptgAttrChoose",
 * "ptgAttrGoto", "ptgAttrSum", "ptgAttrBaxcel", "ptgAttrBaxcelSemi",
 * "ptgAttrSpace", "ptgAttrSpaceSemi") and the ptgExtend tokens BIFF8 formulas use after
 * theirs ("ptgList", "ptgSxName"). Opcodes: the token byte, (0x19 << 8) |
 * attribute type for ptgAttr and (0x18 << 8) | eptg for ptgExtend.
 *
 * Operands:
 *   ptgInt, ptgBool, ptgErr   IMMEDIATE ("1", "TRUE", "#DIV/0!")
 *   ptgNum                    FLOAT, 8 bytes
 *   ptgStr                    BYTES (the characters: 8-bit, or UTF-16LE
 *                             with XXBYTE_XLM_OPERAND_FLAG_UTF16), printed
 *                             as an Excel string literal: quotes doubled,
 *                             control characters "\xNN", lone surrogates
 *                             "\uNNNN", the rest as UTF-8 (8-bit
 *                             characters are Latin-1). The token text also
 *                             doubles backslashes and puts "u" before a
 *                             UTF-16 string (u"calc"), so that it reads
 *                             back exactly (xxasm); the formula text does
 *                             neither
 *   ptgFunc                   INDEX XXBYTE_XLM_INDEX_FUNCTION, the Ftab
 *                             function number, printed by name ("SIN")
 *   ptgFuncVar                IMMEDIATE argument count (with
 *                             XXBYTE_XLM_OPERAND_FLAG_PROMPT for fPrompt),
 *                             then INDEX _FUNCTION (Ftab) or _COMMAND
 *                             (Cetab, macro-sheet commands: "ALERT")
 *   ptgName                   INDEX _NAME, the 1-based defined-name index
 *   ptgNameX                  INDEX _EXTERN_SHEET (ixti), INDEX _NAME
 *   cell references           IMMEDIATE row and column, 0-based, with
 *                             XXBYTE_XLM_OPERAND_FLAG_RELATIVE when the
 *                             part is relative: ptgRef "$A$1" / "A1",
 *                             ptgArea "A1:$B$2" (row, column, row, column),
 *                             ptgRef3d and ptgArea3d after an INDEX
 *                             _EXTERN_SHEET ("xti_1!$A$1"; the resolver
 *                             may name it). ptgRefN and ptgAreaN (shared
 *                             formulas) hold offsets for the relative
 *                             parts (SIGNED) and print in R1C1 notation,
 *                             "R[-1]C2"
 *   ptgExp, ptgTbl            IMMEDIATE row and column of the shared or
 *                             table formula, "R1C1"
 *   ptgMemArea/Err/NoMem/Func IMMEDIATE size in bytes of the subexpression
 *                             that follows
 *   ptgAttrIf/Goto/Sum/Semi   IMMEDIATE 16-bit argument (jump offsets in
 *   /Baxcel                   bytes for If and Goto)
 *   ptgAttrChoose             IMMEDIATE count; a table of count + 1
 *                             16-bit jump offsets (table_count,
 *                             table_offset; xxbyte_xlm_choose_entry)
 *   ptgAttrSpace/SpaceSemi    IMMEDIATE space type, IMMEDIATE count
 *   ptgList                   INDEX _EXTERN_SHEET, IMMEDIATE flags,
 *                             IMMEDIATE table, IMMEDIATE first and last
 *                             column
 *   ptgSxName                 INDEX _SX_NAME
 * Groups: functions and commands are CALL; GOTO is JUMP | STOP, RETURN and
 * HALT are RETURN | STOP (macro control flow).
 */
#define XXBYTE_XLM_MODE_BIFF8 8u
#define XXBYTE_XLM_MODE_DEFAULT XXBYTE_XLM_MODE_BIFF8

#define XXBYTE_XLM_INDEX_FUNCTION (XXBYTE_INDEX_FAMILY_FIRST + 0)
#define XXBYTE_XLM_INDEX_COMMAND (XXBYTE_INDEX_FAMILY_FIRST + 1)
#define XXBYTE_XLM_INDEX_NAME (XXBYTE_INDEX_FAMILY_FIRST + 2)
#define XXBYTE_XLM_INDEX_EXTERN_SHEET (XXBYTE_INDEX_FAMILY_FIRST + 3)
#define XXBYTE_XLM_INDEX_SX_NAME (XXBYTE_INDEX_FAMILY_FIRST + 4)

#define XXBYTE_XLM_OPERAND_FLAG_RELATIVE 0x1000u
#define XXBYTE_XLM_OPERAND_FLAG_PROMPT 0x2000u
#define XXBYTE_XLM_OPERAND_FLAG_UTF16 0x4000u

/* Function (Ftab, command = 0) or command (Cetab, command = 1) name, or NULL. */
XXBYTE_API const char *xxbyte_xlm_function_name(uint32_t number, int command);
/* Function or command number of a name, case-insensitive; -1 when unknown. */
XXBYTE_API int32_t xxbyte_xlm_function_from_name(const char *name, int command);
/*
 * Parameter counts of a function as [MS-XLS] gives them (Ftab only):
 * minimum and maximum, the maximum 255 when it is not bounded. Returns 0
 * for an unknown number. ptgFunc is used only for functions with a fixed
 * count (minimum == maximum).
 */
XXBYTE_API int xxbyte_xlm_function_params(uint32_t number, uint32_t *min_params, uint32_t *max_params);

/* Jump offset index (0 .. count) of a ptgAttrChoose table. */
XXBYTE_API xxbyte_status xxbyte_xlm_choose_entry(const xxbyte_instruction *instruction, uint32_t index, uint32_t *offset);

/*
 * Names for the formula text: defined names by 1-based index (ptgName,
 * ptgNameX) and sheet names by XTI index (ptgRef3d, ptgArea3d, ptgNameX).
 * Missing entries print as "name_N" and "xti_N".
 */
typedef struct xxbyte_xlm_names {
    const char *const *names;
    uint32_t name_count;
    const char *const *sheets;
    uint32_t sheet_count;
} xxbyte_xlm_names;

/*
 * The formula of a token stream as Excel shows it, without the leading
 * "=": "EXEC(\"calc\")", "IF(A1>2,GOTO(R5C1),HALT())". row and col are the
 * 0-based cell of the formula (unused for now: every reference prints in
 * the notation of its token). names may be NULL.
 *
 * Writes at most capacity - 1 characters and a terminator to text (text may
 * be NULL when capacity is 0) and stores the full length in *length.
 * Returns XXBYTE_STATUS_OK, or XXBYTE_STATUS_INVALID_INSTRUCTION /
 * _TRUNCATED when a token does not decode, or the stack does not balance
 * (the text then holds what could be rendered, with "?" for a missing
 * operand).
 */
XXBYTE_API xxbyte_status xxbyte_xlm_formula(uint32_t mode, const uint8_t *rgce, size_t size, uint32_t row, uint32_t col, const xxbyte_xlm_names *names,
                                            char *text, size_t capacity, size_t *length);

/* Mode name "biff8"; NULL for an invalid mode. */
XXBYTE_API const char *xxbyte_xlm_mode_name(uint32_t mode);
XXBYTE_API xxbyte_status xxbyte_xlm_mode_from_name(const char *name, uint32_t *mode);

/*
 * Container listing. xxbyte_disasm_file(XXBYTE_FAMILY_XLM, ...) lists the
 * Excel 4.0 macros of a BIFF8 workbook (an OLE compound file with a
 * "Workbook" stream): the sheets (with their type and visibility, so
 * hidden and very hidden macro sheets show), the defined names with their
 * formulas (Auto_Open and the other built-in names by name), and for every
 * macro sheet each FORMULA cell as "R1C1 =formula" followed by its tokens.
 * A workbook with a FILEPASS record (encrypted or XOR-obfuscated) is
 * reported as such and not listed.
 */

#ifdef __cplusplus
}
#endif

#endif
