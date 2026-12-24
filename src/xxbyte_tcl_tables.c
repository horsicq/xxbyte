/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Instruction tables of Tcl 8.6 and 9.0, generated from the libraries'
 * own tables (TclGetInstructionTable; see tools/tcl/README.md).
 */

#include "xxbyte_tcl_internal.h"

#if XXBYTE_USE_TCL

/* BEGIN GENERATED (tools/tcl/generate_tables.py) */
#define XXBYTE_TCL_NAME_COUNT 199u
static const char *const tcl_names[XXBYTE_TCL_NAME_COUNT] = {
    NULL,
    "done",
    "push1",
    "push4",
    "pop",
    "dup",
    "strcat",
    "invokeStk1",
    "invokeStk4",
    "evalStk",
    "exprStk",
    "loadScalar1",
    "loadScalar4",
    "loadScalarStk",
    "loadArray1",
    "loadArray4",
    "loadArrayStk",
    "loadStk",
    "storeScalar1",
    "storeScalar4",
    "storeScalarStk",
    "storeArray1",
    "storeArray4",
    "storeArrayStk",
    "storeStk",
    "incrScalar1",
    "incrScalarStk",
    "incrArray1",
    "incrArrayStk",
    "incrStk",
    "incrScalar1Imm",
    "incrScalarStkImm",
    "incrArray1Imm",
    "incrArrayStkImm",
    "incrStkImm",
    "jump1",
    "jump4",
    "jumpTrue1",
    "jumpTrue4",
    "jumpFalse1",
    "jumpFalse4",
    "lor",
    "land",
    "bitor",
    "bitxor",
    "bitand",
    "eq",
    "neq",
    "lt",
    "gt",
    "le",
    "ge",
    "lshift",
    "rshift",
    "add",
    "sub",
    "mult",
    "div",
    "mod",
    "uplus",
    "uminus",
    "bitnot",
    "not",
    "callBuiltinFunc1",
    "callFunc1",
    "tryCvtToNumeric",
    "break",
    "continue",
    "foreach_start4",
    "foreach_step4",
    "beginCatch4",
    "endCatch",
    "pushResult",
    "pushReturnCode",
    "streq",
    "strneq",
    "strcmp",
    "strlen",
    "strindex",
    "strmatch",
    "list",
    "listIndex",
    "listLength",
    "appendScalar1",
    "appendScalar4",
    "appendArray1",
    "appendArray4",
    "appendArrayStk",
    "appendStk",
    "lappendScalar1",
    "lappendScalar4",
    "lappendArray1",
    "lappendArray4",
    "lappendArrayStk",
    "lappendStk",
    "lindexMulti",
    "over",
    "lsetList",
    "lsetFlat",
    "returnImm",
    "expon",
    "expandStart",
    "expandStkTop",
    "invokeExpanded",
    "listIndexImm",
    "listRangeImm",
    "startCommand",
    "listIn",
    "listNotIn",
    "pushReturnOpts",
    "returnStk",
    "dictGet",
    "dictSet",
    "dictUnset",
    "dictIncrImm",
    "dictAppend",
    "dictLappend",
    "dictFirst",
    "dictNext",
    "dictDone",
    "dictUpdateStart",
    "dictUpdateEnd",
    "jumpTable",
    "upvar",
    "nsupvar",
    "variable",
    "syntax",
    "reverse",
    "regexp",
    "existScalar",
    "existArray",
    "existArrayStk",
    "existStk",
    "nop",
    "returnCodeBranch",
    "unsetScalar",
    "unsetArray",
    "unsetArrayStk",
    "unsetStk",
    "dictExpand",
    "dictRecombineStk",
    "dictRecombineImm",
    "dictExists",
    "verifyDict",
    "strmap",
    "strfind",
    "strrfind",
    "strrangeImm",
    "strrange",
    "yield",
    "coroName",
    "tailcall",
    "currentNamespace",
    "infoLevelNumber",
    "infoLevelArgs",
    "resolveCmd",
    "tclooSelf",
    "tclooClass",
    "tclooNamespace",
    "tclooIsObject",
    "arrayExistsStk",
    "arrayExistsImm",
    "arrayMakeStk",
    "arrayMakeImm",
    "invokeReplace",
    "listConcat",
    "expandDrop",
    "foreach_start",
    "foreach_step",
    "foreach_end",
    "lmap_collect",
    "strtrim",
    "strtrimLeft",
    "strtrimRight",
    "concatStk",
    "strcaseUpper",
    "strcaseLower",
    "strcaseTitle",
    "strreplace",
    "originCmd",
    "tclooNext",
    "tclooNextClass",
    "yieldToInvoke",
    "numericType",
    "tryCvtToBoolean",
    "strclass",
    "lappendList",
    "lappendListArray",
    "lappendListArrayStk",
    "lappendListStk",
    "clockRead",
    "dictGetDef",
    "strlt",
    "strgt",
    "strle",
    "strge",
    "lreplace4",
    "constImm",
    "constStk",
};

static const uint16_t tcl_groups[XXBYTE_TCL_NAME_COUNT] = {
    0,
    XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP, /* done */
    XXBYTE_GROUP_NONE, /* push1 */
    XXBYTE_GROUP_NONE, /* push4 */
    XXBYTE_GROUP_NONE, /* pop */
    XXBYTE_GROUP_NONE, /* dup */
    XXBYTE_GROUP_NONE, /* strcat */
    XXBYTE_GROUP_CALL, /* invokeStk1 */
    XXBYTE_GROUP_CALL, /* invokeStk4 */
    XXBYTE_GROUP_CALL, /* evalStk */
    XXBYTE_GROUP_CALL, /* exprStk */
    XXBYTE_GROUP_NONE, /* loadScalar1 */
    XXBYTE_GROUP_NONE, /* loadScalar4 */
    XXBYTE_GROUP_NONE, /* loadScalarStk */
    XXBYTE_GROUP_NONE, /* loadArray1 */
    XXBYTE_GROUP_NONE, /* loadArray4 */
    XXBYTE_GROUP_NONE, /* loadArrayStk */
    XXBYTE_GROUP_NONE, /* loadStk */
    XXBYTE_GROUP_NONE, /* storeScalar1 */
    XXBYTE_GROUP_NONE, /* storeScalar4 */
    XXBYTE_GROUP_NONE, /* storeScalarStk */
    XXBYTE_GROUP_NONE, /* storeArray1 */
    XXBYTE_GROUP_NONE, /* storeArray4 */
    XXBYTE_GROUP_NONE, /* storeArrayStk */
    XXBYTE_GROUP_NONE, /* storeStk */
    XXBYTE_GROUP_NONE, /* incrScalar1 */
    XXBYTE_GROUP_NONE, /* incrScalarStk */
    XXBYTE_GROUP_NONE, /* incrArray1 */
    XXBYTE_GROUP_NONE, /* incrArrayStk */
    XXBYTE_GROUP_NONE, /* incrStk */
    XXBYTE_GROUP_NONE, /* incrScalar1Imm */
    XXBYTE_GROUP_NONE, /* incrScalarStkImm */
    XXBYTE_GROUP_NONE, /* incrArray1Imm */
    XXBYTE_GROUP_NONE, /* incrArrayStkImm */
    XXBYTE_GROUP_NONE, /* incrStkImm */
    XXBYTE_GROUP_JUMP | XXBYTE_GROUP_STOP, /* jump1 */
    XXBYTE_GROUP_JUMP | XXBYTE_GROUP_STOP, /* jump4 */
    XXBYTE_GROUP_CONDITIONAL, /* jumpTrue1 */
    XXBYTE_GROUP_CONDITIONAL, /* jumpTrue4 */
    XXBYTE_GROUP_CONDITIONAL, /* jumpFalse1 */
    XXBYTE_GROUP_CONDITIONAL, /* jumpFalse4 */
    XXBYTE_GROUP_NONE, /* lor */
    XXBYTE_GROUP_NONE, /* land */
    XXBYTE_GROUP_NONE, /* bitor */
    XXBYTE_GROUP_NONE, /* bitxor */
    XXBYTE_GROUP_NONE, /* bitand */
    XXBYTE_GROUP_NONE, /* eq */
    XXBYTE_GROUP_NONE, /* neq */
    XXBYTE_GROUP_NONE, /* lt */
    XXBYTE_GROUP_NONE, /* gt */
    XXBYTE_GROUP_NONE, /* le */
    XXBYTE_GROUP_NONE, /* ge */
    XXBYTE_GROUP_NONE, /* lshift */
    XXBYTE_GROUP_NONE, /* rshift */
    XXBYTE_GROUP_NONE, /* add */
    XXBYTE_GROUP_NONE, /* sub */
    XXBYTE_GROUP_NONE, /* mult */
    XXBYTE_GROUP_NONE, /* div */
    XXBYTE_GROUP_NONE, /* mod */
    XXBYTE_GROUP_NONE, /* uplus */
    XXBYTE_GROUP_NONE, /* uminus */
    XXBYTE_GROUP_NONE, /* bitnot */
    XXBYTE_GROUP_NONE, /* not */
    XXBYTE_GROUP_NONE, /* callBuiltinFunc1 */
    XXBYTE_GROUP_NONE, /* callFunc1 */
    XXBYTE_GROUP_NONE, /* tryCvtToNumeric */
    XXBYTE_GROUP_THROW | XXBYTE_GROUP_STOP, /* break */
    XXBYTE_GROUP_THROW | XXBYTE_GROUP_STOP, /* continue */
    XXBYTE_GROUP_NONE, /* foreach_start4 */
    XXBYTE_GROUP_NONE, /* foreach_step4 */
    XXBYTE_GROUP_NONE, /* beginCatch4 */
    XXBYTE_GROUP_NONE, /* endCatch */
    XXBYTE_GROUP_NONE, /* pushResult */
    XXBYTE_GROUP_NONE, /* pushReturnCode */
    XXBYTE_GROUP_NONE, /* streq */
    XXBYTE_GROUP_NONE, /* strneq */
    XXBYTE_GROUP_NONE, /* strcmp */
    XXBYTE_GROUP_NONE, /* strlen */
    XXBYTE_GROUP_NONE, /* strindex */
    XXBYTE_GROUP_NONE, /* strmatch */
    XXBYTE_GROUP_NONE, /* list */
    XXBYTE_GROUP_NONE, /* listIndex */
    XXBYTE_GROUP_NONE, /* listLength */
    XXBYTE_GROUP_NONE, /* appendScalar1 */
    XXBYTE_GROUP_NONE, /* appendScalar4 */
    XXBYTE_GROUP_NONE, /* appendArray1 */
    XXBYTE_GROUP_NONE, /* appendArray4 */
    XXBYTE_GROUP_NONE, /* appendArrayStk */
    XXBYTE_GROUP_NONE, /* appendStk */
    XXBYTE_GROUP_NONE, /* lappendScalar1 */
    XXBYTE_GROUP_NONE, /* lappendScalar4 */
    XXBYTE_GROUP_NONE, /* lappendArray1 */
    XXBYTE_GROUP_NONE, /* lappendArray4 */
    XXBYTE_GROUP_NONE, /* lappendArrayStk */
    XXBYTE_GROUP_NONE, /* lappendStk */
    XXBYTE_GROUP_NONE, /* lindexMulti */
    XXBYTE_GROUP_NONE, /* over */
    XXBYTE_GROUP_NONE, /* lsetList */
    XXBYTE_GROUP_NONE, /* lsetFlat */
    XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP, /* returnImm */
    XXBYTE_GROUP_NONE, /* expon */
    XXBYTE_GROUP_NONE, /* expandStart */
    XXBYTE_GROUP_NONE, /* expandStkTop */
    XXBYTE_GROUP_CALL, /* invokeExpanded */
    XXBYTE_GROUP_NONE, /* listIndexImm */
    XXBYTE_GROUP_NONE, /* listRangeImm */
    XXBYTE_GROUP_NONE, /* startCommand */
    XXBYTE_GROUP_NONE, /* listIn */
    XXBYTE_GROUP_NONE, /* listNotIn */
    XXBYTE_GROUP_NONE, /* pushReturnOpts */
    XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP, /* returnStk */
    XXBYTE_GROUP_NONE, /* dictGet */
    XXBYTE_GROUP_NONE, /* dictSet */
    XXBYTE_GROUP_NONE, /* dictUnset */
    XXBYTE_GROUP_NONE, /* dictIncrImm */
    XXBYTE_GROUP_NONE, /* dictAppend */
    XXBYTE_GROUP_NONE, /* dictLappend */
    XXBYTE_GROUP_NONE, /* dictFirst */
    XXBYTE_GROUP_NONE, /* dictNext */
    XXBYTE_GROUP_NONE, /* dictDone */
    XXBYTE_GROUP_NONE, /* dictUpdateStart */
    XXBYTE_GROUP_NONE, /* dictUpdateEnd */
    XXBYTE_GROUP_SWITCH, /* jumpTable */
    XXBYTE_GROUP_NONE, /* upvar */
    XXBYTE_GROUP_NONE, /* nsupvar */
    XXBYTE_GROUP_NONE, /* variable */
    XXBYTE_GROUP_THROW | XXBYTE_GROUP_STOP, /* syntax */
    XXBYTE_GROUP_NONE, /* reverse */
    XXBYTE_GROUP_NONE, /* regexp */
    XXBYTE_GROUP_NONE, /* existScalar */
    XXBYTE_GROUP_NONE, /* existArray */
    XXBYTE_GROUP_NONE, /* existArrayStk */
    XXBYTE_GROUP_NONE, /* existStk */
    XXBYTE_GROUP_NONE, /* nop */
    XXBYTE_GROUP_CONDITIONAL, /* returnCodeBranch */
    XXBYTE_GROUP_NONE, /* unsetScalar */
    XXBYTE_GROUP_NONE, /* unsetArray */
    XXBYTE_GROUP_NONE, /* unsetArrayStk */
    XXBYTE_GROUP_NONE, /* unsetStk */
    XXBYTE_GROUP_NONE, /* dictExpand */
    XXBYTE_GROUP_NONE, /* dictRecombineStk */
    XXBYTE_GROUP_NONE, /* dictRecombineImm */
    XXBYTE_GROUP_NONE, /* dictExists */
    XXBYTE_GROUP_NONE, /* verifyDict */
    XXBYTE_GROUP_NONE, /* strmap */
    XXBYTE_GROUP_NONE, /* strfind */
    XXBYTE_GROUP_NONE, /* strrfind */
    XXBYTE_GROUP_NONE, /* strrangeImm */
    XXBYTE_GROUP_NONE, /* strrange */
    XXBYTE_GROUP_CALL, /* yield */
    XXBYTE_GROUP_NONE, /* coroName */
    XXBYTE_GROUP_CALL | XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP, /* tailcall */
    XXBYTE_GROUP_NONE, /* currentNamespace */
    XXBYTE_GROUP_NONE, /* infoLevelNumber */
    XXBYTE_GROUP_NONE, /* infoLevelArgs */
    XXBYTE_GROUP_NONE, /* resolveCmd */
    XXBYTE_GROUP_NONE, /* tclooSelf */
    XXBYTE_GROUP_NONE, /* tclooClass */
    XXBYTE_GROUP_NONE, /* tclooNamespace */
    XXBYTE_GROUP_NONE, /* tclooIsObject */
    XXBYTE_GROUP_NONE, /* arrayExistsStk */
    XXBYTE_GROUP_NONE, /* arrayExistsImm */
    XXBYTE_GROUP_NONE, /* arrayMakeStk */
    XXBYTE_GROUP_NONE, /* arrayMakeImm */
    XXBYTE_GROUP_CALL, /* invokeReplace */
    XXBYTE_GROUP_NONE, /* listConcat */
    XXBYTE_GROUP_NONE, /* expandDrop */
    XXBYTE_GROUP_NONE, /* foreach_start */
    XXBYTE_GROUP_NONE, /* foreach_step */
    XXBYTE_GROUP_NONE, /* foreach_end */
    XXBYTE_GROUP_NONE, /* lmap_collect */
    XXBYTE_GROUP_NONE, /* strtrim */
    XXBYTE_GROUP_NONE, /* strtrimLeft */
    XXBYTE_GROUP_NONE, /* strtrimRight */
    XXBYTE_GROUP_NONE, /* concatStk */
    XXBYTE_GROUP_NONE, /* strcaseUpper */
    XXBYTE_GROUP_NONE, /* strcaseLower */
    XXBYTE_GROUP_NONE, /* strcaseTitle */
    XXBYTE_GROUP_NONE, /* strreplace */
    XXBYTE_GROUP_NONE, /* originCmd */
    XXBYTE_GROUP_CALL, /* tclooNext */
    XXBYTE_GROUP_CALL, /* tclooNextClass */
    XXBYTE_GROUP_CALL, /* yieldToInvoke */
    XXBYTE_GROUP_NONE, /* numericType */
    XXBYTE_GROUP_NONE, /* tryCvtToBoolean */
    XXBYTE_GROUP_NONE, /* strclass */
    XXBYTE_GROUP_NONE, /* lappendList */
    XXBYTE_GROUP_NONE, /* lappendListArray */
    XXBYTE_GROUP_NONE, /* lappendListArrayStk */
    XXBYTE_GROUP_NONE, /* lappendListStk */
    XXBYTE_GROUP_NONE, /* clockRead */
    XXBYTE_GROUP_NONE, /* dictGetDef */
    XXBYTE_GROUP_NONE, /* strlt */
    XXBYTE_GROUP_NONE, /* strgt */
    XXBYTE_GROUP_NONE, /* strle */
    XXBYTE_GROUP_NONE, /* strge */
    XXBYTE_GROUP_NONE, /* lreplace4 */
    XXBYTE_GROUP_NONE, /* constImm */
    XXBYTE_GROUP_NONE, /* constStk */
};

/* Tcl 8.6: 190 opcodes. {id, size, stack effect (-128: variable), operand types} */
#define TCL_OPCODES_86 190u
static const tcl_op tcl_ops_86[TCL_OPCODES_86] = {
    {1, 1, -1, {0, 0}}, /*   0 done */
    {2, 2, 1, {11, 0}}, /*   1 push1 */
    {3, 5, 1, {12, 0}}, /*   2 push4 */
    {4, 1, -1, {0, 0}}, /*   3 pop */
    {5, 1, 1, {0, 0}}, /*   4 dup */
    {6, 2, -128, {3, 0}}, /*   5 strcat */
    {7, 2, -128, {3, 0}}, /*   6 invokeStk1 */
    {8, 5, -128, {4, 0}}, /*   7 invokeStk4 */
    {9, 1, 0, {0, 0}}, /*   8 evalStk */
    {10, 1, 0, {0, 0}}, /*   9 exprStk */
    {11, 2, 1, {6, 0}}, /*  10 loadScalar1 */
    {12, 5, 1, {7, 0}}, /*  11 loadScalar4 */
    {13, 1, 0, {0, 0}}, /*  12 loadScalarStk */
    {14, 2, 0, {6, 0}}, /*  13 loadArray1 */
    {15, 5, 0, {7, 0}}, /*  14 loadArray4 */
    {16, 1, -1, {0, 0}}, /*  15 loadArrayStk */
    {17, 1, 0, {0, 0}}, /*  16 loadStk */
    {18, 2, 0, {6, 0}}, /*  17 storeScalar1 */
    {19, 5, 0, {7, 0}}, /*  18 storeScalar4 */
    {20, 1, -1, {0, 0}}, /*  19 storeScalarStk */
    {21, 2, -1, {6, 0}}, /*  20 storeArray1 */
    {22, 5, -1, {7, 0}}, /*  21 storeArray4 */
    {23, 1, -2, {0, 0}}, /*  22 storeArrayStk */
    {24, 1, -1, {0, 0}}, /*  23 storeStk */
    {25, 2, 0, {6, 0}}, /*  24 incrScalar1 */
    {26, 1, -1, {0, 0}}, /*  25 incrScalarStk */
    {27, 2, -1, {6, 0}}, /*  26 incrArray1 */
    {28, 1, -2, {0, 0}}, /*  27 incrArrayStk */
    {29, 1, -1, {0, 0}}, /*  28 incrStk */
    {30, 3, 1, {6, 1}}, /*  29 incrScalar1Imm */
    {31, 2, 0, {1, 0}}, /*  30 incrScalarStkImm */
    {32, 3, 0, {6, 1}}, /*  31 incrArray1Imm */
    {33, 2, -1, {1, 0}}, /*  32 incrArrayStkImm */
    {34, 2, 0, {1, 0}}, /*  33 incrStkImm */
    {35, 2, 0, {9, 0}}, /*  34 jump1 */
    {36, 5, 0, {10, 0}}, /*  35 jump4 */
    {37, 2, -1, {9, 0}}, /*  36 jumpTrue1 */
    {38, 5, -1, {10, 0}}, /*  37 jumpTrue4 */
    {39, 2, -1, {9, 0}}, /*  38 jumpFalse1 */
    {40, 5, -1, {10, 0}}, /*  39 jumpFalse4 */
    {41, 1, -1, {0, 0}}, /*  40 lor */
    {42, 1, -1, {0, 0}}, /*  41 land */
    {43, 1, -1, {0, 0}}, /*  42 bitor */
    {44, 1, -1, {0, 0}}, /*  43 bitxor */
    {45, 1, -1, {0, 0}}, /*  44 bitand */
    {46, 1, -1, {0, 0}}, /*  45 eq */
    {47, 1, -1, {0, 0}}, /*  46 neq */
    {48, 1, -1, {0, 0}}, /*  47 lt */
    {49, 1, -1, {0, 0}}, /*  48 gt */
    {50, 1, -1, {0, 0}}, /*  49 le */
    {51, 1, -1, {0, 0}}, /*  50 ge */
    {52, 1, -1, {0, 0}}, /*  51 lshift */
    {53, 1, -1, {0, 0}}, /*  52 rshift */
    {54, 1, -1, {0, 0}}, /*  53 add */
    {55, 1, -1, {0, 0}}, /*  54 sub */
    {56, 1, -1, {0, 0}}, /*  55 mult */
    {57, 1, -1, {0, 0}}, /*  56 div */
    {58, 1, -1, {0, 0}}, /*  57 mod */
    {59, 1, 0, {0, 0}}, /*  58 uplus */
    {60, 1, 0, {0, 0}}, /*  59 uminus */
    {61, 1, 0, {0, 0}}, /*  60 bitnot */
    {62, 1, 0, {0, 0}}, /*  61 not */
    {63, 2, 1, {3, 0}}, /*  62 callBuiltinFunc1 */
    {64, 2, -128, {3, 0}}, /*  63 callFunc1 */
    {65, 1, 0, {0, 0}}, /*  64 tryCvtToNumeric */
    {66, 1, 0, {0, 0}}, /*  65 break */
    {67, 1, 0, {0, 0}}, /*  66 continue */
    {68, 5, 0, {8, 0}}, /*  67 foreach_start4 */
    {69, 5, 1, {8, 0}}, /*  68 foreach_step4 */
    {70, 5, 0, {4, 0}}, /*  69 beginCatch4 */
    {71, 1, 0, {0, 0}}, /*  70 endCatch */
    {72, 1, 1, {0, 0}}, /*  71 pushResult */
    {73, 1, 1, {0, 0}}, /*  72 pushReturnCode */
    {74, 1, -1, {0, 0}}, /*  73 streq */
    {75, 1, -1, {0, 0}}, /*  74 strneq */
    {76, 1, -1, {0, 0}}, /*  75 strcmp */
    {77, 1, 0, {0, 0}}, /*  76 strlen */
    {78, 1, -1, {0, 0}}, /*  77 strindex */
    {79, 2, -1, {1, 0}}, /*  78 strmatch */
    {80, 5, -128, {4, 0}}, /*  79 list */
    {81, 1, -1, {0, 0}}, /*  80 listIndex */
    {82, 1, 0, {0, 0}}, /*  81 listLength */
    {83, 2, 0, {6, 0}}, /*  82 appendScalar1 */
    {84, 5, 0, {7, 0}}, /*  83 appendScalar4 */
    {85, 2, -1, {6, 0}}, /*  84 appendArray1 */
    {86, 5, -1, {7, 0}}, /*  85 appendArray4 */
    {87, 1, -2, {0, 0}}, /*  86 appendArrayStk */
    {88, 1, -1, {0, 0}}, /*  87 appendStk */
    {89, 2, 0, {6, 0}}, /*  88 lappendScalar1 */
    {90, 5, 0, {7, 0}}, /*  89 lappendScalar4 */
    {91, 2, -1, {6, 0}}, /*  90 lappendArray1 */
    {92, 5, -1, {7, 0}}, /*  91 lappendArray4 */
    {93, 1, -2, {0, 0}}, /*  92 lappendArrayStk */
    {94, 1, -1, {0, 0}}, /*  93 lappendStk */
    {95, 5, -128, {4, 0}}, /*  94 lindexMulti */
    {96, 5, 1, {4, 0}}, /*  95 over */
    {97, 1, -2, {0, 0}}, /*  96 lsetList */
    {98, 5, -128, {4, 0}}, /*  97 lsetFlat */
    {99, 9, -1, {2, 4}}, /*  98 returnImm */
    {100, 1, -1, {0, 0}}, /*  99 expon */
    {101, 1, 0, {0, 0}}, /* 100 expandStart */
    {102, 5, 0, {4, 0}}, /* 101 expandStkTop */
    {103, 1, 0, {0, 0}}, /* 102 invokeExpanded */
    {104, 5, 0, {5, 0}}, /* 103 listIndexImm */
    {105, 9, 0, {5, 5}}, /* 104 listRangeImm */
    {106, 9, 0, {10, 4}}, /* 105 startCommand */
    {107, 1, -1, {0, 0}}, /* 106 listIn */
    {108, 1, -1, {0, 0}}, /* 107 listNotIn */
    {109, 1, 1, {0, 0}}, /* 108 pushReturnOpts */
    {110, 1, -1, {0, 0}}, /* 109 returnStk */
    {111, 5, -128, {4, 0}}, /* 110 dictGet */
    {112, 9, -128, {4, 7}}, /* 111 dictSet */
    {113, 9, -128, {4, 7}}, /* 112 dictUnset */
    {114, 9, 0, {2, 7}}, /* 113 dictIncrImm */
    {115, 5, -1, {7, 0}}, /* 114 dictAppend */
    {116, 5, -1, {7, 0}}, /* 115 dictLappend */
    {117, 5, 2, {7, 0}}, /* 116 dictFirst */
    {118, 5, 3, {7, 0}}, /* 117 dictNext */
    {119, 5, 0, {7, 0}}, /* 118 dictDone */
    {120, 9, 0, {7, 8}}, /* 119 dictUpdateStart */
    {121, 9, -1, {7, 8}}, /* 120 dictUpdateEnd */
    {122, 5, -1, {8, 0}}, /* 121 jumpTable */
    {123, 5, -1, {7, 0}}, /* 122 upvar */
    {124, 5, -1, {7, 0}}, /* 123 nsupvar */
    {125, 5, -1, {7, 0}}, /* 124 variable */
    {126, 9, -1, {2, 4}}, /* 125 syntax */
    {127, 5, 0, {4, 0}}, /* 126 reverse */
    {128, 2, -1, {1, 0}}, /* 127 regexp */
    {129, 5, 1, {7, 0}}, /* 128 existScalar */
    {130, 5, 0, {7, 0}}, /* 129 existArray */
    {131, 1, -1, {0, 0}}, /* 130 existArrayStk */
    {132, 1, 0, {0, 0}}, /* 131 existStk */
    {133, 1, 0, {0, 0}}, /* 132 nop */
    {134, 1, -1, {0, 0}}, /* 133 returnCodeBranch */
    {135, 6, 0, {3, 7}}, /* 134 unsetScalar */
    {136, 6, -1, {3, 7}}, /* 135 unsetArray */
    {137, 2, -2, {3, 0}}, /* 136 unsetArrayStk */
    {138, 2, -1, {3, 0}}, /* 137 unsetStk */
    {139, 1, -1, {0, 0}}, /* 138 dictExpand */
    {140, 1, -3, {0, 0}}, /* 139 dictRecombineStk */
    {141, 5, -2, {7, 0}}, /* 140 dictRecombineImm */
    {142, 5, -128, {4, 0}}, /* 141 dictExists */
    {143, 1, -1, {0, 0}}, /* 142 verifyDict */
    {144, 1, -2, {0, 0}}, /* 143 strmap */
    {145, 1, -1, {0, 0}}, /* 144 strfind */
    {146, 1, -1, {0, 0}}, /* 145 strrfind */
    {147, 9, 0, {5, 5}}, /* 146 strrangeImm */
    {148, 1, -2, {0, 0}}, /* 147 strrange */
    {149, 1, 0, {0, 0}}, /* 148 yield */
    {150, 1, 1, {0, 0}}, /* 149 coroName */
    {151, 2, -128, {3, 0}}, /* 150 tailcall */
    {152, 1, 1, {0, 0}}, /* 151 currentNamespace */
    {153, 1, 1, {0, 0}}, /* 152 infoLevelNumber */
    {154, 1, 0, {0, 0}}, /* 153 infoLevelArgs */
    {155, 1, 0, {0, 0}}, /* 154 resolveCmd */
    {156, 1, 1, {0, 0}}, /* 155 tclooSelf */
    {157, 1, 0, {0, 0}}, /* 156 tclooClass */
    {158, 1, 0, {0, 0}}, /* 157 tclooNamespace */
    {159, 1, 0, {0, 0}}, /* 158 tclooIsObject */
    {160, 1, 0, {0, 0}}, /* 159 arrayExistsStk */
    {161, 5, 1, {7, 0}}, /* 160 arrayExistsImm */
    {162, 1, -1, {0, 0}}, /* 161 arrayMakeStk */
    {163, 5, 0, {7, 0}}, /* 162 arrayMakeImm */
    {164, 6, -128, {4, 3}}, /* 163 invokeReplace */
    {165, 1, -1, {0, 0}}, /* 164 listConcat */
    {166, 1, 0, {0, 0}}, /* 165 expandDrop */
    {167, 5, 2, {8, 0}}, /* 166 foreach_start */
    {168, 1, 0, {0, 0}}, /* 167 foreach_step */
    {169, 1, 0, {0, 0}}, /* 168 foreach_end */
    {170, 1, -1, {0, 0}}, /* 169 lmap_collect */
    {171, 1, -1, {0, 0}}, /* 170 strtrim */
    {172, 1, -1, {0, 0}}, /* 171 strtrimLeft */
    {173, 1, -1, {0, 0}}, /* 172 strtrimRight */
    {174, 5, -128, {4, 0}}, /* 173 concatStk */
    {175, 1, 0, {0, 0}}, /* 174 strcaseUpper */
    {176, 1, 0, {0, 0}}, /* 175 strcaseLower */
    {177, 1, 0, {0, 0}}, /* 176 strcaseTitle */
    {178, 1, -3, {0, 0}}, /* 177 strreplace */
    {179, 1, 0, {0, 0}}, /* 178 originCmd */
    {180, 2, -128, {3, 0}}, /* 179 tclooNext */
    {181, 2, -128, {3, 0}}, /* 180 tclooNextClass */
    {182, 1, 0, {0, 0}}, /* 181 yieldToInvoke */
    {183, 1, 0, {0, 0}}, /* 182 numericType */
    {184, 1, 1, {0, 0}}, /* 183 tryCvtToBoolean */
    {185, 2, 0, {13, 0}}, /* 184 strclass */
    {186, 5, 0, {7, 0}}, /* 185 lappendList */
    {187, 5, -1, {7, 0}}, /* 186 lappendListArray */
    {188, 1, -2, {0, 0}}, /* 187 lappendListArrayStk */
    {189, 1, -1, {0, 0}}, /* 188 lappendListStk */
    {190, 2, 1, {3, 0}}, /* 189 clockRead */
};

/* Tcl 9.0: 191 opcodes. {id, size, stack effect (-128: variable), operand types} */
#define TCL_OPCODES_90 191u
static const tcl_op tcl_ops_90[TCL_OPCODES_90] = {
    {1, 1, -1, {0, 0}}, /*   0 done */
    {2, 2, 1, {11, 0}}, /*   1 push1 */
    {3, 5, 1, {12, 0}}, /*   2 push4 */
    {4, 1, -1, {0, 0}}, /*   3 pop */
    {5, 1, 1, {0, 0}}, /*   4 dup */
    {6, 2, -128, {3, 0}}, /*   5 strcat */
    {7, 2, -128, {3, 0}}, /*   6 invokeStk1 */
    {8, 5, -128, {4, 0}}, /*   7 invokeStk4 */
    {9, 1, 0, {0, 0}}, /*   8 evalStk */
    {10, 1, 0, {0, 0}}, /*   9 exprStk */
    {11, 2, 1, {6, 0}}, /*  10 loadScalar1 */
    {12, 5, 1, {7, 0}}, /*  11 loadScalar4 */
    {13, 1, 0, {0, 0}}, /*  12 loadScalarStk */
    {14, 2, 0, {6, 0}}, /*  13 loadArray1 */
    {15, 5, 0, {7, 0}}, /*  14 loadArray4 */
    {16, 1, -1, {0, 0}}, /*  15 loadArrayStk */
    {17, 1, 0, {0, 0}}, /*  16 loadStk */
    {18, 2, 0, {6, 0}}, /*  17 storeScalar1 */
    {19, 5, 0, {7, 0}}, /*  18 storeScalar4 */
    {20, 1, -1, {0, 0}}, /*  19 storeScalarStk */
    {21, 2, -1, {6, 0}}, /*  20 storeArray1 */
    {22, 5, -1, {7, 0}}, /*  21 storeArray4 */
    {23, 1, -2, {0, 0}}, /*  22 storeArrayStk */
    {24, 1, -1, {0, 0}}, /*  23 storeStk */
    {25, 2, 0, {6, 0}}, /*  24 incrScalar1 */
    {26, 1, -1, {0, 0}}, /*  25 incrScalarStk */
    {27, 2, -1, {6, 0}}, /*  26 incrArray1 */
    {28, 1, -2, {0, 0}}, /*  27 incrArrayStk */
    {29, 1, -1, {0, 0}}, /*  28 incrStk */
    {30, 3, 1, {6, 1}}, /*  29 incrScalar1Imm */
    {31, 2, 0, {1, 0}}, /*  30 incrScalarStkImm */
    {32, 3, 0, {6, 1}}, /*  31 incrArray1Imm */
    {33, 2, -1, {1, 0}}, /*  32 incrArrayStkImm */
    {34, 2, 0, {1, 0}}, /*  33 incrStkImm */
    {35, 2, 0, {9, 0}}, /*  34 jump1 */
    {36, 5, 0, {10, 0}}, /*  35 jump4 */
    {37, 2, -1, {9, 0}}, /*  36 jumpTrue1 */
    {38, 5, -1, {10, 0}}, /*  37 jumpTrue4 */
    {39, 2, -1, {9, 0}}, /*  38 jumpFalse1 */
    {40, 5, -1, {10, 0}}, /*  39 jumpFalse4 */
    {43, 1, -1, {0, 0}}, /*  40 bitor */
    {44, 1, -1, {0, 0}}, /*  41 bitxor */
    {45, 1, -1, {0, 0}}, /*  42 bitand */
    {46, 1, -1, {0, 0}}, /*  43 eq */
    {47, 1, -1, {0, 0}}, /*  44 neq */
    {48, 1, -1, {0, 0}}, /*  45 lt */
    {49, 1, -1, {0, 0}}, /*  46 gt */
    {50, 1, -1, {0, 0}}, /*  47 le */
    {51, 1, -1, {0, 0}}, /*  48 ge */
    {52, 1, -1, {0, 0}}, /*  49 lshift */
    {53, 1, -1, {0, 0}}, /*  50 rshift */
    {54, 1, -1, {0, 0}}, /*  51 add */
    {55, 1, -1, {0, 0}}, /*  52 sub */
    {56, 1, -1, {0, 0}}, /*  53 mult */
    {57, 1, -1, {0, 0}}, /*  54 div */
    {58, 1, -1, {0, 0}}, /*  55 mod */
    {59, 1, 0, {0, 0}}, /*  56 uplus */
    {60, 1, 0, {0, 0}}, /*  57 uminus */
    {61, 1, 0, {0, 0}}, /*  58 bitnot */
    {62, 1, 0, {0, 0}}, /*  59 not */
    {65, 1, 0, {0, 0}}, /*  60 tryCvtToNumeric */
    {66, 1, 0, {0, 0}}, /*  61 break */
    {67, 1, 0, {0, 0}}, /*  62 continue */
    {70, 5, 0, {4, 0}}, /*  63 beginCatch4 */
    {71, 1, 0, {0, 0}}, /*  64 endCatch */
    {72, 1, 1, {0, 0}}, /*  65 pushResult */
    {73, 1, 1, {0, 0}}, /*  66 pushReturnCode */
    {74, 1, -1, {0, 0}}, /*  67 streq */
    {75, 1, -1, {0, 0}}, /*  68 strneq */
    {76, 1, -1, {0, 0}}, /*  69 strcmp */
    {77, 1, 0, {0, 0}}, /*  70 strlen */
    {78, 1, -1, {0, 0}}, /*  71 strindex */
    {79, 2, -1, {1, 0}}, /*  72 strmatch */
    {80, 5, -128, {4, 0}}, /*  73 list */
    {81, 1, -1, {0, 0}}, /*  74 listIndex */
    {82, 1, 0, {0, 0}}, /*  75 listLength */
    {83, 2, 0, {6, 0}}, /*  76 appendScalar1 */
    {84, 5, 0, {7, 0}}, /*  77 appendScalar4 */
    {85, 2, -1, {6, 0}}, /*  78 appendArray1 */
    {86, 5, -1, {7, 0}}, /*  79 appendArray4 */
    {87, 1, -2, {0, 0}}, /*  80 appendArrayStk */
    {88, 1, -1, {0, 0}}, /*  81 appendStk */
    {89, 2, 0, {6, 0}}, /*  82 lappendScalar1 */
    {90, 5, 0, {7, 0}}, /*  83 lappendScalar4 */
    {91, 2, -1, {6, 0}}, /*  84 lappendArray1 */
    {92, 5, -1, {7, 0}}, /*  85 lappendArray4 */
    {93, 1, -2, {0, 0}}, /*  86 lappendArrayStk */
    {94, 1, -1, {0, 0}}, /*  87 lappendStk */
    {95, 5, -128, {4, 0}}, /*  88 lindexMulti */
    {96, 5, 1, {4, 0}}, /*  89 over */
    {97, 1, -2, {0, 0}}, /*  90 lsetList */
    {98, 5, -128, {4, 0}}, /*  91 lsetFlat */
    {99, 9, -1, {2, 4}}, /*  92 returnImm */
    {100, 1, -1, {0, 0}}, /*  93 expon */
    {101, 1, 0, {0, 0}}, /*  94 expandStart */
    {102, 5, 0, {4, 0}}, /*  95 expandStkTop */
    {103, 1, 0, {0, 0}}, /*  96 invokeExpanded */
    {104, 5, 0, {5, 0}}, /*  97 listIndexImm */
    {105, 9, 0, {5, 5}}, /*  98 listRangeImm */
    {106, 9, 0, {10, 4}}, /*  99 startCommand */
    {107, 1, -1, {0, 0}}, /* 100 listIn */
    {108, 1, -1, {0, 0}}, /* 101 listNotIn */
    {109, 1, 1, {0, 0}}, /* 102 pushReturnOpts */
    {110, 1, -1, {0, 0}}, /* 103 returnStk */
    {111, 5, -128, {4, 0}}, /* 104 dictGet */
    {112, 9, -128, {4, 7}}, /* 105 dictSet */
    {113, 9, -128, {4, 7}}, /* 106 dictUnset */
    {114, 9, 0, {2, 7}}, /* 107 dictIncrImm */
    {115, 5, -1, {7, 0}}, /* 108 dictAppend */
    {116, 5, -1, {7, 0}}, /* 109 dictLappend */
    {117, 5, 2, {7, 0}}, /* 110 dictFirst */
    {118, 5, 3, {7, 0}}, /* 111 dictNext */
    {120, 9, 0, {7, 8}}, /* 112 dictUpdateStart */
    {121, 9, -1, {7, 8}}, /* 113 dictUpdateEnd */
    {122, 5, -1, {8, 0}}, /* 114 jumpTable */
    {123, 5, -1, {7, 0}}, /* 115 upvar */
    {124, 5, -1, {7, 0}}, /* 116 nsupvar */
    {125, 5, -1, {7, 0}}, /* 117 variable */
    {126, 9, -1, {2, 4}}, /* 118 syntax */
    {127, 5, 0, {4, 0}}, /* 119 reverse */
    {128, 2, -1, {1, 0}}, /* 120 regexp */
    {129, 5, 1, {7, 0}}, /* 121 existScalar */
    {130, 5, 0, {7, 0}}, /* 122 existArray */
    {131, 1, -1, {0, 0}}, /* 123 existArrayStk */
    {132, 1, 0, {0, 0}}, /* 124 existStk */
    {133, 1, 0, {0, 0}}, /* 125 nop */
    {134, 1, -1, {0, 0}}, /* 126 returnCodeBranch */
    {135, 6, 0, {3, 7}}, /* 127 unsetScalar */
    {136, 6, -1, {3, 7}}, /* 128 unsetArray */
    {137, 2, -2, {3, 0}}, /* 129 unsetArrayStk */
    {138, 2, -1, {3, 0}}, /* 130 unsetStk */
    {139, 1, -1, {0, 0}}, /* 131 dictExpand */
    {140, 1, -3, {0, 0}}, /* 132 dictRecombineStk */
    {141, 5, -2, {7, 0}}, /* 133 dictRecombineImm */
    {142, 5, -128, {4, 0}}, /* 134 dictExists */
    {143, 1, -1, {0, 0}}, /* 135 verifyDict */
    {144, 1, -2, {0, 0}}, /* 136 strmap */
    {145, 1, -1, {0, 0}}, /* 137 strfind */
    {146, 1, -1, {0, 0}}, /* 138 strrfind */
    {147, 9, 0, {5, 5}}, /* 139 strrangeImm */
    {148, 1, -2, {0, 0}}, /* 140 strrange */
    {149, 1, 0, {0, 0}}, /* 141 yield */
    {150, 1, 1, {0, 0}}, /* 142 coroName */
    {151, 2, -128, {3, 0}}, /* 143 tailcall */
    {152, 1, 1, {0, 0}}, /* 144 currentNamespace */
    {153, 1, 1, {0, 0}}, /* 145 infoLevelNumber */
    {154, 1, 0, {0, 0}}, /* 146 infoLevelArgs */
    {155, 1, 0, {0, 0}}, /* 147 resolveCmd */
    {156, 1, 1, {0, 0}}, /* 148 tclooSelf */
    {157, 1, 0, {0, 0}}, /* 149 tclooClass */
    {158, 1, 0, {0, 0}}, /* 150 tclooNamespace */
    {159, 1, 0, {0, 0}}, /* 151 tclooIsObject */
    {160, 1, 0, {0, 0}}, /* 152 arrayExistsStk */
    {161, 5, 1, {7, 0}}, /* 153 arrayExistsImm */
    {162, 1, -1, {0, 0}}, /* 154 arrayMakeStk */
    {163, 5, 0, {7, 0}}, /* 155 arrayMakeImm */
    {164, 6, -128, {4, 3}}, /* 156 invokeReplace */
    {165, 1, -1, {0, 0}}, /* 157 listConcat */
    {166, 1, 0, {0, 0}}, /* 158 expandDrop */
    {167, 5, 2, {8, 0}}, /* 159 foreach_start */
    {168, 1, 0, {0, 0}}, /* 160 foreach_step */
    {169, 1, 0, {0, 0}}, /* 161 foreach_end */
    {170, 1, -1, {0, 0}}, /* 162 lmap_collect */
    {171, 1, -1, {0, 0}}, /* 163 strtrim */
    {172, 1, -1, {0, 0}}, /* 164 strtrimLeft */
    {173, 1, -1, {0, 0}}, /* 165 strtrimRight */
    {174, 5, -128, {4, 0}}, /* 166 concatStk */
    {175, 1, 0, {0, 0}}, /* 167 strcaseUpper */
    {176, 1, 0, {0, 0}}, /* 168 strcaseLower */
    {177, 1, 0, {0, 0}}, /* 169 strcaseTitle */
    {178, 1, -3, {0, 0}}, /* 170 strreplace */
    {179, 1, 0, {0, 0}}, /* 171 originCmd */
    {180, 2, -128, {3, 0}}, /* 172 tclooNext */
    {181, 2, -128, {3, 0}}, /* 173 tclooNextClass */
    {182, 1, 0, {0, 0}}, /* 174 yieldToInvoke */
    {183, 1, 0, {0, 0}}, /* 175 numericType */
    {184, 1, 1, {0, 0}}, /* 176 tryCvtToBoolean */
    {185, 2, 0, {13, 0}}, /* 177 strclass */
    {186, 5, 0, {7, 0}}, /* 178 lappendList */
    {187, 5, -1, {7, 0}}, /* 179 lappendListArray */
    {188, 1, -2, {0, 0}}, /* 180 lappendListArrayStk */
    {189, 1, -1, {0, 0}}, /* 181 lappendListStk */
    {190, 2, 1, {3, 0}}, /* 182 clockRead */
    {191, 5, -128, {4, 0}}, /* 183 dictGetDef */
    {192, 1, -1, {0, 0}}, /* 184 strlt */
    {193, 1, -1, {0, 0}}, /* 185 strgt */
    {194, 1, -1, {0, 0}}, /* 186 strle */
    {195, 1, -1, {0, 0}}, /* 187 strge */
    {196, 6, -128, {4, 3}}, /* 188 lreplace4 */
    {197, 5, -1, {7, 0}}, /* 189 constImm */
    {198, 1, -2, {0, 0}}, /* 190 constStk */
};

/* END GENERATED */

const tcl_op *xxbyte_tcl_table(uint32_t mode, uint32_t *count)
{
    if (mode == XXBYTE_TCL_MODE_86) {
        *count = TCL_OPCODES_86;
        return tcl_ops_86;
    }
    *count = TCL_OPCODES_90;
    return tcl_ops_90;
}

uint32_t xxbyte_tcl_name_count(void)
{
    return XXBYTE_TCL_NAME_COUNT;
}

uint32_t xxbyte_tcl_group(uint32_t id)
{
    return id < XXBYTE_TCL_NAME_COUNT ? tcl_groups[id] : 0;
}

const char *xxbyte_tcl_name(uint32_t id)
{
    return id != 0 && id < XXBYTE_TCL_NAME_COUNT ? tcl_names[id] : NULL;
}

#else
typedef int xxbyte_tcl_tables_disabled;
#endif
