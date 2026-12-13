/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_VB_H
#define XXBYTE_XXBYTE_VB_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_VB
#error "the Visual Basic P-code decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Visual Basic 5 and 6 share one P-code encoding, executed by MSVBVM50.DLL
 * and MSVBVM60.DLL. Opcodes 00 to FA take one byte; the lead bytes FB to FF
 * select five more tables and the opcode is lead << 8 | second byte
 * (FB01 ImpUI1). XXBYTE_VB_MODE_DEFAULT and XXBYTE_VB_MODE_VB6 decode the
 * MSVBVM60 opcode set; XXBYTE_VB_MODE_VB5 decodes the MSVBVM50 set, which
 * lacks the 20 opcodes VB6 added (FF03, FF04, FF32 to FF3E and FF41 to
 * FF45), and reads the Redim element type as MSVBVM50 does (see below).
 * MSVBVM50's FE1D VCallCbFrame handler skips the vtable offset that
 * MSVBVM60 reads and calls through the misaligned vtable offset 1D, so
 * working VB5 programs are unlikely to contain it; VB5 mode decodes FE1D
 * as the 4 bytes that runtime consumes, the opcode and the return-flags
 * word ("VCallCbFrame 0x4"), where VB6 decodes 6 bytes
 * ("VCallCbFrame vt_02F8, 0x4").
 */
#define XXBYTE_VB_MODE_DEFAULT 0u
#define XXBYTE_VB_MODE_VB5 5u
#define XXBYTE_VB_MODE_VB6 6u

/*
 * Operands and text. Branch operands (Branch, BranchF, For*, Next*,
 * OnErrorGoto, Resume, Gosub, OnGoto, ...) hold an offset from the start
 * of the procedure's P-code, and the BRANCH value is that offset: pass the
 * instruction's offset within the procedure as the decode address so
 * addresses and targets share one space. Operands print as
 *   frame offsets     INDEX FRAME, signed: "var_8C" (negative, locals) and
 *                     "arg_8" (positive, arguments)
 *   constant pool     INDEX CONSTANT "const_0012"
 *   import slots      INDEX IMPORT "imp_0012" (ImpAd*: the constant-pool
 *                     slot that holds an import or global address)
 *   vtable offsets    INDEX VTABLE "vt_02F8" (VCall*, ThisVCall*)
 *   branch targets    BRANCH "loc_0034"; OnErrorGoto 0, FFFE and FFFF and
 *                     Resume FFFE and FFFF are IMMEDIATE "0xFFFF"
 *                     (OnErrorGoto FFFE = On Error GoTo 0, FFFF = On Error
 *                     Resume Next, 0 clears the active error and keeps the
 *                     handler; Resume FFFE retries the failed statement,
 *                     FFFF = Resume Next)
 *   literals          signed decimal (LitI2 -1, LitI4 100000), floating
 *                     point as FLOAT (LitR4FP, LitR8, LitDate), currency
 *                     (LitCy, LitCy4, LitVarCy) as the raw 64-bit value
 *                     divided by 10000 ("1.5")
 *   other immediates  unsigned hex "0x8" (stack byte counts, argument
 *                     counts, member offsets, DISPIDs, LargeBos statement
 *                     lengths); signed member offsets "-0x8"
 * Redim and RedimPreserve take the dimension count, the element type, the
 * element size and the FADF flags: "Redim 0x1, 0x11, 0x1, 0x80". The
 * element type is an IMMEDIATE VARTYPE ("0x11", VT_UI1) when the flags
 * have FADF_HAVEVARTYPE (0x80), which MSVBVM50 ignores, or when it is FFFF
 * (none); otherwise it is the INDEX CONSTANT of an IRecordInfo or IID
 * ("const_0005").
 * Variable-length forms (FFreeAd, FFreeStr, FFreeVar, OnGoto, OnGosub,
 * GetRecOwner3/4, PutRecOwner3/4, LateMemNamed*, LateIdNamed*) start with a
 * 16-bit byte count. Their fixed fields are operands and the list that
 * follows is an inline table (table_count, table_offset) read with
 * xxbyte_vb_list_entry: "FFreeVar var_8C, var_90", "OnGoto loc_0010,
 * loc_0020", "LateIdNamedCall 0x60030000, 0x2, {0x1, 0x2}". OnGoto and
 * OnGosub are switches whose entry i has key i + 1. The formatter passes
 * each INDEX or BRANCH list entry to the resolver as the only operand
 * (operand_index 0) of a copy of the instruction.
 */

/*
 * Mnemonic identifiers (xxbyte_instruction.id), one per distinct name in
 * opcode order (00 to FA, then FB00 to FF46). Opcodes that share a name
 * share an id. The name is the mnemonic upper-cased with every run of
 * non-alphanumeric characters replaced by '_' (LitI2_Byte is
 * XXBYTE_VB_ID_LITI2_BYTE). Valid ids are 1 to XXBYTE_VB_ID_COUNT - 1.
 */
typedef enum xxbyte_vb_id {
    XXBYTE_VB_ID_INVALID = 0,
    XXBYTE_VB_ID_LARGEBOS = 1,
    XXBYTE_VB_ID_FLDRFVAR = 2,
    XXBYTE_VB_ID_IMPADLDRF = 3,
    XXBYTE_VB_ID_MEMLDRFVAR = 4,
    XXBYTE_VB_ID_FMEMLDRF = 5,
    XXBYTE_VB_ID_FLDPR = 6,
    XXBYTE_VB_ID_IMPADCALLHRESULT = 7,
    XXBYTE_VB_ID_IMPADCALLFPR4 = 8,
    XXBYTE_VB_ID_IMPADCALLI2 = 9,
    XXBYTE_VB_ID_IMPADCALLCY = 10,
    XXBYTE_VB_ID_VCALLHRESULT = 11,
    XXBYTE_VB_ID_VCALLFPR8 = 12,
    XXBYTE_VB_ID_VCALLAD = 13,
    XXBYTE_VB_ID_THISVCALLHRESULT = 14,
    XXBYTE_VB_ID_THISVCALL = 15,
    XXBYTE_VB_ID_THISVCALLAD = 16,
    XXBYTE_VB_ID_EXITPROCHRESULT = 17,
    XXBYTE_VB_ID_EXITPROC = 18,
    XXBYTE_VB_ID_EXITPROCI2 = 19,
    XXBYTE_VB_ID_EXITPROCR4 = 20,
    XXBYTE_VB_ID_EXITPROCR8 = 21,
    XXBYTE_VB_ID_EXITPROCCY = 22,
    XXBYTE_VB_ID_FSTADFUNC = 23,
    XXBYTE_VB_ID_FFREE1AD = 24,
    XXBYTE_VB_ID_LITSTR = 25,
    XXBYTE_VB_ID_BRANCHF = 26,
    XXBYTE_VB_ID_BRANCHT = 27,
    XXBYTE_VB_ID_BRANCH = 28,
    XXBYTE_VB_ID_CREC2ANSI = 29,
    XXBYTE_VB_ID_CREC2UNI = 30,
    XXBYTE_VB_ID_FLDPRTHIS = 31,
    XXBYTE_VB_ID_IMPADLDPR = 32,
    XXBYTE_VB_ID_FSTSTRNOPOP = 33,
    XXBYTE_VB_ID_NEWIFNULLPR = 34,
    XXBYTE_VB_ID_POPADLDVAR = 35,
    XXBYTE_VB_ID_ARYDESCTEMP = 36,
    XXBYTE_VB_ID_LITVAR_MISSING = 37,
    XXBYTE_VB_ID_LITVARI2 = 38,
    XXBYTE_VB_ID_FFREEAD = 39,
    XXBYTE_VB_ID_CONCATSTR = 40,
    XXBYTE_VB_ID_POPTMPLDAD2 = 41,
    XXBYTE_VB_ID_LATEIDST = 42,
    XXBYTE_VB_ID_ARYUNLOCK = 43,
    XXBYTE_VB_ID_ARYLOCK = 44,
    XXBYTE_VB_ID_FFREE1STR = 45,
    XXBYTE_VB_ID_POPTMPLDAD8 = 46,
    XXBYTE_VB_ID_FSTSTR = 47,
    XXBYTE_VB_ID_FFREESTR = 48,
    XXBYTE_VB_ID_LDFIXEDSTR = 49,
    XXBYTE_VB_ID_CSTR2ANSI = 50,
    XXBYTE_VB_ID_FFREE1VAR = 51,
    XXBYTE_VB_ID_FFREEVAR = 52,
    XXBYTE_VB_ID_POPFPR4 = 53,
    XXBYTE_VB_ID_COPYBYTES = 54,
    XXBYTE_VB_ID_POPFPR8 = 55,
    XXBYTE_VB_ID_LITVARSTR = 56,
    XXBYTE_VB_ID_ARY1STSTRCOPY = 57,
    XXBYTE_VB_ID_SETLASTSYSTEMERROR = 58,
    XXBYTE_VB_ID_CASTAD = 59,
    XXBYTE_VB_ID_FLDZEROAD = 60,
    XXBYTE_VB_ID_CVARCY = 61,
    XXBYTE_VB_ID_ARY1LDRF = 62,
    XXBYTE_VB_ID_ARY1LDPR = 63,
    XXBYTE_VB_ID_CR4VAR = 64,
    XXBYTE_VB_ID_FSTSTRCOPY = 65,
    XXBYTE_VB_ID_CVARI2 = 66,
    XXBYTE_VB_ID_ERROR = 67,
    XXBYTE_VB_ID_CVARSTR = 68,
    XXBYTE_VB_ID_STFIXEDSTR = 69,
    XXBYTE_VB_ID_ILDPR = 70,
    XXBYTE_VB_ID_POPADLD4 = 71,
    XXBYTE_VB_ID_FNLENSTR = 72,
    XXBYTE_VB_ID_ONERRORGOTO = 73,
    XXBYTE_VB_ID_FNLBOUND = 74,
    XXBYTE_VB_ID_CVARREF = 75,
    XXBYTE_VB_ID_FSTVARCOPYOBJ = 76,
    XXBYTE_VB_ID_MIDSTR = 77,
    XXBYTE_VB_ID_CI4STR = 78,
    XXBYTE_VB_ID_ARY1STVAR = 79,
    XXBYTE_VB_ID_CBOOLCY = 80,
    XXBYTE_VB_ID_FMEMSTSTRCOPY = 81,
    XXBYTE_VB_ID_CI2VAR = 82,
    XXBYTE_VB_ID_NEWIFNULLAD = 83,
    XXBYTE_VB_ID_LATEMEMLDVAR = 84,
    XXBYTE_VB_ID_MEMLDPR = 85,
    XXBYTE_VB_ID_POPTMPLDADSTR = 86,
    XXBYTE_VB_ID_ERASE = 87,
    XXBYTE_VB_ID_FSTADFUNCNOPOP = 88,
    XXBYTE_VB_ID_BRANCHFVAR = 89,
    XXBYTE_VB_ID_HARDTYPE = 90,
    XXBYTE_VB_ID_IMPADCALLI4 = 91,
    XXBYTE_VB_ID_FMEMLDPR = 92,
    XXBYTE_VB_ID_CSTRVARTMP = 93,
    XXBYTE_VB_ID_LATEIDLDVAR = 94,
    XXBYTE_VB_ID_ISTDARG = 95,
    XXBYTE_VB_ID_LITVAR_TRUE = 96,
    XXBYTE_VB_ID_NEXTI2 = 97,
    XXBYTE_VB_ID_NEXTSTEPI2 = 98,
    XXBYTE_VB_ID_NEXTI4 = 99,
    XXBYTE_VB_ID_NEXTSTEPI4 = 100,
    XXBYTE_VB_ID_NEXTSTEPR4 = 101,
    XXBYTE_VB_ID_NEXTSTEPR8 = 102,
    XXBYTE_VB_ID_NEXTSTEPCY = 103,
    XXBYTE_VB_ID_FLDI2 = 104,
    XXBYTE_VB_ID_ILDRF = 105,
    XXBYTE_VB_ID_FLDR8 = 106,
    XXBYTE_VB_ID_FLDFPR4 = 107,
    XXBYTE_VB_ID_FLDFPR8 = 108,
    XXBYTE_VB_ID_FSTI2 = 109,
    XXBYTE_VB_ID_FSTR4 = 110,
    XXBYTE_VB_ID_FSTR8 = 111,
    XXBYTE_VB_ID_FSTFPR4 = 112,
    XXBYTE_VB_ID_FSTFPR8 = 113,
    XXBYTE_VB_ID_IMPADLDI2 = 114,
    XXBYTE_VB_ID_IMPADLDI4 = 115,
    XXBYTE_VB_ID_IMPADLDCY = 116,
    XXBYTE_VB_ID_IMPADLDFPR4 = 117,
    XXBYTE_VB_ID_IMPADLDFPR8 = 118,
    XXBYTE_VB_ID_IMPADSTI2 = 119,
    XXBYTE_VB_ID_IMPADSTR4 = 120,
    XXBYTE_VB_ID_IMPADSTCY = 121,
    XXBYTE_VB_ID_IMPADSTFPR4 = 122,
    XXBYTE_VB_ID_IMPADSTFPR8 = 123,
    XXBYTE_VB_ID_ILDI2 = 124,
    XXBYTE_VB_ID_ILDI4 = 125,
    XXBYTE_VB_ID_ILDR8 = 126,
    XXBYTE_VB_ID_ILDFPR4 = 127,
    XXBYTE_VB_ID_ILDFPR8 = 128,
    XXBYTE_VB_ID_ISTI2 = 129,
    XXBYTE_VB_ID_ISTI4 = 130,
    XXBYTE_VB_ID_ISTR8 = 131,
    XXBYTE_VB_ID_ISTFPR4 = 132,
    XXBYTE_VB_ID_ISTFPR8 = 133,
    XXBYTE_VB_ID_MEMLDI2 = 134,
    XXBYTE_VB_ID_MEMLDSTR = 135,
    XXBYTE_VB_ID_MEMLDR8 = 136,
    XXBYTE_VB_ID_MEMLDFPR4 = 137,
    XXBYTE_VB_ID_MEMLDFPR8 = 138,
    XXBYTE_VB_ID_MEMSTI2 = 139,
    XXBYTE_VB_ID_MEMSTI4 = 140,
    XXBYTE_VB_ID_MEMSTR8 = 141,
    XXBYTE_VB_ID_MEMSTFPR4 = 142,
    XXBYTE_VB_ID_MEMSTFPR8 = 143,
    XXBYTE_VB_ID_FMEMLDI2 = 144,
    XXBYTE_VB_ID_FMEMLDR4 = 145,
    XXBYTE_VB_ID_FMEMLDCY = 146,
    XXBYTE_VB_ID_FMEMLDFPR4 = 147,
    XXBYTE_VB_ID_FMEMLDFPR8 = 148,
    XXBYTE_VB_ID_FMEMSTI2 = 149,
    XXBYTE_VB_ID_FMEMSTI4 = 150,
    XXBYTE_VB_ID_FMEMSTR8 = 151,
    XXBYTE_VB_ID_FMEMSTFPR4 = 152,
    XXBYTE_VB_ID_FMEMSTFPR8 = 153,
    XXBYTE_VB_ID_ARY1LDI2 = 154,
    XXBYTE_VB_ID_ARY1LDI4 = 155,
    XXBYTE_VB_ID_ARY1LDCY = 156,
    XXBYTE_VB_ID_ARY1LDFPR4 = 157,
    XXBYTE_VB_ID_ARY1LDFPR8 = 158,
    XXBYTE_VB_ID_ARY1STI2 = 159,
    XXBYTE_VB_ID_ARY1STI4 = 160,
    XXBYTE_VB_ID_ARY1STCY = 161,
    XXBYTE_VB_ID_ARY1STFPR4 = 162,
    XXBYTE_VB_ID_ARY1STFPR8 = 163,
    XXBYTE_VB_ID_ARYLDPR = 164,
    XXBYTE_VB_ID_ARYLDRF = 165,
    XXBYTE_VB_ID_ADDI2 = 166,
    XXBYTE_VB_ID_ADDI4 = 167,
    XXBYTE_VB_ID_ADDR8 = 168,
    XXBYTE_VB_ID_ADDCY = 169,
    XXBYTE_VB_ID_SUBI2 = 170,
    XXBYTE_VB_ID_SUBI4 = 171,
    XXBYTE_VB_ID_SUBR4 = 172,
    XXBYTE_VB_ID_SUBCY = 173,
    XXBYTE_VB_ID_MULI2 = 174,
    XXBYTE_VB_ID_MULI4 = 175,
    XXBYTE_VB_ID_MULR8 = 176,
    XXBYTE_VB_ID_MULCY = 177,
    XXBYTE_VB_ID_MULCYI2 = 178,
    XXBYTE_VB_ID_DIVR8 = 179,
    XXBYTE_VB_ID_UMII2 = 180,
    XXBYTE_VB_ID_UMII4 = 181,
    XXBYTE_VB_ID_UMIR8 = 182,
    XXBYTE_VB_ID_UMICY = 183,
    XXBYTE_VB_ID_FNABSI2 = 184,
    XXBYTE_VB_ID_FNABSI4 = 185,
    XXBYTE_VB_ID_FNABSR4 = 186,
    XXBYTE_VB_ID_FNABSCY = 187,
    XXBYTE_VB_ID_IDVI2 = 188,
    XXBYTE_VB_ID_IDVI4 = 189,
    XXBYTE_VB_ID_MODI2 = 190,
    XXBYTE_VB_ID_MODI4 = 191,
    XXBYTE_VB_ID_NOTI4 = 192,
    XXBYTE_VB_ID_ANDI4 = 193,
    XXBYTE_VB_ID_ORI4 = 194,
    XXBYTE_VB_ID_EQI2 = 195,
    XXBYTE_VB_ID_EQI4 = 196,
    XXBYTE_VB_ID_EQR4 = 197,
    XXBYTE_VB_ID_EQCY = 198,
    XXBYTE_VB_ID_EQCYR8 = 199,
    XXBYTE_VB_ID_NEI2 = 200,
    XXBYTE_VB_ID_NEI4 = 201,
    XXBYTE_VB_ID_NER8 = 202,
    XXBYTE_VB_ID_NECY = 203,
    XXBYTE_VB_ID_NECYR8 = 204,
    XXBYTE_VB_ID_LTI2 = 205,
    XXBYTE_VB_ID_LTI4 = 206,
    XXBYTE_VB_ID_LTR8 = 207,
    XXBYTE_VB_ID_LTCY = 208,
    XXBYTE_VB_ID_LTCYR8 = 209,
    XXBYTE_VB_ID_LEI2 = 210,
    XXBYTE_VB_ID_LEI4 = 211,
    XXBYTE_VB_ID_LER8 = 212,
    XXBYTE_VB_ID_LECY = 213,
    XXBYTE_VB_ID_LECYR8 = 214,
    XXBYTE_VB_ID_GTI2 = 215,
    XXBYTE_VB_ID_GTI4 = 216,
    XXBYTE_VB_ID_GTR4 = 217,
    XXBYTE_VB_ID_GTCY = 218,
    XXBYTE_VB_ID_GTCYR8 = 219,
    XXBYTE_VB_ID_GEI2 = 220,
    XXBYTE_VB_ID_GEI4 = 221,
    XXBYTE_VB_ID_GER8 = 222,
    XXBYTE_VB_ID_GECY = 223,
    XXBYTE_VB_ID_GECYR8 = 224,
    XXBYTE_VB_ID_CI2I4 = 225,
    XXBYTE_VB_ID_CI2R8 = 226,
    XXBYTE_VB_ID_CI2CY = 227,
    XXBYTE_VB_ID_CI4UI1 = 228,
    XXBYTE_VB_ID_CI4R8 = 229,
    XXBYTE_VB_ID_CI4CY = 230,
    XXBYTE_VB_ID_CR4R4 = 231,
    XXBYTE_VB_ID_CR8I2 = 232,
    XXBYTE_VB_ID_CR8I4 = 233,
    XXBYTE_VB_ID_CR8R8 = 234,
    XXBYTE_VB_ID_CR8CY = 235,
    XXBYTE_VB_ID_CCYI2 = 236,
    XXBYTE_VB_ID_CCYI4 = 237,
    XXBYTE_VB_ID_CCYR4 = 238,
    XXBYTE_VB_ID_CDATER8 = 239,
    XXBYTE_VB_ID_LITI2 = 240,
    XXBYTE_VB_ID_LITI2_BYTE = 241,
    XXBYTE_VB_ID_LITI4 = 242,
    XXBYTE_VB_ID_LITCY = 243,
    XXBYTE_VB_ID_LITCY4 = 244,
    XXBYTE_VB_ID_LITI2FP = 245,
    XXBYTE_VB_ID_LITR4FP = 246,
    XXBYTE_VB_ID_LITDATE = 247,
    XXBYTE_VB_ID_IMPUI1 = 248,
    XXBYTE_VB_ID_IMPI4 = 249,
    XXBYTE_VB_ID_IMPVAR = 250,
    XXBYTE_VB_ID_EQVUI1 = 251,
    XXBYTE_VB_ID_EQVI4 = 252,
    XXBYTE_VB_ID_EQVVAR = 253,
    XXBYTE_VB_ID_XORI4 = 254,
    XXBYTE_VB_ID_XORVAR = 255,
    XXBYTE_VB_ID_ORI2 = 256,
    XXBYTE_VB_ID_ORVAR = 257,
    XXBYTE_VB_ID_ANDUI1 = 258,
    XXBYTE_VB_ID_ANDVAR = 259,
    XXBYTE_VB_ID_EQR8 = 260,
    XXBYTE_VB_ID_EQVAR = 261,
    XXBYTE_VB_ID_EQSTR = 262,
    XXBYTE_VB_ID_EQTEXTVAR = 263,
    XXBYTE_VB_ID_EQTEXTSTR = 264,
    XXBYTE_VB_ID_EQVARBOOL = 265,
    XXBYTE_VB_ID_EQTEXTVARBOOL = 266,
    XXBYTE_VB_ID_NEUI1 = 267,
    XXBYTE_VB_ID_NER4 = 268,
    XXBYTE_VB_ID_NEVAR = 269,
    XXBYTE_VB_ID_NESTR = 270,
    XXBYTE_VB_ID_NETEXTVAR = 271,
    XXBYTE_VB_ID_NETEXTSTR = 272,
    XXBYTE_VB_ID_NEVARBOOL = 273,
    XXBYTE_VB_ID_NETEXTVARBOOL = 274,
    XXBYTE_VB_ID_LEUI1 = 275,
    XXBYTE_VB_ID_LER4 = 276,
    XXBYTE_VB_ID_LEVAR = 277,
    XXBYTE_VB_ID_LESTR = 278,
    XXBYTE_VB_ID_LETEXTVAR = 279,
    XXBYTE_VB_ID_LETEXTSTR = 280,
    XXBYTE_VB_ID_LEVARBOOL = 281,
    XXBYTE_VB_ID_LETEXTVARBOOL = 282,
    XXBYTE_VB_ID_GEUI1 = 283,
    XXBYTE_VB_ID_GER4 = 284,
    XXBYTE_VB_ID_GEVAR = 285,
    XXBYTE_VB_ID_GESTR = 286,
    XXBYTE_VB_ID_GETEXTVAR = 287,
    XXBYTE_VB_ID_GETEXTSTR = 288,
    XXBYTE_VB_ID_GEVARBOOL = 289,
    XXBYTE_VB_ID_GETEXTVARBOOL = 290,
    XXBYTE_VB_ID_LTUI1 = 291,
    XXBYTE_VB_ID_LTR4 = 292,
    XXBYTE_VB_ID_LTVAR = 293,
    XXBYTE_VB_ID_LTSTR = 294,
    XXBYTE_VB_ID_LTTEXTVAR = 295,
    XXBYTE_VB_ID_LTTEXTSTR = 296,
    XXBYTE_VB_ID_LTVARBOOL = 297,
    XXBYTE_VB_ID_LTTEXTVARBOOL = 298,
    XXBYTE_VB_ID_GTUI1 = 299,
    XXBYTE_VB_ID_GTVAR = 300,
    XXBYTE_VB_ID_GTSTR = 301,
    XXBYTE_VB_ID_GTTEXTVAR = 302,
    XXBYTE_VB_ID_GTTEXTSTR = 303,
    XXBYTE_VB_ID_GTVARBOOL = 304,
    XXBYTE_VB_ID_GTTEXTVARBOOL = 305,
    XXBYTE_VB_ID_LIKEVAR = 306,
    XXBYTE_VB_ID_LIKESTR = 307,
    XXBYTE_VB_ID_LIKETEXTVAR = 308,
    XXBYTE_VB_ID_LIKETEXTSTR = 309,
    XXBYTE_VB_ID_LIKEVARBOOL = 310,
    XXBYTE_VB_ID_LIKETEXTVARBOOL = 311,
    XXBYTE_VB_ID_BETWEENUI1 = 312,
    XXBYTE_VB_ID_BETWEENI2 = 313,
    XXBYTE_VB_ID_BETWEENI4 = 314,
    XXBYTE_VB_ID_BETWEENR4 = 315,
    XXBYTE_VB_ID_BETWEENCY = 316,
    XXBYTE_VB_ID_BETWEENVAR = 317,
    XXBYTE_VB_ID_BETWEENSTR = 318,
    XXBYTE_VB_ID_BETWEENTEXTVAR = 319,
    XXBYTE_VB_ID_BETWEENTEXTSTR = 320,
    XXBYTE_VB_ID_ADDUI1 = 321,
    XXBYTE_VB_ID_ADDR4 = 322,
    XXBYTE_VB_ID_ADDVAR = 323,
    XXBYTE_VB_ID_SUBUI1 = 324,
    XXBYTE_VB_ID_SUBVAR = 325,
    XXBYTE_VB_ID_MODUI1 = 326,
    XXBYTE_VB_ID_MODVAR = 327,
    XXBYTE_VB_ID_IDVUI1 = 328,
    XXBYTE_VB_ID_IDVVAR = 329,
    XXBYTE_VB_ID_MULUI1 = 330,
    XXBYTE_VB_ID_MULR4 = 331,
    XXBYTE_VB_ID_MULVAR = 332,
    XXBYTE_VB_ID_DIVVAR = 333,
    XXBYTE_VB_ID_NOTUI1 = 334,
    XXBYTE_VB_ID_NOTVAR = 335,
    XXBYTE_VB_ID_UMIR4 = 336,
    XXBYTE_VB_ID_UMIVAR = 337,
    XXBYTE_VB_ID_PWRVAR = 338,
    XXBYTE_VB_ID_PWRR8R8 = 339,
    XXBYTE_VB_ID_PWRR8I2 = 340,
    XXBYTE_VB_ID_IS = 341,
    XXBYTE_VB_ID_FNABSVAR = 342,
    XXBYTE_VB_ID_FNFIXR8 = 343,
    XXBYTE_VB_ID_FNFIXCY = 344,
    XXBYTE_VB_ID_FNFIXVAR = 345,
    XXBYTE_VB_ID_FNINTR8 = 346,
    XXBYTE_VB_ID_FNINTCY = 347,
    XXBYTE_VB_ID_FNINTVAR = 348,
    XXBYTE_VB_ID_FNLENVAR = 349,
    XXBYTE_VB_ID_FNLENBVAR = 350,
    XXBYTE_VB_ID_FNLENBSTR = 351,
    XXBYTE_VB_ID_CONCATVAR = 352,
    XXBYTE_VB_ID_FNSGNUI1 = 353,
    XXBYTE_VB_ID_FNSGNI4 = 354,
    XXBYTE_VB_ID_FNSGNR8 = 355,
    XXBYTE_VB_ID_FNSGNR4 = 356,
    XXBYTE_VB_ID_FNSGNCY = 357,
    XXBYTE_VB_ID_SEEKFILE = 358,
    XXBYTE_VB_ID_NAMEFILE = 359,
    XXBYTE_VB_ID_CSTRI2 = 360,
    XXBYTE_VB_ID_CSTRUI1 = 361,
    XXBYTE_VB_ID_CSTRI4 = 362,
    XXBYTE_VB_ID_CSTRR4 = 363,
    XXBYTE_VB_ID_CSTRR8 = 364,
    XXBYTE_VB_ID_CSTRCY = 365,
    XXBYTE_VB_ID_CSTRVAR = 366,
    XXBYTE_VB_ID_CCYVAR = 367,
    XXBYTE_VB_ID_CCYSTR = 368,
    XXBYTE_VB_ID_CUI1I2 = 369,
    XXBYTE_VB_ID_CUI1I4 = 370,
    XXBYTE_VB_ID_CUI1R4 = 371,
    XXBYTE_VB_ID_CUI1CY = 372,
    XXBYTE_VB_ID_CUI1VAR = 373,
    XXBYTE_VB_ID_CUI1STR = 374,
    XXBYTE_VB_ID_CI2UI1 = 375,
    XXBYTE_VB_ID_CI2STR = 376,
    XXBYTE_VB_ID_CI4VAR = 377,
    XXBYTE_VB_ID_FNCSNGI2 = 378,
    XXBYTE_VB_ID_CR4I4 = 379,
    XXBYTE_VB_ID_CR4R8 = 380,
    XXBYTE_VB_ID_CR8VAR = 381,
    XXBYTE_VB_ID_CR4STR = 382,
    XXBYTE_VB_ID_CR8R4 = 383,
    XXBYTE_VB_ID_CR8STR = 384,
    XXBYTE_VB_ID_CADVAR = 385,
    XXBYTE_VB_ID_CREFVARARY = 386,
    XXBYTE_VB_ID_CUI1BOOL = 387,
    XXBYTE_VB_ID_FNCDBLCY = 388,
    XXBYTE_VB_ID_FNCDBLR8 = 389,
    XXBYTE_VB_ID_FNCSNGI4 = 390,
    XXBYTE_VB_ID_CSNG = 391,
    XXBYTE_VB_ID_FNCSNGCY = 392,
    XXBYTE_VB_ID_FNCSNGVAR = 393,
    XXBYTE_VB_ID_FNCSNGSTR = 394,
    XXBYTE_VB_ID_FNCBYTEVAR = 395,
    XXBYTE_VB_ID_FNCINTVAR = 396,
    XXBYTE_VB_ID_FNCLNGVAR = 397,
    XXBYTE_VB_ID_FNCDBLVAR = 398,
    XXBYTE_VB_ID_FNCCURVAR = 399,
    XXBYTE_VB_ID_FNCSTRVAR = 400,
    XXBYTE_VB_ID_FNCBOOLVAR = 401,
    XXBYTE_VB_ID_FNCDATEVAR = 402,
    XXBYTE_VB_ID_CBOOLUI1 = 403,
    XXBYTE_VB_ID_CBOOLI4 = 404,
    XXBYTE_VB_ID_CBOOLR4 = 405,
    XXBYTE_VB_ID_CBOOLVAR = 406,
    XXBYTE_VB_ID_CBOOLSTR = 407,
    XXBYTE_VB_ID_CSTR2UNI = 408,
    XXBYTE_VB_ID_CSTRARY2UNI = 409,
    XXBYTE_VB_ID_CSTRARY2ANSI = 410,
    XXBYTE_VB_ID_CRECANSI2UNI = 411,
    XXBYTE_VB_ID_CRECUNI2ANSI = 412,
    XXBYTE_VB_ID_CSTR2VEC = 413,
    XXBYTE_VB_ID_CVAR2VEC = 414,
    XXBYTE_VB_ID_CVEC2VAR = 415,
    XXBYTE_VB_ID_GETLASTERROR = 416,
    XXBYTE_VB_ID_LITNOTHING = 417,
    XXBYTE_VB_ID_LITVAR_NULL = 418,
    XXBYTE_VB_ID_LITVAR_FALSE = 419,
    XXBYTE_VB_ID_LITVAR_EMPTY = 420,
    XXBYTE_VB_ID_CHECKTYPEVAR = 421,
    XXBYTE_VB_ID_CUNKVAR = 422,
    XXBYTE_VB_ID_CVARUNK = 423,
    XXBYTE_VB_ID_LDPRUNKVAR = 424,
    XXBYTE_VB_ID_FLDLATEIDUNKVAR = 425,
    XXBYTE_VB_ID_GETREC3 = 426,
    XXBYTE_VB_ID_GETREC4 = 427,
    XXBYTE_VB_ID_PUTREC3 = 428,
    XXBYTE_VB_ID_PUTREC4 = 429,
    XXBYTE_VB_ID_GETRECOWNER3 = 430,
    XXBYTE_VB_ID_GETRECOWNER4 = 431,
    XXBYTE_VB_ID_PUTRECOWNER3 = 432,
    XXBYTE_VB_ID_PUTRECOWNER4 = 433,
    XXBYTE_VB_ID_INPUT = 434,
    XXBYTE_VB_ID_INPUTDONE = 435,
    XXBYTE_VB_ID_INPUTITEMUI1 = 436,
    XXBYTE_VB_ID_INPUTITEMI2 = 437,
    XXBYTE_VB_ID_INPUTITEMI4 = 438,
    XXBYTE_VB_ID_INPUTITEMR4 = 439,
    XXBYTE_VB_ID_INPUTITEMR8 = 440,
    XXBYTE_VB_ID_INPUTITEMCY = 441,
    XXBYTE_VB_ID_INPUTITEMVAR = 442,
    XXBYTE_VB_ID_INPUTITEMSTR = 443,
    XXBYTE_VB_ID_INPUTITEMBOOL = 444,
    XXBYTE_VB_ID_INPUTITEMDATE = 445,
    XXBYTE_VB_ID_POPAD = 446,
    XXBYTE_VB_ID_PARMARY1ST = 447,
    XXBYTE_VB_ID_ARY1LDUI1 = 448,
    XXBYTE_VB_ID_ARY1LDR8 = 449,
    XXBYTE_VB_ID_ARY1LDRFVAR = 450,
    XXBYTE_VB_ID_ARY1LDVAR = 451,
    XXBYTE_VB_ID_ARY1STUI1 = 452,
    XXBYTE_VB_ID_ARY1STR4 = 453,
    XXBYTE_VB_ID_ARY1STSTR = 454,
    XXBYTE_VB_ID_ARY1STAD = 455,
    XXBYTE_VB_ID_ARY1STVARAD = 456,
    XXBYTE_VB_ID_ARY1STVARADFUNC = 457,
    XXBYTE_VB_ID_ARY1STVARUNK = 458,
    XXBYTE_VB_ID_ARY1STVARUNKFUNC = 459,
    XXBYTE_VB_ID_ARY1STADFUNC = 460,
    XXBYTE_VB_ID_ARY1STVARCOPY = 461,
    XXBYTE_VB_ID_ARY1LDRFVARG = 462,
    XXBYTE_VB_ID_ARY1LDVARG = 463,
    XXBYTE_VB_ID_ARY1LDRFVARGPARAM = 464,
    XXBYTE_VB_ID_ARY1STVARG = 465,
    XXBYTE_VB_ID_ARY1STVARGCOPY = 466,
    XXBYTE_VB_ID_ARY1STVARGAD = 467,
    XXBYTE_VB_ID_ARY1STVARGADFUNC = 468,
    XXBYTE_VB_ID_ARY1STVARGUNK = 469,
    XXBYTE_VB_ID_ARY1STVARGUNKFUNC = 470,
    XXBYTE_VB_ID_MIDVAR = 471,
    XXBYTE_VB_ID_MIDBSTR = 472,
    XXBYTE_VB_ID_MIDBVAR = 473,
    XXBYTE_VB_ID_MIDBSTRB = 474,
    XXBYTE_VB_ID_LINEINPUTVAR = 475,
    XXBYTE_VB_ID_LINEINPUTSTR = 476,
    XXBYTE_VB_ID_STOP = 477,
    XXBYTE_VB_ID_END = 478,
    XXBYTE_VB_ID_RETURN = 479,
    XXBYTE_VB_ID_FNUBOUND = 480,
    XXBYTE_VB_ID_EXITPROCUI1 = 481,
    XXBYTE_VB_ID_EXITPROCSTR = 482,
    XXBYTE_VB_ID_FLDUI1 = 483,
    XXBYTE_VB_ID_FLDR4 = 484,
    XXBYTE_VB_ID_FLDVAR = 485,
    XXBYTE_VB_ID_FSTUI1 = 486,
    XXBYTE_VB_ID_FSTVAR = 487,
    XXBYTE_VB_ID_FSTAD = 488,
    XXBYTE_VB_ID_FSTVARAD = 489,
    XXBYTE_VB_ID_FSTVARADFUNC = 490,
    XXBYTE_VB_ID_FSTVARUNK = 491,
    XXBYTE_VB_ID_FSTVARUNKFUNC = 492,
    XXBYTE_VB_ID_FSTVARCOPY = 493,
    XXBYTE_VB_ID_BRANCHFVARFREE = 494,
    XXBYTE_VB_ID_BRANCHTVAR = 495,
    XXBYTE_VB_ID_BRANCHTVARFREE = 496,
    XXBYTE_VB_ID_GOSUB = 497,
    XXBYTE_VB_ID_RESUME = 498,
    XXBYTE_VB_ID_ILDUI1 = 499,
    XXBYTE_VB_ID_ILDAD = 500,
    XXBYTE_VB_ID_ILDRFDARG = 501,
    XXBYTE_VB_ID_ILDDARG = 502,
    XXBYTE_VB_ID_ISTUI1 = 503,
    XXBYTE_VB_ID_ISTSTR = 504,
    XXBYTE_VB_ID_ISTAD = 505,
    XXBYTE_VB_ID_ISTDARGAD = 506,
    XXBYTE_VB_ID_ISTDARGADFUNC = 507,
    XXBYTE_VB_ID_ISTDARGUNK = 508,
    XXBYTE_VB_ID_ISTDARGUNKFUNC = 509,
    XXBYTE_VB_ID_ISTADFUNC = 510,
    XXBYTE_VB_ID_ISTDARGCOPY = 511,
    XXBYTE_VB_ID_ISTSTRCOPY = 512,
    XXBYTE_VB_ID_PRINTCHAN = 513,
    XXBYTE_VB_ID_WRITECHAN = 514,
    XXBYTE_VB_ID_PRINTCOMMA = 515,
    XXBYTE_VB_ID_PRINTEOS = 516,
    XXBYTE_VB_ID_PRINTNL = 517,
    XXBYTE_VB_ID_PRINTITEMCOMMA = 518,
    XXBYTE_VB_ID_PRINTITEMSEMI = 519,
    XXBYTE_VB_ID_PRINTITEMNL = 520,
    XXBYTE_VB_ID_PRINTOBJ = 521,
    XXBYTE_VB_ID_PRINTSPC = 522,
    XXBYTE_VB_ID_PRINTTAB = 523,
    XXBYTE_VB_ID_CLOSE = 524,
    XXBYTE_VB_ID_CLOSEALL = 525,
    XXBYTE_VB_ID_IWMEMLDUI1 = 526,
    XXBYTE_VB_ID_IWMEMLDI2 = 527,
    XXBYTE_VB_ID_IWMEMLDI4 = 528,
    XXBYTE_VB_ID_IWMEMLDCY = 529,
    XXBYTE_VB_ID_IWMEMLDRFDARG = 530,
    XXBYTE_VB_ID_IWMEMLDFPR4 = 531,
    XXBYTE_VB_ID_IWMEMLDFPR8 = 532,
    XXBYTE_VB_ID_IWMEMLDPR = 533,
    XXBYTE_VB_ID_IWMEMLDRF = 534,
    XXBYTE_VB_ID_IWMEMLDDARG = 535,
    XXBYTE_VB_ID_IWMEMSTUI1 = 536,
    XXBYTE_VB_ID_IWMEMSTI2 = 537,
    XXBYTE_VB_ID_IWMEMSTR4 = 538,
    XXBYTE_VB_ID_IWMEMSTCY = 539,
    XXBYTE_VB_ID_IWMEMSTDARG = 540,
    XXBYTE_VB_ID_IWMEMSTSTR = 541,
    XXBYTE_VB_ID_IWMEMSTAD = 542,
    XXBYTE_VB_ID_IWMEMSTFPR4 = 543,
    XXBYTE_VB_ID_IWMEMSTFPR8 = 544,
    XXBYTE_VB_ID_IWMEMSTDARGAD = 545,
    XXBYTE_VB_ID_IWMEMSTDARGADFUNC = 546,
    XXBYTE_VB_ID_IWMEMSTDARGUNK = 547,
    XXBYTE_VB_ID_IWMEMSTDARGUNKFUNC = 548,
    XXBYTE_VB_ID_IWMEMSTADFUNC = 549,
    XXBYTE_VB_ID_IWMEMSTDARGCOPY = 550,
    XXBYTE_VB_ID_IWMEMSTSTRCOPY = 551,
    XXBYTE_VB_ID_FSTVARNOPOP = 552,
    XXBYTE_VB_ID_CVARUI1 = 553,
    XXBYTE_VB_ID_CVARI4 = 554,
    XXBYTE_VB_ID_CVARR4 = 555,
    XXBYTE_VB_ID_CVARR8 = 556,
    XXBYTE_VB_ID_CVARAD = 557,
    XXBYTE_VB_ID_MEMLDUI1 = 558,
    XXBYTE_VB_ID_MEMLDR4 = 559,
    XXBYTE_VB_ID_MEMLDVAR = 560,
    XXBYTE_VB_ID_MEMSTUI1 = 561,
    XXBYTE_VB_ID_MEMSTR4 = 562,
    XXBYTE_VB_ID_MEMSTCY = 563,
    XXBYTE_VB_ID_MEMSTVAR = 564,
    XXBYTE_VB_ID_MEMSTSTR = 565,
    XXBYTE_VB_ID_MEMSTAD = 566,
    XXBYTE_VB_ID_MEMSTVARAD = 567,
    XXBYTE_VB_ID_MEMSTVARADFUNC = 568,
    XXBYTE_VB_ID_MEMSTVARUNK = 569,
    XXBYTE_VB_ID_MEMSTVARUNKFUNC = 570,
    XXBYTE_VB_ID_MEMSTADFUNC = 571,
    XXBYTE_VB_ID_MEMSTVARCOPY = 572,
    XXBYTE_VB_ID_MEMSTSTRCOPY = 573,
    XXBYTE_VB_ID_CDARGREF = 574,
    XXBYTE_VB_ID_EXITPROCCB = 575,
    XXBYTE_VB_ID_EXITPROCCBSTACK = 576,
    XXBYTE_VB_ID_FSTADNOPOP = 577,
    XXBYTE_VB_ID_LDPRVAR = 578,
    XXBYTE_VB_ID_IMPADLDUI1 = 579,
    XXBYTE_VB_ID_IMPADLDSTR = 580,
    XXBYTE_VB_ID_IMPADLDVAR = 581,
    XXBYTE_VB_ID_IMPADSTUI1 = 582,
    XXBYTE_VB_ID_IMPADSTR8 = 583,
    XXBYTE_VB_ID_IMPADSTVAR = 584,
    XXBYTE_VB_ID_IMPADSTSTR = 585,
    XXBYTE_VB_ID_IMPADSTAD = 586,
    XXBYTE_VB_ID_IMPADSTVARAD = 587,
    XXBYTE_VB_ID_IMPADSTVARADFUNC = 588,
    XXBYTE_VB_ID_IMPADSTVARUNK = 589,
    XXBYTE_VB_ID_IMPADSTVARUNKFUNC = 590,
    XXBYTE_VB_ID_IMPADSTADFUNC = 591,
    XXBYTE_VB_ID_IMPADSTVARCOPY = 592,
    XXBYTE_VB_ID_IMPADSTSTRCOPY = 593,
    XXBYTE_VB_ID_POPTMPLDAD1 = 594,
    XXBYTE_VB_ID_POPTMPLDADVAR = 595,
    XXBYTE_VB_ID_POPTMPLDADFPR4 = 596,
    XXBYTE_VB_ID_POPTMPLDADFPR8 = 597,
    XXBYTE_VB_ID_EXITFORCOLLOBJ = 598,
    XXBYTE_VB_ID_EXITFORARYVAR = 599,
    XXBYTE_VB_ID_EXITFORVAR = 600,
    XXBYTE_VB_ID_FMEMLDUI1 = 601,
    XXBYTE_VB_ID_FMEMLDR8 = 602,
    XXBYTE_VB_ID_FMEMLDVAR = 603,
    XXBYTE_VB_ID_FMEMSTUI1 = 604,
    XXBYTE_VB_ID_FMEMSTR4 = 605,
    XXBYTE_VB_ID_FMEMSTVAR = 606,
    XXBYTE_VB_ID_FMEMSTSTR = 607,
    XXBYTE_VB_ID_FMEMSTAD = 608,
    XXBYTE_VB_ID_FMEMSTVARAD = 609,
    XXBYTE_VB_ID_FMEMSTVARADFUNC = 610,
    XXBYTE_VB_ID_FMEMSTVARUNK = 611,
    XXBYTE_VB_ID_FMEMSTVARUNKFUNC = 612,
    XXBYTE_VB_ID_FMEMSTADFUNC = 613,
    XXBYTE_VB_ID_FMEMSTVARCOPY = 614,
    XXBYTE_VB_ID_CASTADVAR = 615,
    XXBYTE_VB_ID_NEW = 616,
    XXBYTE_VB_ID_NEWIFNULLRF = 617,
    XXBYTE_VB_ID_CVARBOOLI2 = 618,
    XXBYTE_VB_ID_CVARDATEVAR = 619,
    XXBYTE_VB_ID_CVARERRI4 = 620,
    XXBYTE_VB_ID_CVARDATE = 621,
    XXBYTE_VB_ID_CVARARYVARG = 622,
    XXBYTE_VB_ID_CSTRVARVAL = 623,
    XXBYTE_VB_ID_DESTRUCTOFRAME = 624,
    XXBYTE_VB_ID_THISVCALLUI1 = 625,
    XXBYTE_VB_ID_THISVCALLI2 = 626,
    XXBYTE_VB_ID_THISVCALLR4 = 627,
    XXBYTE_VB_ID_THISVCALLR8 = 628,
    XXBYTE_VB_ID_THISVCALLCY = 629,
    XXBYTE_VB_ID_THISVCALLHIDDEN = 630,
    XXBYTE_VB_ID_THISVCALLCBFRAME = 631,
    XXBYTE_VB_ID_STLSETFIXSTR = 632,
    XXBYTE_VB_ID_STFIXEDSTRFREE = 633,
    XXBYTE_VB_ID_VCALLUI1 = 634,
    XXBYTE_VB_ID_VCALLSTR = 635,
    XXBYTE_VB_ID_VCALLR4 = 636,
    XXBYTE_VB_ID_VCALLR8 = 637,
    XXBYTE_VB_ID_VCALLCY = 638,
    XXBYTE_VB_ID_VCALLCBFRAME = 639,
    XXBYTE_VB_ID_STFIXEDSTRR = 640,
    XXBYTE_VB_ID_STFIXEDSTRRFREE = 641,
    XXBYTE_VB_ID_IMPADCALLUI1 = 642,
    XXBYTE_VB_ID_IMPADCALLR4 = 643,
    XXBYTE_VB_ID_IMPADCALLR8 = 644,
    XXBYTE_VB_ID_IMPADCALLCBFRAME = 645,
    XXBYTE_VB_ID_LDSTKRF = 646,
    XXBYTE_VB_ID_LDFRAMERF = 647,
    XXBYTE_VB_ID_LITVARUI1 = 648,
    XXBYTE_VB_ID_SETVARVAR = 649,
    XXBYTE_VB_ID_SETVARVARFUNC = 650,
    XXBYTE_VB_ID_OPENFILE = 651,
    XXBYTE_VB_ID_LOCKFILE = 652,
    XXBYTE_VB_ID_ERASEDESTRUCT = 653,
    XXBYTE_VB_ID_FORUI1 = 654,
    XXBYTE_VB_ID_FORI2 = 655,
    XXBYTE_VB_ID_FORI4 = 656,
    XXBYTE_VB_ID_FORR4 = 657,
    XXBYTE_VB_ID_FORR8 = 658,
    XXBYTE_VB_ID_FORCY = 659,
    XXBYTE_VB_ID_FORVAR = 660,
    XXBYTE_VB_ID_FORSTEPUI1 = 661,
    XXBYTE_VB_ID_FORSTEPI2 = 662,
    XXBYTE_VB_ID_FORSTEPI4 = 663,
    XXBYTE_VB_ID_FORSTEPR4 = 664,
    XXBYTE_VB_ID_FORSTEPR8 = 665,
    XXBYTE_VB_ID_FORSTEPCY = 666,
    XXBYTE_VB_ID_FORSTEPVAR = 667,
    XXBYTE_VB_ID_FOREACHCOLLVAR = 668,
    XXBYTE_VB_ID_NEXTEACHCOLLVAR = 669,
    XXBYTE_VB_ID_FOREACHCOLLAD = 670,
    XXBYTE_VB_ID_NEXTEACHCOLLAD = 671,
    XXBYTE_VB_ID_FOREACHARYVAR = 672,
    XXBYTE_VB_ID_NEXTEACHARYVAR = 673,
    XXBYTE_VB_ID_NEXTUI1 = 674,
    XXBYTE_VB_ID_NEXTR8 = 675,
    XXBYTE_VB_ID_NEXTSTEPVAR = 676,
    XXBYTE_VB_ID_NEXTSTEPUI1 = 677,
    XXBYTE_VB_ID_FOREACHCOLLOBJ = 678,
    XXBYTE_VB_ID_FOREACHVAR = 679,
    XXBYTE_VB_ID_FOREACHVARFREE = 680,
    XXBYTE_VB_ID_NEXTEACHCOLLOBJ = 681,
    XXBYTE_VB_ID_NEXTEACHVAR = 682,
    XXBYTE_VB_ID_CHECKTYPE = 683,
    XXBYTE_VB_ID_REDIM = 684,
    XXBYTE_VB_ID_REDIMPRESERVE = 685,
    XXBYTE_VB_ID_REDIMVAR = 686,
    XXBYTE_VB_ID_REDIMPRESERVEVAR = 687,
    XXBYTE_VB_ID_FDUPVAR = 688,
    XXBYTE_VB_ID_FDUPSTR = 689,
    XXBYTE_VB_ID_ONGOSUB = 690,
    XXBYTE_VB_ID_ONGOTO = 691,
    XXBYTE_VB_ID_ADDREF = 692,
    XXBYTE_VB_ID_LATEMEMCALL = 693,
    XXBYTE_VB_ID_LATEMEMCALLLDVAR = 694,
    XXBYTE_VB_ID_LATEMEMST = 695,
    XXBYTE_VB_ID_LATEMEMCALLST = 696,
    XXBYTE_VB_ID_LATEMEMSTAD = 697,
    XXBYTE_VB_ID_EXITPROCFRAMECB = 698,
    XXBYTE_VB_ID_EXITPROCFRAMECBSTACK = 699,
    XXBYTE_VB_ID_LATEIDCALL = 700,
    XXBYTE_VB_ID_LATEIDCALLLDVAR = 701,
    XXBYTE_VB_ID_LATEIDCALLST = 702,
    XXBYTE_VB_ID_LATEIDSTAD = 703,
    XXBYTE_VB_ID_LATEMEMNAMEDCALL = 704,
    XXBYTE_VB_ID_LATEMEMNAMEDCALLLDVAR = 705,
    XXBYTE_VB_ID_LATEMEMNAMEDCALLST = 706,
    XXBYTE_VB_ID_LATEMEMNAMEDSTAD = 707,
    XXBYTE_VB_ID_LATEIDNAMEDCALL = 708,
    XXBYTE_VB_ID_LATEIDNAMEDCALLLDVAR = 709,
    XXBYTE_VB_ID_LATEIDNAMEDCALLST = 710,
    XXBYTE_VB_ID_LATEIDNAMEDSTAD = 711,
    XXBYTE_VB_ID_VARINDEXLDVAR = 712,
    XXBYTE_VB_ID_VARINDEXLDRFVAR = 713,
    XXBYTE_VB_ID_VARINDEXST = 714,
    XXBYTE_VB_ID_VARINDEXSTAD = 715,
    XXBYTE_VB_ID_LITR8 = 716,
    XXBYTE_VB_ID_LITR8FP = 717,
    XXBYTE_VB_ID_LITVARI4 = 718,
    XXBYTE_VB_ID_LITVARR4 = 719,
    XXBYTE_VB_ID_LITVARCY = 720,
    XXBYTE_VB_ID_LITVARR8 = 721,
    XXBYTE_VB_ID_LITVARDATE = 722,
    XXBYTE_VB_ID_CSTRBOOL = 723,
    XXBYTE_VB_ID_CSTRDATE = 724,
    XXBYTE_VB_ID_CDATESTR = 725,
    XXBYTE_VB_ID_FREESTRNOPOP = 726,
    XXBYTE_VB_ID_FREEVARNOPOP = 727,
    XXBYTE_VB_ID_FREEADNOPOP = 728,
    XXBYTE_VB_ID_ERASENOPOP = 729,
    XXBYTE_VB_ID_WMEMLDUI1 = 730,
    XXBYTE_VB_ID_WMEMLDI2 = 731,
    XXBYTE_VB_ID_WMEMLDSTR = 732,
    XXBYTE_VB_ID_WMEMLDCY = 733,
    XXBYTE_VB_ID_WMEMLDRFVAR = 734,
    XXBYTE_VB_ID_WMEMLDFPR4 = 735,
    XXBYTE_VB_ID_WMEMLDFPR8 = 736,
    XXBYTE_VB_ID_WMEMLDVAR = 737,
    XXBYTE_VB_ID_WMEMSTUI1 = 738,
    XXBYTE_VB_ID_WMEMSTI2 = 739,
    XXBYTE_VB_ID_WMEMSTR4 = 740,
    XXBYTE_VB_ID_WMEMSTR8 = 741,
    XXBYTE_VB_ID_WMEMSTVAR = 742,
    XXBYTE_VB_ID_WMEMSTSTR = 743,
    XXBYTE_VB_ID_WMEMSTAD = 744,
    XXBYTE_VB_ID_WMEMSTFPR4 = 745,
    XXBYTE_VB_ID_WMEMSTFPR8 = 746,
    XXBYTE_VB_ID_WMEMSTVARAD = 747,
    XXBYTE_VB_ID_WMEMSTVARADFUNC = 748,
    XXBYTE_VB_ID_WMEMSTVARUNK = 749,
    XXBYTE_VB_ID_WMEMSTVARUNKFUNC = 750,
    XXBYTE_VB_ID_WMEMSTADFUNC = 751,
    XXBYTE_VB_ID_WMEMSTVARCOPY = 752,
    XXBYTE_VB_ID_WMEMSTSTRCOPY = 753,
    XXBYTE_VB_ID_VARINDEXLDRFVARLOCK = 754,
    XXBYTE_VB_ID_ASSIGNRECORD = 755,
    XXBYTE_VB_ID_DESTRUCTANSIOFRAME = 756,
    XXBYTE_VB_ID_FSTVARZERO = 757,
    XXBYTE_VB_ID_VERIFYVAROBJ = 758,
    XXBYTE_VB_ID_VERIFYPVAROBJ = 759,
    XXBYTE_VB_ID_FNINSTRB4 = 760,
    XXBYTE_VB_ID_FNINSTRB4VAR = 761,
    XXBYTE_VB_ID_FNINSTR4 = 762,
    XXBYTE_VB_ID_FNINSTR4VAR = 763,
    XXBYTE_VB_ID_FNSTRCOMP3 = 764,
    XXBYTE_VB_ID_FNSTRCOMP3VAR = 765,
    XXBYTE_VB_ID_STARYMOVE = 766,
    XXBYTE_VB_ID_STARYCOPY = 767,
    XXBYTE_VB_ID_STARYRECMOVE = 768,
    XXBYTE_VB_ID_STARYRECCOPY = 769,
    XXBYTE_VB_ID_ARYINRECLDPR = 770,
    XXBYTE_VB_ID_ARYINRECLDRF = 771,
    XXBYTE_VB_ID_CEXTINSTUNK = 772,
    XXBYTE_VB_ID_ISTVARCOPYOBJ = 773,
    XXBYTE_VB_ID_ARRAYREBASE1VAR = 774,
    XXBYTE_VB_ID_ASSERT = 775,
    XXBYTE_VB_ID_RAISEEVENT = 776,
    XXBYTE_VB_ID_PRINTOBJECT = 777,
    XXBYTE_VB_ID_PRINTFILE = 778,
    XXBYTE_VB_ID_WRITEFILE = 779,
    XXBYTE_VB_ID_INPUTFILE = 780,
    XXBYTE_VB_ID_GETRECFXSTR3 = 781,
    XXBYTE_VB_ID_GETRECFXSTR4 = 782,
    XXBYTE_VB_ID_PUTRECFXSTR3 = 783,
    XXBYTE_VB_ID_PUTRECFXSTR4 = 784,
    XXBYTE_VB_ID_GETRECOWN3 = 785,
    XXBYTE_VB_ID_GETRECOWN4 = 786,
    XXBYTE_VB_ID_PUTRECOWN3 = 787,
    XXBYTE_VB_ID_PUTRECOWN4 = 788,
    XXBYTE_VB_ID_CBOOLVARNULL = 789,
    XXBYTE_VB_ID_IMPADCALLNONVIRT = 790,
    XXBYTE_VB_ID_DESTRUCTRECORD = 791,
    XXBYTE_VB_ID_ZERORETVAL = 792,
    XXBYTE_VB_ID_ZERORETVALVAR = 793,
    XXBYTE_VB_ID_EXITPROCCBHRESULT = 794,
    XXBYTE_VB_ID_EXITPROCFRAMECBHRESULT = 795,
    XXBYTE_VB_ID_ERASEDESTRKEEPDATA = 796,
    XXBYTE_VB_ID_CDARGREFUDT = 797,
    XXBYTE_VB_ID_CVARREFUDT = 798,
    XXBYTE_VB_ID_CVARUDT = 799,
    XXBYTE_VB_ID_STUDTVAR = 800,
    XXBYTE_VB_ID_STARYVAR = 801,
    XXBYTE_VB_ID_COPYBYTESZERO = 802,
    XXBYTE_VB_ID_FLDZEROARY = 803,
    XXBYTE_VB_ID_CVARARYUDT = 804,
    XXBYTE_VB_ID_REDIMVARUDT = 805,
    XXBYTE_VB_ID_REDIMPRESERVEVARUDT = 806,
    XXBYTE_VB_ID_VARLATEMEMLDRFVAR = 807,
    XXBYTE_VB_ID_VARLATEMEMCALLLDRFVAR = 808,
    XXBYTE_VB_ID_VARLATEMEMLDVAR = 809,
    XXBYTE_VB_ID_VARLATEMEMCALLLDVAR = 810,
    XXBYTE_VB_ID_VARLATEMEMST = 811,
    XXBYTE_VB_ID_VARLATEMEMCALLST = 812,
    XXBYTE_VB_ID_VARLATEMEMSTAD = 813,
    XXBYTE_VB_ID_COUNT = 814
} xxbyte_vb_id;

/*
 * Reads entry index (< table_count) of the inline list of a variable-length
 * instruction. entry receives the operand the entry encodes: INDEX FRAME
 * for FFree*, BRANCH for OnGoto and OnGosub, an 8-bit IMMEDIATE for the
 * GetRecOwner/PutRecOwner data, INDEX CONSTANT for LateMemNamed* argument
 * names and a 32-bit IMMEDIATE for LateIdNamed* argument DISPIDs.
 */
XXBYTE_API xxbyte_status xxbyte_vb_list_entry(const xxbyte_instruction *instruction, uint32_t index, xxbyte_operand *entry);

/*
 * The procedure descriptor (ProcDscInfo, RTMI in the runtime's symbols)
 * that follows each P-code procedure; the method table of a P-code object
 * (ObjectInfo.lpMethods) points at these descriptors. The proc_size bytes
 * before the descriptor are the procedure's P-code followed by 0 to 3
 * filler bytes that align the descriptor to four bytes: in compiler output
 * proc_size is the code length rounded up to a multiple of four. The
 * filler is not always zero and may decode as bogus instructions or fail
 * to decode; xxbyte_vb_proc_code_size finds where the code ends.
 */
typedef struct xxbyte_vb_proc_desc {
    uint32_t object_info; /* address of the owning object's ObjectInfo */
    uint16_t field_4;     /* undocumented */
    uint16_t frame_size;  /* bytes of the procedure's stack frame */
    uint16_t proc_size;   /* bytes of P-code and filler before the
                             descriptor */
} xxbyte_vb_proc_desc;

#define XXBYTE_VB_PROC_DESC_SIZE 10u

/* Parses the fixed fields of the descriptor at data[0]. */
XXBYTE_API xxbyte_status xxbyte_vb_parse_proc_desc(const uint8_t *data, size_t size, xxbyte_vb_proc_desc *desc);

/*
 * Parses the descriptor at data[desc_offset] and stores the offset of the
 * procedure's first P-code byte in *code_offset; the code and its filler
 * are desc->proc_size bytes long. Fails with
 * XXBYTE_STATUS_INVALID_INSTRUCTION when proc_size is zero or the code
 * would start before data[0].
 */
XXBYTE_API xxbyte_status xxbyte_vb_locate_proc(const uint8_t *data, size_t size, size_t desc_offset, xxbyte_vb_proc_desc *desc, size_t *code_offset);

/*
 * The length of a procedure's P-code without the alignment filler, from
 * the proc_size bytes at code (see xxbyte_vb_proc_desc). Decodes linearly
 * from code[0] with each instruction's offset as its address and stores in
 * *code_size the end of the first instruction that
 *   - transfers control unconditionally (XXBYTE_GROUP_STOP: Exit*, End,
 *     Branch, Error, ...),
 *   - ends at most 3 bytes before proc_size, and
 *   - is not followed by code, that is no branch target decoded so far
 *     (operands and OnGoto/OnGosub entries below proc_size) lies at or
 *     past its end.
 * Returns the status of the first instruction that fails to decode
 * (XXBYTE_STATUS_TRUNCATED when it runs past proc_size),
 * XXBYTE_STATUS_END_OF_INPUT when the code ends without such an
 * instruction (also for proc_size 0), XXBYTE_STATUS_UNSUPPORTED_MODE or
 * XXBYTE_STATUS_INVALID_ARGUMENT; *code_size is 0 on failure.
 */
XXBYTE_API xxbyte_status xxbyte_vb_proc_code_size(uint32_t mode, const uint8_t *code, size_t proc_size, size_t *code_size);

/*
 * Container listing (xxbyte_disasm_file, "xxbyte_cli -f vb -F"): a compiled
 * Visual Basic 5/6 PE32 i386 image (EXE, DLL or OCX). The VB header
 * ("VB5!", EXEPROJECTINFO) is found through the entry point's
 * "push offset VBHeader; call ThunRTMain", else as the first "VB5!" whose
 * ProjectInfo (version 0x1F4) and object table lie in the file. The listing
 * walks ProjectInfo -> object table -> public object descriptors ->
 * ObjectInfo, and lists every P-code procedure of every object: the
 * descriptors (xxbyte_vb_proc_desc) in ObjectInfo's method table whose
 * object_info points back at that ObjectInfo, in method order, each code
 * body cut at xxbyte_vb_proc_code_size (the whole proc_size when that
 * fails). Lines:
 *   ; Visual Basic 6 P-code project "Project1": VB header 0x00401048, 2 objects
 *   ; object "Form1": type 0x18083, ObjectInfo 0x004013A0, 3 methods (3 P-code), 9 constants
 *   ; procedure Form1.Command1_Click: RTMI 0x00401600, code 0x004015D8, 0x26 bytes + 0x2 filler, frame 0x5C
 * then the procedure's listing with addresses relative to its first P-code
 * byte (the space branch targets use). A native-code project (ProjectInfo
 * lpNativeCode set) lists its objects and "; native code: no P-code
 * procedures". XXBYTE_MODE_AUTO decodes MSVBVM50 opcodes when the image
 * imports MSVBVM50.DLL and not MSVBVM60.DLL, else MSVBVM60 opcodes.
 *
 * Procedure names: Object.Control_Event for event handlers, from the
 * optional object info's control list (controls, their GUIDs and event
 * tables, whose entries are stubs that load the descriptor), with event
 * names from the selected MSVBVM50/MSVBVM60 class table in event-sink slot order for the
 * intrinsic controls (Form, CommandButton, TextBox, Timer, Menu, ...; slot 6
 * of a Form is Load) and Event<slot> for other controls or a count that does
 * not match; Object.Name for methods with a name in the public object
 * descriptor's name table; Object.Proc_<method index> otherwise.
 *
 * The listing's resolver names constant-pool operands (INDEX CONSTANT and
 * INDEX IMPORT, list entries included) by what the pool entry points at:
 *   jmp [IAT] stub        DLL!Name, MSVBVM60.DLL ordinals by their export
 *                         names ("MSVBVM60.DLL!rtcMsgBox"), others "DLL!#595"
 *   Declare stub          lib!function from its DeclareInfo
 *                         ("kernel32!GetTickCount")
 *   P-code call stub      the procedure's name ("Module1.DoWork")
 *   GUID                  "{33AD4ED9-6699-11CF-B70C-00AA0060D393}" for VCall*
 *                         interfaces and New* classes
 *   string                for mnemonics with "Str" or "Late" (LitStr,
 *                         LitVarStr, LateMem*): a BSTR literal or a
 *                         NUL-terminated UTF-16 member name, quoted with C
 *                         escapes (\", \\, \r, \n, \t, \xNN, \uNNNN) and cut
 *                         at 120 characters for literals only. Late-bound
 *                         member names are never abbreviated; names that do
 *                         not fit the resolver buffer retain the numeric index.
 *                         A null pool entry is ""
 * and keeps the numeric form otherwise (global variable slots of ImpAdLd*
 * and ImpAdSt*, record descriptors, entries outside the pool).
 * VB5 ordinal names are pinned to MSVBVM50 5.2.82.44 exports.
 * Limitations: ActiveX controls' events
 * are Event<slot>; class modules' Class_Initialize/Class_Terminate and
 * other unnamed private procedures are Proc_<n>.
 */

/* Public encoding recipe, version 1. Strings are immutable library-owned data.
 * Lookup accepts mode 0 (VB6), 5 or 6 and opcode 00..FA or FB00..FFFF.
 * Invalid slots return INVALID_INSTRUCTION; out is cleared on failure.
 * size is zero for variable layouts; opcode_size is one or two.
 * Layout field codes are documented in docs/VB_RECIPES.md.
 * EXACT formatting appends .opHH/.opHHHH and uses bits32/bits64 for IEEE
 * literals and bits16 for UI1 (semantic low byte, raw word in operand.extra).
 * It suppresses resolver substitutions. Other families ignore EXACT.
 */
#define XXBYTE_VB_RECIPE_API 1
 typedef struct xxbyte_vb_recipe {
    uint32_t opcode, id, group, size, opcode_size;
    const char *name;
    const char *layout;
} xxbyte_vb_recipe;
XXBYTE_API xxbyte_status xxbyte_vb_get_recipe(uint32_t mode, uint32_t opcode, xxbyte_vb_recipe *out);

#ifdef __cplusplus
}
#endif

#endif
