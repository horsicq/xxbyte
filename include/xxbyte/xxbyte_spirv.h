/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_SPIRV_H
#define XXBYTE_XXBYTE_SPIRV_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_SPIRV
#error "the SPIR-V decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * SPIR-V (Khronos): the instructions of a SPIR-V module, version 1.0-1.6
 * with the extensions SPIRV-Tools 2026.4 knows. A module is a 5-word header
 * (magic 0x07230203, version, generator, bound, schema) and a stream of
 * instructions; an instruction is a word whose high 16 bits are its word
 * count and low 16 bits its opcode, then its operands. One decoded
 * instruction is one SPIR-V instruction; the code unit is the 32-bit word.
 *
 * Modes (xxbyte_decode): XXBYTE_SPIRV_MODE_LE (default, little-endian
 * words) or XXBYTE_SPIRV_MODE_BE (big-endian words). Strings are read in
 * file byte order in both, as spirv-dis reads them: four bytes per word, the
 * first character in the first byte of the word in the file.
 * The listing options below may be or-ed into a mode; xxbyte_decode ignores
 * them.
 *
 * Text is spirv-dis' (SPIRV-Tools 2026.4): "%5 = OpTypeInt 32 0",
 * "OpStore %7 %8 Volatile|Aligned 4", "%9 = OpExtInst %2 %1 Sqrt %8",
 * "%6 = OpSpecConstantOp %5 IAdd %7 %8". Ids print as "%<number>" unless
 * the resolver names them: every <id> is passed to it as operand 0, the
 * only operand, of a copy of the instruction (XXBYTE_OPERAND_INDEX, kind
 * XXBYTE_SPIRV_INDEX_ID), also ids beyond operands[7].
 *
 * Operands: the first 8 logical operands are in operands[]; the formatter
 * prints all of them from the code. flags carries the SPIR-V operand kind,
 * XXBYTE_SPIRV_OPKIND(flags):
 *   RESULT_TYPE, RESULT, ID, EXT_SET  INDEX kind XXBYTE_SPIRV_INDEX_ID; for
 *                         EXT_SET extra = 1 + the extended set (0 unknown)
 *   LITERAL               IMMEDIATE, a 32-bit word, printed unsigned
 *   STRING                BYTES, the characters without the NUL; printed
 *                         quoted with '"' and '\' escaped, other bytes raw
 *   ENUM, MASK            IMMEDIATE, extra = the operand kind
 *                         (xxbyte_spirv_enum_kind_name); printed by name,
 *                         mask bits joined by '|' (0 prints the name of
 *                         value 0, or nothing when there is none)
 *   NUMBER, SWITCH_LITERAL  the literal of OpConstant / OpSpecConstant and
 *                         the OpSwitch case literals, typed by the result
 *                         type / selector type from the decode context:
 *                         IMMEDIATE (SIGNED for signed integers) or FLOAT
 *                         (size 4 or 8); extra = an internal format code.
 *                         Without a context the words print as raw hex
 *                         ("0x0000002a", a pair as "0x000000010000002a").
 *   EXT_NUMBER            IMMEDIATE: the extended instruction, printed by
 *                         name when the set is known
 *   SPEC_OPCODE           IMMEDIATE: the opcode of OpSpecConstantOp,
 *                         printed without "Op"
 *   FLOAT_LITERAL         IMMEDIATE: binary32 bits (the parameter of the
 *                         decoration FPMaxErrorDecorationINTEL), printed
 *                         as a float
 * OpSwitch: XXBYTE_GROUP_SWITCH, table_count = the number of cases,
 * xxbyte_switch_entry gives the case literal (low 64 bits) and the label
 * id as the target. Groups: OpBranch JUMP, OpBranchConditional
 * CONDITIONAL, OpReturn/OpReturnValue RETURN, OpFunctionCall CALL; every
 * block terminator also has XXBYTE_GROUP_STOP.
 *
 * Decode context (xxbyte_decode_ex): an xxbyte_spirv_context that has seen
 * the preceding instructions of the module (xxbyte_spirv_context_add). It
 * types the literals of OpConstant, OpSpecConstant and OpSwitch, names the
 * instructions of OpExtInst, and applies spirv-dis' module checks: a result
 * id defined twice, an OpConstant type that is not a scalar numeric type, an
 * OpSwitch selector without an integer type (when the switch has cases), a
 * literal of no words (spirv-dis counts ((width + 31) / 32) & 0xFFFF words,
 * in 32-bit arithmetic) and an OpExtInst set that is not
 * an OpExtInstImport are XXBYTE_STATUS_INVALID_INSTRUCTION. Without a
 * context OpExtInst operands after the instruction number print as ids and
 * OpSwitch literals are one word each. Id 0, unknown opcodes, enum values,
 * mask bits, OpSpecConstantOp opcodes, extended instruction numbers and
 * import names, and wrong operand counts are invalid with or without one.
 *
 * Container listing (xxbyte_disasm_file, "xxbyte_cli -f spirv -F"): a whole
 * module, either byte order, as spirv-dis prints it: the header comments,
 * friendly names ("%uint", "%_ptr_Function_float", OpName names) and
 * instructions with results right-aligned at column 15. The mode may add
 * the options below (its byte order is ignored: the magic decides);
 * XXBYTE_LISTING_EXACT is XXBYTE_SPIRV_LIST_RAW_ID.
 *
 * The grammar (opcodes, operand kinds and quantifiers, enum values and their
 * parameters, extended sets) was probed from spirv-dis 2026.4 as a black
 * box; no SPIRV-Headers or SPIRV-Tools data is copied. The lookup functions
 * at the end of this header expose it (the xxasm SPIR-V processor uses them).
 */

#define XXBYTE_SPIRV_MODE_LE 1u
#define XXBYTE_SPIRV_MODE_BE 2u
#define XXBYTE_SPIRV_LIST_RAW_ID 0x10u    /* spirv-dis --raw-id */
#define XXBYTE_SPIRV_LIST_NO_INDENT 0x20u /* spirv-dis --no-indent */
#define XXBYTE_SPIRV_LIST_NO_HEADER 0x40u /* spirv-dis --no-header */
#define XXBYTE_SPIRV_LIST_OPTIONS 0x70u

#define XXBYTE_SPIRV_MAGIC 0x07230203u

/* xxbyte_operand.kind of id operands. */
#define XXBYTE_SPIRV_INDEX_ID (XXBYTE_INDEX_FAMILY_FIRST + 0)

/* SPIR-V operand kinds in xxbyte_operand.flags. */
#define XXBYTE_SPIRV_OPKIND(flags) (((unsigned)(flags) >> 12) & 0xFu)
#define XXBYTE_SPIRV_OPKIND_RESULT_TYPE 1u
#define XXBYTE_SPIRV_OPKIND_RESULT 2u
#define XXBYTE_SPIRV_OPKIND_ID 3u
#define XXBYTE_SPIRV_OPKIND_LITERAL 4u
#define XXBYTE_SPIRV_OPKIND_STRING 5u
#define XXBYTE_SPIRV_OPKIND_ENUM 6u
#define XXBYTE_SPIRV_OPKIND_MASK 7u
#define XXBYTE_SPIRV_OPKIND_NUMBER 8u
#define XXBYTE_SPIRV_OPKIND_EXT_SET 9u
#define XXBYTE_SPIRV_OPKIND_EXT_NUMBER 10u
#define XXBYTE_SPIRV_OPKIND_SPEC_OPCODE 11u
#define XXBYTE_SPIRV_OPKIND_SWITCH_LITERAL 12u
#define XXBYTE_SPIRV_OPKIND_FLOAT_LITERAL 13u /* IMMEDIATE: binary32 bits, printed as a float */

/* Module state for xxbyte_decode_ex (ids, their types, extended sets). */
typedef struct xxbyte_spirv_context xxbyte_spirv_context;

/* NULL when out of memory. */
XXBYTE_API xxbyte_spirv_context *xxbyte_spirv_context_create(void);
XXBYTE_API void xxbyte_spirv_context_destroy(xxbyte_spirv_context *context);
/* Forgets everything (a new module). */
XXBYTE_API void xxbyte_spirv_context_reset(xxbyte_spirv_context *context);
/* Records what instruction (decoded with this context) defines. Returns
 * XXBYTE_STATUS_OK or XXBYTE_STATUS_OUT_OF_MEMORY. */
XXBYTE_API xxbyte_status xxbyte_spirv_context_add(xxbyte_spirv_context *context, const xxbyte_instruction *instruction);

/* What a module context knows about an id. */
#define XXBYTE_SPIRV_TYPE_NONE 0  /* not a type (or not defined) */
#define XXBYTE_SPIRV_TYPE_INT 1   /* OpTypeInt: width, signedness */
#define XXBYTE_SPIRV_TYPE_FLOAT 2 /* OpTypeFloat: width, 1 + FP encoding or 0 */
#define XXBYTE_SPIRV_TYPE_OTHER 3 /* any other type */
XXBYTE_API int xxbyte_spirv_context_type(const xxbyte_spirv_context *context, uint32_t id, uint32_t *width, uint32_t *sign_or_encoding);
/* Nonzero when an instruction added to the context defined id. */
XXBYTE_API int xxbyte_spirv_context_defined(const xxbyte_spirv_context *context, uint32_t id);
/* The result type of the value id, 0 when id has none (or is unknown). */
XXBYTE_API uint32_t xxbyte_spirv_context_value_type(const xxbyte_spirv_context *context, uint32_t id);
/* The extended set an OpExtInstImport result id names, -1 if none. */
XXBYTE_API int xxbyte_spirv_context_ext_set(const xxbyte_spirv_context *context, uint32_t id);

/*
 * The grammar, for assemblers (xxasm uses it). An operand list is an array
 * of descriptors: kind (XXBYTE_SPIRV_OPKIND_*), quantifier, group size (the
 * number of descriptors an OPT or STAR quantifier covers: they and the
 * GROUP members after them are present together) and the enum kind of
 * ENUM / MASK operands.
 */
#define XXBYTE_SPIRV_QUANT_ONE 0u
#define XXBYTE_SPIRV_QUANT_OPT 1u
#define XXBYTE_SPIRV_QUANT_STAR 2u
#define XXBYTE_SPIRV_QUANT_GROUP 3u
typedef struct xxbyte_spirv_operand_desc {
    uint8_t kind;
    uint8_t quant;
    uint8_t group;
    uint8_t reserved;
    uint16_t enum_kind; /* 0xFFFF: none */
} xxbyte_spirv_operand_desc;

/* NULL for an unknown opcode; *count may be 0. */
XXBYTE_API const xxbyte_spirv_operand_desc *xxbyte_spirv_opcode_operands(uint32_t opcode, uint32_t *count);
/* Nonzero when name ("OpTypeInt", length bytes) is an opcode. */
XXBYTE_API int xxbyte_spirv_opcode_from_name(const char *name, size_t length, uint32_t *opcode);
/* Nonzero when OpSpecConstantOp accepts opcode. */
XXBYTE_API int xxbyte_spirv_spec_opcode(uint32_t opcode);
XXBYTE_API int xxbyte_spirv_enum_is_mask(uint32_t kind);
/* Nonzero when name is a value of the enum kind (for a mask: one bit). */
XXBYTE_API int xxbyte_spirv_enum_from_name(uint32_t kind, const char *name, size_t length, uint32_t *value);
/* Parameters of an enum value (a mask bit); NULL when the value is unknown. */
XXBYTE_API const xxbyte_spirv_operand_desc *xxbyte_spirv_enum_params(uint32_t kind, uint32_t value, uint32_t *count);
/* The extended set spirv-dis uses for an import name, -1 if it rejects it. */
XXBYTE_API int xxbyte_spirv_ext_set_match(const char *name, size_t length);
/* Nonzero for a non-semantic set (unknown instructions allowed). */
XXBYTE_API int xxbyte_spirv_ext_set_nonsemantic(int set);
XXBYTE_API int xxbyte_spirv_ext_inst_from_name(int set, const char *name, size_t length, uint32_t *number);
/* NULL when the set has no such instruction. */
XXBYTE_API const xxbyte_spirv_operand_desc *xxbyte_spirv_ext_inst_operands(int set, uint32_t number, uint32_t *count);

/* Enumeration: the index-th value of an enum kind / instruction of a set /
 * opcode; 0 past the end. */
XXBYTE_API int xxbyte_spirv_enum_value_at(uint32_t kind, uint32_t index, uint32_t *value);
XXBYTE_API uint32_t xxbyte_spirv_enum_kind_count(void);
/* The import name a set's grammar was probed with, NULL past the end. */
XXBYTE_API const char *xxbyte_spirv_ext_set_name(int set);
XXBYTE_API int xxbyte_spirv_ext_inst_at(int set, uint32_t index, uint32_t *number);
XXBYTE_API int xxbyte_spirv_opcode_at(uint32_t index, uint32_t *opcode);

/* The opcode's name ("OpTypeInt"), NULL when spirv-dis does not know it. */
XXBYTE_API const char *xxbyte_spirv_opcode_name(uint32_t opcode);
/* The name of an ENUM / MASK operand kind (operand.extra), NULL if none. */
XXBYTE_API const char *xxbyte_spirv_enum_kind_name(uint32_t kind);

#ifdef __cplusplus
}
#endif

#endif
