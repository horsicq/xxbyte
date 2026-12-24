/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_ANGELSCRIPT_H
#define XXBYTE_XXBYTE_ANGELSCRIPT_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_ANGELSCRIPT
#error "the AngelScript bytecode decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * AngelScript bytecode (AngelCode Scripting Library 2.39.0; the opcode
 * set asEBCInstr 0-200 and the saved-bytecode format of
 * asIScriptModule::SaveByteCode). One decoded instruction is one asBC_*
 * instruction. Two encodings exist:
 *
 *   XXBYTE_ANGELSCRIPT_MODE_STREAM   the encoding inside a saved-bytecode
 *                                    stream: the opcode byte, then each
 *                                    argument as an AngelScript "encoded
 *                                    integer" (1-9 bytes, sign and
 *                                    magnitude, see below). Byte aligned.
 *                                    Arguments that hold pointers or engine
 *                                    ids in memory hold indices into the
 *                                    stream's tables (used types, type ids,
 *                                    functions, globals, string constants,
 *                                    object properties).
 *   XXBYTE_ANGELSCRIPT_MODE_MEM32    the in-memory bytecode an engine runs
 *   XXBYTE_ANGELSCRIPT_MODE_MEM64    (asIScriptFunction::GetByteCode):
 *                                    little-endian 32-bit words; byte 0 is
 *                                    the opcode, byte 1 is zero, bytes 2-3
 *                                    the first 16-bit argument; pointer
 *                                    arguments are 4 (MEM32) or 8 (MEM64)
 *                                    bytes. Code unit 4.
 *
 * XXBYTE_ANGELSCRIPT_MODE_STRIPPED may be or'ed into the stream mode. It
 * does not change how instructions decode; for xxbyte_disasm_file it
 * overrides the file's "debug info stripped" flag: XXBYTE_MODE_AUTO takes
 * the flag from the file, STREAM reads the debug info as present and
 * STREAM | STRIPPED as stripped.
 *
 * Mnemonics are the engine's names without the "asBC_" prefix ("PshC4",
 * "CpyVtoV4", "JMPP"). Opcode = the instruction byte, id = opcode + 1.
 *
 * Operands, by role (xxbyte_angelscript_layout gives each field's role):
 *   VAR       INDEX XXBYTE_INDEX_VARIABLE (SIGNED): a stack variable
 *             offset in 32-bit words, printed "v3", "v-1"
 *   INT       IMMEDIATE (SIGNED), decimal: RET 2, CMPIi v1, -5
 *   UINT      IMMEDIATE, decimal (CMPIu, list buffer offsets and sizes)
 *   HEX       IMMEDIATE, "0x1F": PshC4, PshC8, SetV1/2/4/8, SetG4 value
 *   FLOAT     FLOAT, 4 bytes: CMPIf, ADDIf, SUBIf, MULIf; the shortest
 *             text that reads back as the same float ("1.5", "-0",
 *             "inf"), or "0x7FC00001" (the raw bits) for a NaN
 *   BRANCH    MEM modes: BRANCH, the absolute byte address of the target
 *             ("0x1C"); stream: IMMEDIATE (SIGNED, _FLAG_RELATIVE), the
 *             target's distance in instructions from the next
 *             instruction ("+3", "-7", "+0")
 *   FUNCTION  INDEX XXBYTE_INDEX_FUNCTION: CALL, CALLINTF, CALLSYS,
 *             Thiscall1 (engine function id in memory, used-function
 *             index in a stream), FuncPtr in a stream, the ALLOC
 *             constructor (in a stream 1 + used-function index, 0 none)
 *   IMPORT    INDEX XXBYTE_INDEX_IMPORT: CALLBND, the imported-function
 *             (bind) index
 *   TYPE      object type: INDEX XXBYTE_INDEX_TYPE (used-type index) in
 *             a stream, a pointer in memory (ALLOC, FREE, REFCPY,
 *             RefCpyV, OBJTYPE)
 *   TYPEID    INDEX XXBYTE_ANGELSCRIPT_INDEX_TYPEID: a type id (memory)
 *             or used-type-id index (stream): TYPEID, Cast, COPY, ADDSi,
 *             LoadThisR, LoadRObjR, LoadVObjR, SetListType
 *   PROPERTY  the object property of ADDSi, LoadThisR, LoadRObjR and
 *             LoadVObjR: a byte offset in memory (IMMEDIATE, SIGNED), a
 *             used-object-property index in a stream (INDEX
 *             XXBYTE_ANGELSCRIPT_INDEX_PROPERTY; for list-pattern types
 *             the adjusted list offset, as the engine writes it)
 *   GLOBAL    PGA, PshGPtr, PshG4, LDG, LdGRdR4, CpyGtoV4, CpyVtoG4,
 *             SetG4: a pointer in memory; in a stream INDEX
 *             XXBYTE_INDEX_GLOBAL ("g2", used global property 2) or
 *             INDEX XXBYTE_INDEX_STRING ("s0", string constant 0; PGA and
 *             PshGPtr only), the stored value being index * 2 + 1 or
 *             index * 2
 *   POINTER   JitEntry's argument (always 0 in a stream)
 * Pointers in memory are IMMEDIATE with _FLAG_POINTER, printed "0x...".
 * In memory, a nonzero byte 1 or unused 16-bit field (the engine writes
 * zero, a loaded function may leave them uninitialised) is kept in a last
 * operand, IMMEDIATE with _FLAG_PAD, printed " [pad 0xWWWWBB]" (byte 1 in
 * bits 0-7, the unused field in bits 8-23).
 *
 * Encoded integers (stream): first byte s|form|bits, s = 0x80 the sign;
 * 0x00-0x3F 6 bits; 0x40 + 5 bits and 1 byte; 0x60 + 4 bits and 2 bytes;
 * 0x70 + 3 bits and 3 bytes; 0x78 + 2 bits and 4 bytes; 0x7C + 1 bit and
 * 5 bytes; 0x7E + 1 bit and 6 bytes; 0x7F and 8 bytes; big-endian
 * magnitude. The decoder accepts exactly what the engine writes: the
 * shortest form, no negative zero (except the single byte 0x80, which is
 * how the writer stores INT64_MIN, e.g. the double -0.0 of SetV8/PshC8:
 * it decodes as INT64_MIN although the engine's reader loads 0), 16-bit
 * arguments in -32768..32767 and 32-bit ones in the int range. Anything
 * else is
 * XXBYTE_STATUS_INVALID_INSTRUCTION (the engine's reader would accept
 * some of it, read back to the same value).
 *
 * Groups: CALL, CALLINTF, CALLSYS, CALLBND, Thiscall1 and CallPtr are
 * CALL; RET is RETURN | STOP; JMP is JUMP | STOP; the other jumps are
 * CONDITIONAL. JMPP vN is SWITCH | JUMP | STOP: it jumps to the
 * (vN)-th of the JMP instructions that follow it (the engine's jump
 * table). table_count is the number of consecutive JMP instructions after
 * it in the buffer (with the compiler's fall-through JMP to the default
 * case when that follows the table), table_offset the JMPP's size; the
 * JMPs stay separate instructions. xxbyte_switch_entry gives key = the
 * entry index and target = the byte address of that JMP's target (MEM
 * modes), or in a stream the target's distance in instructions from the
 * JMPP.
 */
#define XXBYTE_ANGELSCRIPT_MODE_STREAM 0x027u
#define XXBYTE_ANGELSCRIPT_MODE_MEM32 0x127u
#define XXBYTE_ANGELSCRIPT_MODE_MEM64 0x227u
#define XXBYTE_ANGELSCRIPT_MODE_STRIPPED 0x400u
#define XXBYTE_ANGELSCRIPT_MODE_DEFAULT XXBYTE_ANGELSCRIPT_MODE_STREAM

#define XXBYTE_ANGELSCRIPT_INDEX_TYPEID (XXBYTE_INDEX_FAMILY_FIRST + 0)
#define XXBYTE_ANGELSCRIPT_INDEX_PROPERTY (XXBYTE_INDEX_FAMILY_FIRST + 1)

#define XXBYTE_ANGELSCRIPT_OPERAND_FLAG_RELATIVE 0x1000u /* stream jump: instructions */
#define XXBYTE_ANGELSCRIPT_OPERAND_FLAG_POINTER 0x2000u  /* raw pointer (MEM modes) */
#define XXBYTE_ANGELSCRIPT_OPERAND_FLAG_PAD 0x4000u      /* nonzero padding (MEM modes) */

/* Opcode count (asBC_MAXBYTECODE): opcodes 0-200 are defined. */
#define XXBYTE_ANGELSCRIPT_OPCODE_COUNT 201u

/* Argument roles. */
enum {
    XXBYTE_ANGELSCRIPT_ROLE_VAR = 1,
    XXBYTE_ANGELSCRIPT_ROLE_INT,
    XXBYTE_ANGELSCRIPT_ROLE_UINT,
    XXBYTE_ANGELSCRIPT_ROLE_HEX,
    XXBYTE_ANGELSCRIPT_ROLE_FLOAT,
    XXBYTE_ANGELSCRIPT_ROLE_BRANCH,
    XXBYTE_ANGELSCRIPT_ROLE_FUNCTION,
    XXBYTE_ANGELSCRIPT_ROLE_FUNCPTR, /* FuncPtr: pointer (memory), function index (stream) */
    XXBYTE_ANGELSCRIPT_ROLE_IMPORT,
    XXBYTE_ANGELSCRIPT_ROLE_TYPE,
    XXBYTE_ANGELSCRIPT_ROLE_TYPEID,
    XXBYTE_ANGELSCRIPT_ROLE_PROPERTY,
    XXBYTE_ANGELSCRIPT_ROLE_GLOBAL,
    XXBYTE_ANGELSCRIPT_ROLE_POINTER
};

/* Argument widths in memory: 2, 4, 8, or 0 for a pointer (4 or 8). */
typedef struct xxbyte_angelscript_layout {
    const char *name;
    uint32_t count;      /* arguments, 0-3 */
    uint8_t width[3];
    uint8_t role[3];
    uint32_t mem_size[2]; /* bytes in memory for MEM32 (index 0) and MEM64 (1) */
} xxbyte_angelscript_layout;

/* Name of an opcode, NULL when undefined (>= 201). */
XXBYTE_API const char *xxbyte_angelscript_opcode_name(uint32_t opcode);
/* Opcode of a mnemonic, case-insensitive; -1 when unknown. */
XXBYTE_API int32_t xxbyte_angelscript_opcode_from_name(const char *name);
/* Argument layout of an opcode; XXBYTE_STATUS_INVALID_INSTRUCTION when undefined. */
XXBYTE_API xxbyte_status xxbyte_angelscript_opcode_layout(uint32_t opcode, xxbyte_angelscript_layout *layout);

/*
 * Reads one encoded integer at data[0..size): *value, and *length the
 * bytes used. strict nonzero rejects what SaveByteCode never writes
 * (longer forms than needed, negative zero, magnitudes >= 2^63).
 */
XXBYTE_API xxbyte_status xxbyte_angelscript_read_encoded(const uint8_t *data, size_t size, int strict, int64_t *value, uint32_t *length);
/* Writes the encoding SaveByteCode uses for value (1-9 bytes) to out
 * (at least 9 bytes); returns the length. */
XXBYTE_API uint32_t xxbyte_angelscript_write_encoded(int64_t value, uint8_t *out);

/* Mode names "stream", "stream-stripped", "mem32", "mem64"; NULL for an invalid mode. */
XXBYTE_API const char *xxbyte_angelscript_mode_name(uint32_t mode);
XXBYTE_API xxbyte_status xxbyte_angelscript_mode_from_name(const char *name, uint32_t *mode);

/*
 * Container listing. xxbyte_disasm_file(XXBYTE_FAMILY_ANGELSCRIPT, ...)
 * reads a whole saved-bytecode stream (asIScriptModule::SaveByteCode,
 * format of 2.39.0): the debug-info flag, enums with their values, class
 * and interface declarations, funcdefs, methods and behaviours, class
 * properties, typedefs, global variables, script functions, imported
 * functions and the tables the bytecode refers to (used types, type ids,
 * functions, global properties, string constants, object properties). Every
 * script function is listed with its signature, variables and bytecode,
 * one instruction per line with its file offset and instruction number,
 * and a comment naming what the arguments refer to. Modes: XXBYTE_MODE_AUTO
 * (the debug flag from the file) or STREAM (| STRIPPED) to override it;
 * the MEM modes are XXBYTE_STATUS_UNSUPPORTED_MODE. A stream that does not
 * parse is XXBYTE_STATUS_INVALID_INSTRUCTION or _TRUNCATED, with the
 * listing of what was read.
 */

#ifdef __cplusplus
}
#endif

#endif
