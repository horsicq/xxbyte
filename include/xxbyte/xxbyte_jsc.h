/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_JSC_H
#define XXBYTE_XXBYTE_JSC_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_JSC
#error "the JavaScriptCore bytecode decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * JavaScriptCore (WebKit) bytecode: the instruction stream of an unlinked
 * code block (UnlinkedCodeBlock / JSInstructionStream), as JSC keeps it in
 * memory and writes it into its bytecode cache. The input is the raw
 * stream; xxbyte reads no container (the bytecode cache file format is
 * private to each WebKit build). address is the bytecode offset of the
 * first byte, normally 0 for the start of the stream.
 *
 * Mode XXBYTE_JSC_MODE_248 (the only one, the default): the :Bytecode
 * section of Source/JavaScriptCore/bytecode/BytecodeList.rb at the tag
 * webkitgtk-2.48.5 (196 opcodes, tools/jsc/bytecodes_248.txt, imported
 * from that file by tools/jsc/import_bytecodelist.py). No jsc binary was
 * run: the list is the file's, the encoding rules below are WebKit's
 * bytecode format as its generator and LLInt define it, not checked
 * against bytes JSC produced.
 *
 * Opcode numbers. The section has preserve_order, so an opcode's number
 * is its position in the section (op_group members in their order);
 * WebKit arranges it as the opcodes with checkpoints, then the other
 * opcodes with metadata (by decreasing metadata alignment), then the rest.
 * op_wide16 is 131 and op_wide32 133 in 2.48.
 *
 * Encoding. An instruction is its opcode followed by its operands, every
 * operand one slot of the instruction's width, little-endian:
 *   narrow   opcode (1 byte), 1-byte operands
 *   wide16   op_wide16 (1 byte), opcode (2 bytes), 2-byte operands
 *   wide32   op_wide32 (1 byte), opcode (4 bytes), 4-byte operands
 * so the size is length, 1 + 2 * length or 1 + 4 * length bytes, where
 * length counts the opcode and the operands. An opcode with metadata has
 * one more operand after its arguments, its metadataID. The prefix and
 * the instruction decode as one instruction; the mnemonic gets ".wide16"
 * or ".wide32" ("mov.wide16"; JSC's dumper writes "*mov" and "**mov"),
 * and opcode is the opcode number | XXBYTE_JSC_OPCODE_WIDE16 or _WIDE32.
 *
 * Operand slots by argument type:
 *   VirtualRegister  a signed slot. Narrow: -128..-1 locals (offset),
 *                    0..15 call-frame header and arguments, 16..127
 *                    constants 0..111. Wide16: the same with constants
 *                    from 64 (constants 0..32703). Wide32: the offset
 *                    itself, constants at 0x40000000 + index.
 *                    Offsets: loc<n> is -1 - n; 0 callerFrame, 1
 *                    returnPC, 2 codeBlock, 3 callee, 4
 *                    argumentCountIncludingThis, 5 this, 5 + n arg<n>.
 *   BoundLabel       a signed jump offset from the first byte of the
 *                    instruction (its prefix, if any). 0 means that the
 *                    offset did not fit: the code block holds it in its
 *                    out-of-line jump target table.
 *   (an argument written "name?" in BytecodeList.rb is optional to the
 *   emitter but still has its slot)
 *   int              a signed slot
 *   unsigned, bool and every other type (ECMAMode, GetPutInfo,
 *                    ResolveType, OperandTypes, ...): an unsigned slot,
 *                    printed as a number (bool as true / false)
 * A prefix before a prefix, an opcode number beyond the list, or a wide
 * opcode field above 0xFF is XXBYTE_STATUS_INVALID_INSTRUCTION; an
 * instruction that runs past code_size is XXBYTE_STATUS_TRUNCATED.
 *
 * Operands, one per slot:
 *   XXBYTE_OPERAND_REGISTER   VirtualRegister; value = the register offset
 *                             (constants 0x40000000 + index, flag
 *                             XXBYTE_JSC_OPERAND_FLAG_CONSTANT), extra =
 *                             the encoded slot; SIGNED
 *   XXBYTE_OPERAND_BRANCH     BoundLabel; value = the absolute target,
 *                             extra = the encoded offset (sign-extended).
 *                             An offset of 0 has
 *                             XXBYTE_JSC_OPERAND_FLAG_OUT_OF_LINE; with a
 *                             context that lists it the target is the
 *                             out-of-line one, else the instruction itself
 *   XXBYTE_OPERAND_INDEX      identifiers (property, var, message:
 *                             XXBYTE_JSC_INDEX_IDENTIFIER), function
 *                             declarations (functionDecl:
 *                             XXBYTE_INDEX_FUNCTION), switch jump tables
 *                             (tableIndex: XXBYTE_JSC_INDEX_JUMP_TABLE),
 *                             metadataID (XXBYTE_JSC_INDEX_METADATA)
 *   XXBYTE_OPERAND_IMMEDIATE  int (SIGNED), unsigned, bool (flag
 *                             XXBYTE_JSC_OPERAND_FLAG_BOOL) and the other
 *                             types
 *   XXBYTE_OPERAND_BYTES      only for the three opcodes with more than
 *                             XXBYTE_MAX_OPERANDS slots (iterator_open 9,
 *                             iterator_next 10, call_direct_eval 9): the
 *                             last operand covers slot 7 and up (value =
 *                             offset from the first byte, size = bytes,
 *                             extra = slot count, flag
 *                             XXBYTE_JSC_OPERAND_FLAG_TAIL); read every slot
 *                             with xxbyte_jsc_operand
 * xxbyte_jsc_opcode gives each operand's argument name and WebKit type.
 * Value profiles are arguments (valueProfile, profileIndex: unsigned
 * indexes into the code block's profiles), not metadata.
 *
 * Text, after JSC's BytecodeDumper: "name:value" for every operand, ", "
 * between them; registers as above (constants "const3"), jumps as
 * "offset(->target)" with the target in decimal, as JSC prints them, or
 * just "0" for an unresolved out-of-line jump; the metadataID last
 * ("metadataID:2"), which the dumper does not print:
 *
 *   enter
 *   get_by_id dst:loc5, base:arg1, property:0, valueProfile:2, metadataID:3
 *   jfalse condition:loc6, targetLabel:12(->40)
 *   mov.wide16 dst:loc200, src:const0
 *
 * Groups: jmp JUMP|STOP; the other jumps CONDITIONAL; switch_imm,
 * switch_char, switch_string SWITCH|STOP; call, call_ignore_result,
 * call_varargs, call_direct_eval, construct, construct_varargs,
 * super_construct, super_construct_varargs CALL; tail_call* CALL|RETURN|
 * STOP; ret, end RETURN|STOP; throw, throw_static_error THROW|STOP;
 * unreachable STOP.
 *
 * Switches have no jump operands: tableIndex selects one of the code
 * block's jump tables (switch_imm and switch_char the simple tables,
 * switch_string the string tables), which hold the case offsets and the
 * default offset. table_count is 0; give the tables in a
 * xxbyte_jsc_context and read them with xxbyte_jsc_switch_case and
 * xxbyte_jsc_switch_default.
 */
#define XXBYTE_JSC_MODE_248 248u
#define XXBYTE_JSC_MODE_DEFAULT XXBYTE_JSC_MODE_248

#define XXBYTE_JSC_OPCODE_WIDE16 0x10000u
#define XXBYTE_JSC_OPCODE_WIDE32 0x20000u

/* Register offsets. */
#define XXBYTE_JSC_FIRST_CONSTANT_REGISTER 0x40000000
#define XXBYTE_JSC_THIS_REGISTER 5

#define XXBYTE_JSC_INDEX_IDENTIFIER (XXBYTE_INDEX_FAMILY_FIRST + 0)
#define XXBYTE_JSC_INDEX_JUMP_TABLE (XXBYTE_INDEX_FAMILY_FIRST + 1)
#define XXBYTE_JSC_INDEX_METADATA (XXBYTE_INDEX_FAMILY_FIRST + 2)

#define XXBYTE_JSC_OPERAND_FLAG_CONSTANT 0x1000u
#define XXBYTE_JSC_OPERAND_FLAG_OUT_OF_LINE 0x2000u
#define XXBYTE_JSC_OPERAND_FLAG_BOOL 0x4000u
#define XXBYTE_JSC_OPERAND_FLAG_TAIL 0x8000u

/* Operand kinds of xxbyte_jsc_opcode_info. */
enum {
    XXBYTE_JSC_ARG_REGISTER = 1, /* VirtualRegister */
    XXBYTE_JSC_ARG_LABEL,        /* BoundLabel */
    XXBYTE_JSC_ARG_INT,          /* int */
    XXBYTE_JSC_ARG_UNSIGNED,     /* unsigned and the other unsigned types */
    XXBYTE_JSC_ARG_BOOL,         /* bool */
    XXBYTE_JSC_ARG_IDENTIFIER,   /* unsigned identifier index */
    XXBYTE_JSC_ARG_FUNCTION,     /* unsigned function declaration index */
    XXBYTE_JSC_ARG_JUMP_TABLE,   /* unsigned switch jump table index */
    XXBYTE_JSC_ARG_METADATA      /* the metadataID */
};

#define XXBYTE_JSC_OPCODE_CHECKPOINTS 0x01u
#define XXBYTE_JSC_OPCODE_METADATA 0x02u
#define XXBYTE_JSC_OPCODE_PREFIX 0x04u /* op_wide16, op_wide32 */

typedef struct xxbyte_jsc_opcode_info {
    const char *name;        /* "get_by_id" */
    const char *name_wide16; /* "get_by_id.wide16" */
    const char *name_wide32;
    uint32_t id;    /* opcode number */
    uint32_t group; /* XXBYTE_GROUP_* */
    uint32_t flags; /* XXBYTE_JSC_OPCODE_* */
    uint32_t operand_count;
    const uint8_t *kinds;               /* XXBYTE_JSC_ARG_* */
    const char *const *operand_names;   /* "dst", ..., "metadataID" */
    const char *const *type_names;      /* "VirtualRegister", "GetPutInfo", ... */
} xxbyte_jsc_opcode_info;

/* The opcode with number id, or NULL (also for an invalid mode). */
XXBYTE_API const xxbyte_jsc_opcode_info *xxbyte_jsc_opcode(uint32_t mode, uint32_t id);
/* The number of opcodes of mode (0 for an invalid mode). */
XXBYTE_API uint32_t xxbyte_jsc_opcode_count(uint32_t mode);
/* The opcode called name ("get_by_id", or "op_get_by_id"), or NULL. */
XXBYTE_API const xxbyte_jsc_opcode_info *xxbyte_jsc_opcode_from_name(uint32_t mode, const char *name);

/*
 * Every operand slot of a decoded instruction, also those past
 * XXBYTE_MAX_OPERANDS: the count (0 when instruction is not a decoded JSC
 * instruction) and the operand of slot index, decoded as above (jump
 * slots resolve without a context).
 */
XXBYTE_API uint32_t xxbyte_jsc_operand_count(const xxbyte_instruction *instruction);
XXBYTE_API xxbyte_status xxbyte_jsc_operand(const xxbyte_instruction *instruction, uint32_t index, xxbyte_operand *operand);

/* Mode name "2.48" ("2.48" and "248" are accepted); NULL for an invalid mode. */
XXBYTE_API const char *xxbyte_jsc_mode_name(uint32_t mode);
XXBYTE_API xxbyte_status xxbyte_jsc_mode_from_name(const char *name, uint32_t *mode);

/*
 * Register text ("loc3", "this", "arg2", "const0", "callee") of a
 * register offset (constants 0x40000000 + index). Returns the length
 * written, at most capacity - 1, and terminates text when capacity > 0.
 */
XXBYTE_API size_t xxbyte_jsc_register_name(int64_t offset, char *text, size_t capacity);

/* An out-of-line jump: the instruction at bytecode offset `offset` jumps
 * by target_offset (relative to that instruction). */
typedef struct xxbyte_jsc_jump_target {
    uint32_t offset;
    int32_t target_offset;
} xxbyte_jsc_jump_target;

/* UnlinkedSimpleJumpTable: case min + i jumps by offsets[i] (0: to the
 * default), anything else by default_offset; offsets are relative to the
 * switch instruction. */
typedef struct xxbyte_jsc_simple_table {
    int32_t default_offset;
    int32_t min;
    uint32_t count;
    const int32_t *offsets;
} xxbyte_jsc_simple_table;

/* UnlinkedStringJumpTable: case keys[i] (UTF-8) jumps by offsets[i],
 * anything else by default_offset. */
typedef struct xxbyte_jsc_string_table {
    int32_t default_offset;
    uint32_t count;
    const char *const *keys;
    const int32_t *offsets;
} xxbyte_jsc_string_table;

/*
 * Decode context for xxbyte_decode_ex: the parts of the unlinked code
 * block that the stream refers to. Any member may be NULL / 0. Offsets
 * are relative to the instruction (its bytecode offset is the decoded
 * address).
 */
typedef struct xxbyte_jsc_context {
    const xxbyte_jsc_jump_target *jump_targets;
    uint32_t jump_target_count;
    const xxbyte_jsc_simple_table *switch_tables; /* switch_imm, switch_char */
    uint32_t switch_table_count;
    const xxbyte_jsc_string_table *string_tables; /* switch_string */
    uint32_t string_table_count;
} xxbyte_jsc_context;

/* The number of cases of the jump table of a decoded switch_imm /
 * switch_char / switch_string (0 when the context does not have it). */
XXBYTE_API uint32_t xxbyte_jsc_switch_case_count(const xxbyte_jsc_context *context, const xxbyte_instruction *instruction);
/*
 * Case index of that table: key (switch_imm, switch_char: min + index;
 * switch_string: index) and string_key (switch_string, else NULL; either
 * pointer may be NULL), and the absolute target (the default target when
 * the case's offset is 0).
 */
XXBYTE_API xxbyte_status xxbyte_jsc_switch_case(const xxbyte_jsc_context *context, const xxbyte_instruction *instruction, uint32_t index, int64_t *key,
                                                const char **string_key, int64_t *target);
/* The absolute default target of that switch. */
XXBYTE_API xxbyte_status xxbyte_jsc_switch_default(const xxbyte_jsc_context *context, const xxbyte_instruction *instruction, int64_t *target);

#ifdef __cplusplus
}
#endif

#endif
