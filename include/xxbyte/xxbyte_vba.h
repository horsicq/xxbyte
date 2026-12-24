/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_VBA_H
#define XXBYTE_XXBYTE_VBA_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_VBA
#error "the VBA p-code decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * VBA p-code: the compiled form of Office macros, kept in the performance
 * cache at the start of every module stream of a VBA project (MS-OVBA
 * 2.3.4.3 describes the stream; the p-code itself is undocumented). The
 * cache is version-specific: Office ignores it and recompiles the source
 * when the version does not match, so p-code and source can disagree.
 *
 * Every instruction starts with a 16-bit opcode word: the low 10 bits
 * select the opcode, whose numbering differs between VBA versions, and the
 * high 6 bits are the op type (a type-declaration character, Dim scope
 * flags, Coerce target type and so on; xxbyte_vba_op_type). Operands
 * follow in 16- and 32-bit words, and instructions stay 2-byte aligned.
 * The byte order is little-endian except in Office for the PowerPC Mac;
 * add XXBYTE_VBA_MODE_BIG_ENDIAN for those.
 *
 * Modes: XXBYTE_VBA_MODE_VBA3 (Excel 5 / Office 95), _VBA5 (Office 97 and
 * Office 98 Mac), _VBA6 (Office 2000 to 2007 and Office 2001 / 2004 Mac),
 * _VBA7 (32-bit Office 2010 and later) and _VBA7_64 (64-bit Office 2010
 * and later). VBA6 and VBA7 share opcodes but number project identifiers
 * differently; 64-bit VBA7 renumbers the opcodes and widens the context
 * operand. The default mode is _VBA7.
 */
#define XXBYTE_VBA_MODE_VBA3 3u
#define XXBYTE_VBA_MODE_VBA5 5u
#define XXBYTE_VBA_MODE_VBA6 6u
#define XXBYTE_VBA_MODE_VBA7 7u
#define XXBYTE_VBA_MODE_64BIT 0x100u
#define XXBYTE_VBA_MODE_VBA7_64 (XXBYTE_VBA_MODE_VBA7 | XXBYTE_VBA_MODE_64BIT)
#define XXBYTE_VBA_MODE_BIG_ENDIAN 0x200u
#define XXBYTE_VBA_MODE_DEFAULT XXBYTE_VBA_MODE_VBA7

/*
 * Operands, in encoding order:
 *   identifiers      INDEX XXBYTE_VBA_INDEX_IDENTIFIER, value = the 16-bit
 *                    identifier code. Codes below 0x200 are built-in names
 *                    (keywords and operators, "Len", "Shell", "&"); the
 *                    rest index the project's identifier table in the
 *                    _VBA_PROJECT stream and print as "id_0204" unless the
 *                    resolver names them
 *   16-bit values    IMMEDIATE, unsigned, "0x0004"; the Open statement's
 *                    mode word carries XXBYTE_VBA_OPERAND_FLAG_OPEN_MODE and
 *                    prints as "(For Binary Access Read Lock Write)"
 *   object table     INDEX XXBYTE_VBA_INDEX_OBJECT, a 16-bit offset into
 *                    the module's object table, "imp_0010"
 *   indirect table   INDEX XXBYTE_VBA_INDEX_FUNCTION, _VARIABLE, _RECORD,
 *                    _TYPE or _CONTEXT, a 32-bit offset into the module's
 *                    indirect table, "func_00000058". A variable operand
 *                    is followed by a 16-bit IMMEDIATE when op-type bit 0x10
 *                    is set, and a context operand by a 32-bit IMMEDIATE in
 *                    64-bit VBA7
 *   inline data      a 16-bit IMMEDIATE byte count, then a BYTES operand
 *                    (value = offset from the opcode word, size = count),
 *                    padded to an even length: string literals and comments
 *                    (LitStr, Rem, QuoteRem, Reparse) print as "..." text
 *                    with bytes 80-FF read as Latin-1 and control
 *                    characters escaped as \xNN (the resolver is called for
 *                    this BYTES operand too and may supply the whole quoted
 *                    text, for example decoded with the project's code
 *                    page, as the container listing does); LineCont prints the raw
 *                    bytes; OnGoto and OnGosub hold a table (table_count,
 *                    table_offset) of 16-bit identifier codes (the labels),
 *                    read with xxbyte_vba_list_entry
 * The op type prints the way pcodedmp prints it: a prefix in parentheses
 * ("Coerce (Lng)", "Dim (Public Const)", "ArgsCall (Call) Shell 0x0001",
 * "LitVarSpecial (True)", "Redim (Preserve) ...", "OnError (Resume Next)")
 * or a type-declaration suffix on the first identifier ("Ld Len$"). With
 * XXBYTE_FORMAT_EXACT the formatter prints the op type as "/0x08" after the
 * mnemonic (also when it is 0, which marks the exact form), every identifier as "id_XXXX" and the inline
 * data of every instruction as hex bytes, and does not call the resolver,
 * so the text encodes every bit of the instruction.
 */
#define XXBYTE_VBA_INDEX_IDENTIFIER (XXBYTE_INDEX_FAMILY_FIRST + 0)
#define XXBYTE_VBA_INDEX_OBJECT (XXBYTE_INDEX_FAMILY_FIRST + 1)
#define XXBYTE_VBA_INDEX_FUNCTION (XXBYTE_INDEX_FAMILY_FIRST + 2)
#define XXBYTE_VBA_INDEX_VARIABLE (XXBYTE_INDEX_FAMILY_FIRST + 3)
#define XXBYTE_VBA_INDEX_RECORD (XXBYTE_INDEX_FAMILY_FIRST + 4)
#define XXBYTE_VBA_INDEX_TYPE (XXBYTE_INDEX_FAMILY_FIRST + 5)
#define XXBYTE_VBA_INDEX_CONTEXT (XXBYTE_INDEX_FAMILY_FIRST + 6)

#define XXBYTE_VBA_OPERAND_FLAG_OPEN_MODE 0x1000u
#define XXBYTE_VBA_OPERAND_FLAG_LENGTH 0x2000u /* byte count of the inline data */

/* Operand kinds of the opcode table (xxbyte_vba_opcode_operands). */
enum {
    XXBYTE_VBA_KIND_NONE = 0,
    XXBYTE_VBA_KIND_NAME,
    XXBYTE_VBA_KIND_IMM,
    XXBYTE_VBA_KIND_OPEN_MODE,
    XXBYTE_VBA_KIND_OBJECT,
    XXBYTE_VBA_KIND_FUNCTION,
    XXBYTE_VBA_KIND_VARIABLE,
    XXBYTE_VBA_KIND_RECORD,
    XXBYTE_VBA_KIND_TYPE,
    XXBYTE_VBA_KIND_CONTEXT,
    XXBYTE_VBA_KIND_STRING,
    XXBYTE_VBA_KIND_LABELS,
    XXBYTE_VBA_KIND_BYTES
};
#define XXBYTE_VBA_MAX_KINDS 4u

/* BEGIN GENERATED IDS (tools/vba/generate_tables.py) */
enum {
    XXBYTE_VBA_ID_INVALID = 0,
    XXBYTE_VBA_ID_IMP = 1,
    XXBYTE_VBA_ID_EQV = 2,
    XXBYTE_VBA_ID_XOR = 3,
    XXBYTE_VBA_ID_OR = 4,
    XXBYTE_VBA_ID_AND = 5,
    XXBYTE_VBA_ID_EQ = 6,
    XXBYTE_VBA_ID_NE = 7,
    XXBYTE_VBA_ID_LE = 8,
    XXBYTE_VBA_ID_GE = 9,
    XXBYTE_VBA_ID_LT = 10,
    XXBYTE_VBA_ID_GT = 11,
    XXBYTE_VBA_ID_ADD = 12,
    XXBYTE_VBA_ID_SUB = 13,
    XXBYTE_VBA_ID_MOD = 14,
    XXBYTE_VBA_ID_IDIV = 15,
    XXBYTE_VBA_ID_MUL = 16,
    XXBYTE_VBA_ID_DIV = 17,
    XXBYTE_VBA_ID_CONCAT = 18,
    XXBYTE_VBA_ID_LIKE = 19,
    XXBYTE_VBA_ID_PWR = 20,
    XXBYTE_VBA_ID_IS = 21,
    XXBYTE_VBA_ID_NOT = 22,
    XXBYTE_VBA_ID_UMI = 23,
    XXBYTE_VBA_ID_FNABS = 24,
    XXBYTE_VBA_ID_FNFIX = 25,
    XXBYTE_VBA_ID_FNINT = 26,
    XXBYTE_VBA_ID_FNSGN = 27,
    XXBYTE_VBA_ID_FNLEN = 28,
    XXBYTE_VBA_ID_FNLENB = 29,
    XXBYTE_VBA_ID_PAREN = 30,
    XXBYTE_VBA_ID_SHARP = 31,
    XXBYTE_VBA_ID_LDLHS = 32,
    XXBYTE_VBA_ID_LD = 33,
    XXBYTE_VBA_ID_MEMLD = 34,
    XXBYTE_VBA_ID_DICTLD = 35,
    XXBYTE_VBA_ID_INDEXLD = 36,
    XXBYTE_VBA_ID_ARGSLD = 37,
    XXBYTE_VBA_ID_ARGSMEMLD = 38,
    XXBYTE_VBA_ID_ARGSDICTLD = 39,
    XXBYTE_VBA_ID_ST = 40,
    XXBYTE_VBA_ID_MEMST = 41,
    XXBYTE_VBA_ID_DICTST = 42,
    XXBYTE_VBA_ID_INDEXST = 43,
    XXBYTE_VBA_ID_ARGSST = 44,
    XXBYTE_VBA_ID_ARGSMEMST = 45,
    XXBYTE_VBA_ID_ARGSDICTST = 46,
    XXBYTE_VBA_ID_SET = 47,
    XXBYTE_VBA_ID_MEMSET = 48,
    XXBYTE_VBA_ID_DICTSET = 49,
    XXBYTE_VBA_ID_INDEXSET = 50,
    XXBYTE_VBA_ID_ARGSSET = 51,
    XXBYTE_VBA_ID_ARGSMEMSET = 52,
    XXBYTE_VBA_ID_ARGSDICTSET = 53,
    XXBYTE_VBA_ID_MEMLDWITH = 54,
    XXBYTE_VBA_ID_DICTLDWITH = 55,
    XXBYTE_VBA_ID_ARGSMEMLDWITH = 56,
    XXBYTE_VBA_ID_ARGSDICTLDWITH = 57,
    XXBYTE_VBA_ID_MEMSTWITH = 58,
    XXBYTE_VBA_ID_DICTSTWITH = 59,
    XXBYTE_VBA_ID_ARGSMEMSTWITH = 60,
    XXBYTE_VBA_ID_ARGSDICTSTWITH = 61,
    XXBYTE_VBA_ID_MEMSETWITH = 62,
    XXBYTE_VBA_ID_DICTSETWITH = 63,
    XXBYTE_VBA_ID_ARGSMEMSETWITH = 64,
    XXBYTE_VBA_ID_ARGSDICTSETWITH = 65,
    XXBYTE_VBA_ID_ARGSCALL = 66,
    XXBYTE_VBA_ID_ARGSMEMCALL = 67,
    XXBYTE_VBA_ID_ARGSMEMCALLWITH = 68,
    XXBYTE_VBA_ID_ARGSARRAY = 69,
    XXBYTE_VBA_ID_ASSERT = 70,
    XXBYTE_VBA_ID_BOS = 71,
    XXBYTE_VBA_ID_BOSIMPLICIT = 72,
    XXBYTE_VBA_ID_BOL = 73,
    XXBYTE_VBA_ID_LDADDRESSOF = 74,
    XXBYTE_VBA_ID_MEMADDRESSOF = 75,
    XXBYTE_VBA_ID_CASE = 76,
    XXBYTE_VBA_ID_CASETO = 77,
    XXBYTE_VBA_ID_CASEGT = 78,
    XXBYTE_VBA_ID_CASELT = 79,
    XXBYTE_VBA_ID_CASEGE = 80,
    XXBYTE_VBA_ID_CASELE = 81,
    XXBYTE_VBA_ID_CASENE = 82,
    XXBYTE_VBA_ID_CASEEQ = 83,
    XXBYTE_VBA_ID_CASEELSE = 84,
    XXBYTE_VBA_ID_CASEDONE = 85,
    XXBYTE_VBA_ID_CIRCLE = 86,
    XXBYTE_VBA_ID_CLOSE = 87,
    XXBYTE_VBA_ID_CLOSEALL = 88,
    XXBYTE_VBA_ID_COERCE = 89,
    XXBYTE_VBA_ID_COERCEVAR = 90,
    XXBYTE_VBA_ID_CONTEXT = 91,
    XXBYTE_VBA_ID_DEBUG = 92,
    XXBYTE_VBA_ID_DEFTYPE = 93,
    XXBYTE_VBA_ID_DIM = 94,
    XXBYTE_VBA_ID_DIMIMPLICIT = 95,
    XXBYTE_VBA_ID_DO = 96,
    XXBYTE_VBA_ID_DOEVENTS = 97,
    XXBYTE_VBA_ID_DOUNITIL = 98,
    XXBYTE_VBA_ID_DOWHILE = 99,
    XXBYTE_VBA_ID_ELSE = 100,
    XXBYTE_VBA_ID_ELSEBLOCK = 101,
    XXBYTE_VBA_ID_ELSEIFBLOCK = 102,
    XXBYTE_VBA_ID_ELSEIFTYPEBLOCK = 103,
    XXBYTE_VBA_ID_END = 104,
    XXBYTE_VBA_ID_ENDCONTEXT = 105,
    XXBYTE_VBA_ID_ENDFUNC = 106,
    XXBYTE_VBA_ID_ENDIF = 107,
    XXBYTE_VBA_ID_ENDIFBLOCK = 108,
    XXBYTE_VBA_ID_ENDIMMEDIATE = 109,
    XXBYTE_VBA_ID_ENDPROP = 110,
    XXBYTE_VBA_ID_ENDSELECT = 111,
    XXBYTE_VBA_ID_ENDSUB = 112,
    XXBYTE_VBA_ID_ENDTYPE = 113,
    XXBYTE_VBA_ID_ENDWITH = 114,
    XXBYTE_VBA_ID_ERASE = 115,
    XXBYTE_VBA_ID_ERROR = 116,
    XXBYTE_VBA_ID_EVENTDECL = 117,
    XXBYTE_VBA_ID_RAISEEVENT = 118,
    XXBYTE_VBA_ID_ARGSMEMRAISEEVENT = 119,
    XXBYTE_VBA_ID_ARGSMEMRAISEEVENTWITH = 120,
    XXBYTE_VBA_ID_EXITDO = 121,
    XXBYTE_VBA_ID_EXITFOR = 122,
    XXBYTE_VBA_ID_EXITFUNC = 123,
    XXBYTE_VBA_ID_EXITPROP = 124,
    XXBYTE_VBA_ID_EXITSUB = 125,
    XXBYTE_VBA_ID_FNCURDIR = 126,
    XXBYTE_VBA_ID_FNDIR = 127,
    XXBYTE_VBA_ID_EMPTY0 = 128,
    XXBYTE_VBA_ID_EMPTY1 = 129,
    XXBYTE_VBA_ID_FNERROR = 130,
    XXBYTE_VBA_ID_FNFORMAT = 131,
    XXBYTE_VBA_ID_FNFREEFILE = 132,
    XXBYTE_VBA_ID_FNINSTR = 133,
    XXBYTE_VBA_ID_FNINSTR3 = 134,
    XXBYTE_VBA_ID_FNINSTR4 = 135,
    XXBYTE_VBA_ID_FNINSTRB = 136,
    XXBYTE_VBA_ID_FNINSTRB3 = 137,
    XXBYTE_VBA_ID_FNINSTRB4 = 138,
    XXBYTE_VBA_ID_FNLBOUND = 139,
    XXBYTE_VBA_ID_FNMID = 140,
    XXBYTE_VBA_ID_FNMIDB = 141,
    XXBYTE_VBA_ID_FNSTRCOMP = 142,
    XXBYTE_VBA_ID_FNSTRCOMP3 = 143,
    XXBYTE_VBA_ID_FNSTRINGVAR = 144,
    XXBYTE_VBA_ID_FNSTRINGSTR = 145,
    XXBYTE_VBA_ID_FNUBOUND = 146,
    XXBYTE_VBA_ID_FOR = 147,
    XXBYTE_VBA_ID_FOREACH = 148,
    XXBYTE_VBA_ID_FOREACHAS = 149,
    XXBYTE_VBA_ID_FORSTEP = 150,
    XXBYTE_VBA_ID_FUNCDEFN = 151,
    XXBYTE_VBA_ID_FUNCDEFNSAVE = 152,
    XXBYTE_VBA_ID_GETREC = 153,
    XXBYTE_VBA_ID_GOSUB = 154,
    XXBYTE_VBA_ID_GOTO = 155,
    XXBYTE_VBA_ID_IF = 156,
    XXBYTE_VBA_ID_IFBLOCK = 157,
    XXBYTE_VBA_ID_TYPEOF = 158,
    XXBYTE_VBA_ID_IFTYPEBLOCK = 159,
    XXBYTE_VBA_ID_IMPLEMENTS = 160,
    XXBYTE_VBA_ID_INPUT = 161,
    XXBYTE_VBA_ID_INPUTDONE = 162,
    XXBYTE_VBA_ID_INPUTITEM = 163,
    XXBYTE_VBA_ID_LABEL = 164,
    XXBYTE_VBA_ID_LET = 165,
    XXBYTE_VBA_ID_LINE = 166,
    XXBYTE_VBA_ID_LINECONT = 167,
    XXBYTE_VBA_ID_LINEINPUT = 168,
    XXBYTE_VBA_ID_LINENUM = 169,
    XXBYTE_VBA_ID_LITCY = 170,
    XXBYTE_VBA_ID_LITDATE = 171,
    XXBYTE_VBA_ID_LITDEFAULT = 172,
    XXBYTE_VBA_ID_LITDI2 = 173,
    XXBYTE_VBA_ID_LITDI4 = 174,
    XXBYTE_VBA_ID_LITDI8 = 175,
    XXBYTE_VBA_ID_LITHI2 = 176,
    XXBYTE_VBA_ID_LITHI4 = 177,
    XXBYTE_VBA_ID_LITHI8 = 178,
    XXBYTE_VBA_ID_LITNOTHING = 179,
    XXBYTE_VBA_ID_LITOI2 = 180,
    XXBYTE_VBA_ID_LITOI4 = 181,
    XXBYTE_VBA_ID_LITOI8 = 182,
    XXBYTE_VBA_ID_LITR4 = 183,
    XXBYTE_VBA_ID_LITR8 = 184,
    XXBYTE_VBA_ID_LITSMALLI2 = 185,
    XXBYTE_VBA_ID_LITSTR = 186,
    XXBYTE_VBA_ID_LITVARSPECIAL = 187,
    XXBYTE_VBA_ID_LOCK = 188,
    XXBYTE_VBA_ID_LOOP = 189,
    XXBYTE_VBA_ID_LOOPUNTIL = 190,
    XXBYTE_VBA_ID_LOOPWHILE = 191,
    XXBYTE_VBA_ID_LSET = 192,
    XXBYTE_VBA_ID_ME = 193,
    XXBYTE_VBA_ID_MEIMPLICIT = 194,
    XXBYTE_VBA_ID_MEMREDIM = 195,
    XXBYTE_VBA_ID_MEMREDIMWITH = 196,
    XXBYTE_VBA_ID_MEMREDIMAS = 197,
    XXBYTE_VBA_ID_MEMREDIMASWITH = 198,
    XXBYTE_VBA_ID_MID = 199,
    XXBYTE_VBA_ID_MIDB = 200,
    XXBYTE_VBA_ID_NAME = 201,
    XXBYTE_VBA_ID_NEW = 202,
    XXBYTE_VBA_ID_NEXT = 203,
    XXBYTE_VBA_ID_NEXTVAR = 204,
    XXBYTE_VBA_ID_ONERROR = 205,
    XXBYTE_VBA_ID_ONGOSUB = 206,
    XXBYTE_VBA_ID_ONGOTO = 207,
    XXBYTE_VBA_ID_OPEN = 208,
    XXBYTE_VBA_ID_OPTION = 209,
    XXBYTE_VBA_ID_OPTIONBASE = 210,
    XXBYTE_VBA_ID_PARAMBYVAL = 211,
    XXBYTE_VBA_ID_PARAMOMITTED = 212,
    XXBYTE_VBA_ID_PARAMNAMED = 213,
    XXBYTE_VBA_ID_PRINTCHAN = 214,
    XXBYTE_VBA_ID_PRINTCOMMA = 215,
    XXBYTE_VBA_ID_PRINTEOS = 216,
    XXBYTE_VBA_ID_PRINTITEMCOMMA = 217,
    XXBYTE_VBA_ID_PRINTITEMNL = 218,
    XXBYTE_VBA_ID_PRINTITEMSEMI = 219,
    XXBYTE_VBA_ID_PRINTNL = 220,
    XXBYTE_VBA_ID_PRINTOBJ = 221,
    XXBYTE_VBA_ID_PRINTSEMI = 222,
    XXBYTE_VBA_ID_PRINTSPC = 223,
    XXBYTE_VBA_ID_PRINTTAB = 224,
    XXBYTE_VBA_ID_PRINTTABCOMMA = 225,
    XXBYTE_VBA_ID_PSET = 226,
    XXBYTE_VBA_ID_PUTREC = 227,
    XXBYTE_VBA_ID_QUOTEREM = 228,
    XXBYTE_VBA_ID_REDIM = 229,
    XXBYTE_VBA_ID_REDIMAS = 230,
    XXBYTE_VBA_ID_REPARSE = 231,
    XXBYTE_VBA_ID_REM = 232,
    XXBYTE_VBA_ID_RESUME = 233,
    XXBYTE_VBA_ID_RETURN = 234,
    XXBYTE_VBA_ID_RSET = 235,
    XXBYTE_VBA_ID_SCALE = 236,
    XXBYTE_VBA_ID_SEEK = 237,
    XXBYTE_VBA_ID_SELECTCASE = 238,
    XXBYTE_VBA_ID_SELECTIS = 239,
    XXBYTE_VBA_ID_SELECTTYPE = 240,
    XXBYTE_VBA_ID_SETSTMT = 241,
    XXBYTE_VBA_ID_STACK = 242,
    XXBYTE_VBA_ID_STOP = 243,
    XXBYTE_VBA_ID_TYPE = 244,
    XXBYTE_VBA_ID_UNLOCK = 245,
    XXBYTE_VBA_ID_VARDEFN = 246,
    XXBYTE_VBA_ID_WEND = 247,
    XXBYTE_VBA_ID_WHILE = 248,
    XXBYTE_VBA_ID_WITH = 249,
    XXBYTE_VBA_ID_WRITECHAN = 250,
    XXBYTE_VBA_ID_CONSTFUNCEXPR = 251,
    XXBYTE_VBA_ID_LBCONST = 252,
    XXBYTE_VBA_ID_LBIF = 253,
    XXBYTE_VBA_ID_LBELSE = 254,
    XXBYTE_VBA_ID_LBELSEIF = 255,
    XXBYTE_VBA_ID_LBENDIF = 256,
    XXBYTE_VBA_ID_LBMARK = 257,
    XXBYTE_VBA_ID_ENDFORVARIABLE = 258,
    XXBYTE_VBA_ID_STARTFORVARIABLE = 259,
    XXBYTE_VBA_ID_NEWREDIM = 260,
    XXBYTE_VBA_ID_STARTWITHEXPR = 261,
    XXBYTE_VBA_ID_SETORST = 262,
    XXBYTE_VBA_ID_ENDENUM = 263,
    XXBYTE_VBA_ID_ILLEGAL = 264,
    XXBYTE_VBA_ID_COUNT = 265
};
/* END GENERATED IDS */

/* Op type: the high 6 bits of the opcode word. 0 when instruction is not a
 * decoded VBA instruction. */
XXBYTE_API uint32_t xxbyte_vba_op_type(const xxbyte_instruction *instruction);

/* Mnemonic of id (XXBYTE_VBA_ID_*), or NULL. */
XXBYTE_API const char *xxbyte_vba_mnemonic(uint32_t id);
/* Id of a mnemonic, case-insensitive; 0 when unknown. */
XXBYTE_API uint32_t xxbyte_vba_id_from_mnemonic(const char *mnemonic);
/* Operand kinds of id (XXBYTE_VBA_KIND_*, up to XXBYTE_VBA_MAX_KINDS, the
 * rest NONE). Returns the count, or 0 for an unknown id or one without
 * operands. */
XXBYTE_API uint32_t xxbyte_vba_opcode_operands(uint32_t id, uint8_t kinds[XXBYTE_VBA_MAX_KINDS]);
/* The 10-bit opcode of id in mode, or -1 when mode has no such opcode. */
XXBYTE_API int32_t xxbyte_vba_opcode_of(uint32_t mode, uint32_t id);
/* Nonzero when the op type is valid for id: LitVarSpecial takes 0 to 3
 * (False, True, Null, Empty) and Option 0 to 5; every other opcode takes
 * any op type. */
XXBYTE_API int xxbyte_vba_op_type_valid(uint32_t id, uint32_t op_type);

/*
 * Built-in name of identifier code (below 0x200) in mode, or NULL for a
 * project identifier or an unnamed code.
 */
XXBYTE_API const char *xxbyte_vba_builtin_name(uint32_t mode, uint32_t code);
/*
 * Index into the project identifier table that code names in mode, the
 * order in which the _VBA_PROJECT stream lists the identifiers (see
 * xxbyte_vba_project_identifiers), or -1 for a built-in name.
 */
XXBYTE_API int32_t xxbyte_vba_identifier_index(uint32_t mode, uint32_t code);

/* Entry index of an OnGoto or OnGosub label table: the 16-bit identifier
 * code. */
XXBYTE_API xxbyte_status xxbyte_vba_list_entry(const xxbyte_instruction *instruction, uint32_t index, uint32_t *code);

/*
 * Mode name: "vba3", "vba5", "vba6", "vba7" or "vba7-64", with "-be"
 * appended for big-endian modes; NULL for an invalid mode. mode_from_name
 * also accepts "vba7_64" and "vba7-64-be".
 */
XXBYTE_API const char *xxbyte_vba_mode_name(uint32_t mode);
XXBYTE_API xxbyte_status xxbyte_vba_mode_from_name(const char *name, uint32_t *mode);

/*
 * Container listing. xxbyte_disasm_file(XXBYTE_FAMILY_VBA, ...) lists the
 * p-code of every module of the VBA project in an OLE compound file (an
 * Office 97-2003 document, a vbaProject.bin, or an Outlook VbaProject.OTM)
 * or in the vbaProject.bin entry of an OOXML (zip) document. It reads the version, byte order and identifier
 * table from the _VBA_PROJECT stream and the module list from the
 * compressed dir stream, and prints each module stream's p-code line by
 * line. XXBYTE_MODE_AUTO takes the mode from the project; any
 * other valid mode overrides it.
 */

#ifdef __cplusplus
}
#endif

#endif
