/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_GLULX_H
#define XXBYTE_XXBYTE_GLULX_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_GLULX
#error "the Glulx decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Glulx code, after the Glulx VM specification 3.1.3 (Andrew Plotkin). One
 * instruction per decode: the opcode number (1, 2 or 4 bytes: 0x00-0x7F,
 * 0x8000 + n, 0xC0000000 + n), the addressing-mode nibbles (two per byte,
 * the first operand in the low nibble), then the operand data in operand
 * order, all big-endian.
 *
 * Mode: XXBYTE_GLULX_MODE_DEFAULT (0), every opcode of the 3.1.3 spec,
 * including the float (0x190-0x1C9) and double (0x200-0x239) opcodes.
 * Unknown opcode numbers, the unused addressing modes 4 and 0xC, and the
 * constant modes 1-3 for a store operand are invalid.
 *
 * Operands (operands[], in the spec's order, loads and stores mixed;
 * extra holds the addressing mode 0-15 of every operand):
 *   constant (modes 0-3)   IMMEDIATE, SIGNED, size 0/1/2/4, value
 *                          sign-extended (mode 0 is the constant 0)
 *   memory (5-7)           MEMORY, kind 0, size 1/2/4, value the address
 *   RAM (13-15)            MEMORY, kind 1, value the offset from RAMSTART
 *   local (9-11)           REGISTER, FLAG_LOCAL, value the frame offset
 *   stack (8)              REGISTER, FLAG_STACK, value 0 (load: pop,
 *                          store: push)
 *   discard (store mode 0) NONE, FLAG_STORE
 * Store operands carry XXBYTE_GLULX_OPERAND_FLAG_STORE. The branch operand
 * (the last load of jump, jz .. jleu, jfeq .. jisinf, jdeq .. jdisinf and
 * of catch) in a constant mode is BRANCH with the absolute target (the
 * address after the instruction + offset - 2), or, for the offsets 0 and 1,
 * IMMEDIATE 0 / 1 with XXBYTE_GLULX_OPERAND_FLAG_RETURN; in other modes it
 * is the plain operand.
 *
 * Text (xxbyte_format; xxasm accepts the same), operands in spec order:
 *   add 5, local4, sp          constant, local at frame offset 4, push
 *   copy [0x1A30], [ram+0x10]  memory address / RAM offset
 *   callf 0x1F4, discard       store mode 0
 *   jz sp, 0x2A4               branch target (absolute)
 *   jne local0, 3, rtrue       branch offset 1 (return 1); rfalse = 0
 *   aload sp, -1, sp           constants: decimal when -255..255, else hex
 * Encodings a canonical assembler would not choose carry a marker:
 *   5:2  [0x10]:4  local4:2    an operand wider than needed (constants:
 *                              0 is mode 0, then 1, 2 or 4 bytes; addresses
 *                              and offsets unsigned); 0:1 is constant 0
 *                              with one data byte
 *   0x2A4:4  rfalse:1          a branch wider than the smallest width
 *                              that reaches the target (rfalse is mode 0,
 *                              rtrue one byte)
 *   add.2  nop.4               an opcode number in a longer form
 *
 * Groups: call, callf* CALL; tailcall CALL | RETURN | STOP; return
 * RETURN | STOP; throw THROW | STOP; jump, jumpabs JUMP | STOP; catch JUMP
 * (control comes back after it on a throw); the conditional branches
 * CONDITIONAL; quit and restart STOP.
 */
#define XXBYTE_GLULX_MODE_DEFAULT 0u

#define XXBYTE_GLULX_OPERAND_FLAG_STORE 0x1000u
#define XXBYTE_GLULX_OPERAND_FLAG_LOCAL 0x2000u
#define XXBYTE_GLULX_OPERAND_FLAG_STACK 0x4000u
#define XXBYTE_GLULX_OPERAND_FLAG_RETURN 0x8000u

/* MEMORY operand kinds */
#define XXBYTE_GLULX_MEMORY_ABSOLUTE 0u
#define XXBYTE_GLULX_MEMORY_RAM 1u

/* Operand roles (xxbyte_glulx_opcode_info.signature characters) */
#define XXBYTE_GLULX_LOAD 'L'
#define XXBYTE_GLULX_STORE 'S'
#define XXBYTE_GLULX_BRANCH 'B' /* a load operand that is a branch offset */

typedef struct xxbyte_glulx_opcode_info {
    const char *mnemonic;
    uint32_t id;     /* the instruction id */
    uint32_t number; /* the opcode number */
    uint32_t group;
    const char *signature; /* one of L, S, B per operand, in order */
    uint32_t operand_count;
} xxbyte_glulx_opcode_info;

/* The instruction of an opcode number; INVALID_INSTRUCTION when there is
 * none. */
XXBYTE_API xxbyte_status xxbyte_glulx_opcode_info_get(uint32_t number, xxbyte_glulx_opcode_info *info);
/* The instruction of a mnemonic (case-insensitive). */
XXBYTE_API xxbyte_status xxbyte_glulx_find_opcode(const char *mnemonic, xxbyte_glulx_opcode_info *info);
/* The info of a decoded instruction. */
XXBYTE_API xxbyte_status xxbyte_glulx_instruction_info(const xxbyte_instruction *instruction, xxbyte_glulx_opcode_info *info);
/* The number of opcodes (ids 1 .. count). */
XXBYTE_API uint32_t xxbyte_glulx_opcode_count(void);

/*
 * Game files (.ulx, and the GLUL chunk of a Blorb .gblorb).
 * xxbyte_glulx_parse_header checks the 36-byte header: the magic "Glul",
 * RAMSTART <= EXTSTART <= ENDMEM, all multiples of 256, RAMSTART >= 36,
 * EXTSTART <= the data size, the start function inside memory. TRUNCATED
 * when data is
 * shorter than 36 bytes, UNSUPPORTED_FORMAT without the magic,
 * INVALID_INSTRUCTION for an inconsistent map.
 */
typedef struct xxbyte_glulx_header {
    uint32_t version; /* 0x00030103 for 3.1.3 */
    uint32_t ram_start, ext_start, end_mem, stack_size, start_func, decoding_table, checksum;
} xxbyte_glulx_header;

XXBYTE_API xxbyte_status xxbyte_glulx_parse_header(const uint8_t *data, size_t size, xxbyte_glulx_header *header);

/*
 * Container listing. xxbyte_disasm_file(XXBYTE_FAMILY_GLULX, ...) lists a
 * game file or the GLUL chunk of a Blorb file (IFRS form): the header, the
 * functions found from the start function, from constant call operands
 * (call, tailcall, callf*) and after the end of each function (a 0xC0 or
 * 0xC1 type byte after zero padding), each with its locals format and
 * decoded instructions, and the strings (0xE0 Latin-1, 0xE2 Unicode)
 * named by constant streamstr operands as comments; compressed strings
 * (0xE1) are named, not decoded. XXBYTE_MODE_AUTO and 0 are the same.
 */

#ifdef __cplusplus
}
#endif

#endif
