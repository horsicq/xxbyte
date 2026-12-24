/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_FAS_H
#define XXBYTE_XXBYTE_FAS_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_FAS
#error "the AutoLISP FAS decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * AutoCAD compiled AutoLISP: FAS files (FAS2/FAS3/FAS4) and the VLX
 * container that bundles them. Aimed at malware triage.
 *
 * SPEC-ONLY. No AutoCAD, no FAS compiler and no reference disassembler was
 * available, and none was used: the container layout, the FAS4 key stream
 * and the opcode set below are a reconstruction from what is publicly known
 * about the format, written down once here and implemented twice (this
 * decoder and tools/fas/fas_ref.py). No code of any GPL tool was used.
 * docs/fas.md in xxasm gives the confidence of every opcode; none is
 * better than "medium". Treat names, operand layouts and the symbol names
 * the listing reconstructs as hints, not as proof.
 *
 * Mode: XXBYTE_FAS_MODE_FAS (the only one; FAS2, FAS3 and FAS4 share the
 * VM, they differ in the container only).
 *
 * One instruction is one opcode byte and its operands, little-endian:
 *
 *   op    mnemonic      operands                    group
 *   0x01  push_nil
 *   0x02  push_t
 *   0x03  getval        v (u16 vars index)
 *   0x06  setq          v
 *   0x09  push          v
 *   0x0A  pop
 *   0x0B  dup
 *   0x0D  brf           rel16                       CONDITIONAL
 *   0x0E  brt           rel16                       CONDITIONAL
 *   0x0F  jmp           rel16                       JUMP | STOP
 *   0x10  and_brf       rel16                       CONDITIONAL
 *   0x11  or_brt        rel16                       CONDITIONAL
 *   0x14  entry         u16 locals, u8 min, u8 max, u8 flags
 *   0x16  ret                                       RETURN | STOP
 *   0x19  clear         u16 n, n x u16 local (a list, see below)
 *   0x23  null          0x24 atom   0x2A car   0x2B cdr   0x2C cons
 *   0x32  push_int      s8
 *   0x33  push_int32    s32
 *   0x34  call          u8 argc, v function, u8 flags   CALL
 *   0x35  call_builtin  u8 argc, v function, u8 flags   CALL
 *   0x39  list          u8 count
 *   0x3A  defun         v name, u32 entry (stream offset)
 *   0x3B  push_real     f64
 *   0x55  push_str      u16 n, n bytes
 *   0x56  push_symname  u16 n, n bytes
 *   0x57  jmp32         rel32                       JUMP | STOP
 *   0x5C  ld_local      l (u16 local index)
 *   0x5D  st_local      l
 *   0x67  brf32         rel32                       CONDITIONAL
 *   0x68  brt32         rel32                       CONDITIONAL
 *
 * Every other opcode byte is XXBYTE_STATUS_INVALID_INSTRUCTION.
 *
 * Operands:
 *   v       INDEX XXBYTE_FAS_INDEX_VAR, flag XXBYTE_FAS_OPERAND_FLAG_SYMBOL
 *           (a symbol or constant of the module's vars table), "v12"
 *   l       INDEX XXBYTE_INDEX_LOCAL, "l3"
 *   rel     BRANCH: value is the absolute target, address + size + the
 *           signed offset (relative to the next instruction); printed as
 *           the offset, "+12" / "-30"; flag SIGNED
 *   entry   BRANCH with XXBYTE_FAS_OPERAND_FLAG_ENTRY: value is the raw
 *           offset in the function stream (absolute, not address-relative),
 *           printed "@120"; the instruction is not a transfer (group NONE)
 *   u8/u16  IMMEDIATE; s8/s32 IMMEDIATE, SIGNED
 *   f64     FLOAT (size 8, value the IEEE bits); printed as the shortest
 *           decimal that reads back, or "nan:0x7FF8000000000000" for NaN
 *   bytes   BYTES (value the offset of the first text byte from the
 *           opcode, size the count), flag XXBYTE_FAS_OPERAND_FLAG_STRING or
 *           XXBYTE_FAS_OPERAND_FLAG_SYMNAME; printed quoted, with \" \\
 *           \n \r \t and \xHH (two upper-case hex digits) for every other
 *           byte outside 0x20-0x7E
 *   clear   one IMMEDIATE operand (the count, size 2) and a table of count
 *           u16 locals at table_offset 3: "clear [l0, l4]"
 * Several operands are separated by ", ": "call 2, v15, 0",
 * "entry 3, 1, 1, 0", "defun v7, @120". Every encoding prints in exactly
 * one way, so decode -> print -> assemble (xxasm processor "fas") gives the
 * same bytes back.
 *
 * Calls (call, call_builtin) are CALL; ret RETURN | STOP; jmp/jmp32
 * JUMP | STOP; the branches CONDITIONAL. Symbol references are the v
 * operands (flag XXBYTE_FAS_OPERAND_FLAG_SYMBOL).
 */
#define XXBYTE_FAS_MODE_FAS 1u
#define XXBYTE_FAS_MODE_DEFAULT XXBYTE_FAS_MODE_FAS

#define XXBYTE_FAS_INDEX_VAR (XXBYTE_INDEX_FAMILY_FIRST + 0)

#define XXBYTE_FAS_OPERAND_FLAG_SYMBOL 0x1000u  /* v operand: a vars-table reference */
#define XXBYTE_FAS_OPERAND_FLAG_ENTRY 0x2000u   /* defun's function entry offset */
#define XXBYTE_FAS_OPERAND_FLAG_STRING 0x4000u  /* push_str text */
#define XXBYTE_FAS_OPERAND_FLAG_SYMNAME 0x8000u /* push_symname text */

#define XXBYTE_FAS_OPCODE_COUNT 256u

/* Mnemonic of an opcode byte, or NULL when it is not in the set. */
XXBYTE_API const char *xxbyte_fas_opcode_name(uint32_t opcode);
/* Operand shape of an opcode, or NULL: one letter per operand,
 * 'b' u8, 'c' s8, 'w' u16, 'd' s32, 'v' vars index, 'l' local index,
 * 'j' rel16, 'J' rel32, 'E' entry u32, 'r' f64, 's' string, 'y' symbol
 * name, 'L' local list (clear); "" for none. */
XXBYTE_API const char *xxbyte_fas_opcode_shape(uint32_t opcode);
/* "medium" or "low": how sure the reconstruction is (docs/fas.md). */
XXBYTE_API const char *xxbyte_fas_opcode_confidence(uint32_t opcode);
/* Opcode of a mnemonic (case-insensitive), or -1. */
XXBYTE_API int32_t xxbyte_fas_opcode_from_name(const char *name);

/* Local index entry of a clear list (index < table_count). */
XXBYTE_API xxbyte_status xxbyte_fas_table_entry(const xxbyte_instruction *instruction, uint32_t index, uint32_t *local);

/*
 * The FAS4 stream cipher, in place (it is its own inverse). With key
 * k[0..n), byte i is XORed with k[i mod n] ^ k[(i + 1) mod n]. A key of
 * length 0 or 1 leaves the data unchanged. Reconstructed, confidence low.
 */
XXBYTE_API void xxbyte_fas_crypt(uint8_t *data, size_t size, const uint8_t *key, size_t key_size);

/*
 * FAS container (reconstruction, see docs/fas.md):
 *   optional CR/LF/blanks, "FAS2-FILE" | "FAS3-FILE" | "FAS4-FILE", the
 *   rest of that line (" ; Do not change it!") up to and including LF;
 *   then two streams, the function stream and the resource stream, each
 *     blanks/CR/LF, decimal length, blanks/CR/LF, decimal vars count,
 *     blanks, '$', length bytes of code,
 *     FAS4 only: a key length byte and that many key bytes (the stream is
 *     encrypted with xxbyte_fas_crypt; key length 0 means plain);
 *   then a trailer (anything, often ";fas4 crunch").
 */
typedef struct xxbyte_fas_stream {
    size_t header_offset; /* first byte of the decimal length */
    size_t data_offset;   /* first code byte */
    size_t size;          /* code bytes */
    uint32_t vars;        /* the vars count before '$' */
    size_t key_offset;    /* FAS4: first key byte (the length byte is before it) */
    size_t key_size;      /* FAS4: key bytes; 0 otherwise */
} xxbyte_fas_stream;

typedef struct xxbyte_fas_info {
    uint32_t version;  /* 2, 3 or 4 */
    size_t magic_offset;
    size_t header_end; /* first byte after the header line */
    xxbyte_fas_stream function_stream;
    xxbyte_fas_stream resource_stream;
    size_t trailer_offset; /* first byte after the resource stream */
} xxbyte_fas_info;

/* Parses the container in data[0..size). OK, INVALID_INSTRUCTION (not a FAS
 * file, or a malformed header), or TRUNCATED. */
XXBYTE_API xxbyte_status xxbyte_fas_parse(const uint8_t *data, size_t size, xxbyte_fas_info *info);

/* Mode name "fas"; NULL for an invalid mode. */
XXBYTE_API const char *xxbyte_fas_mode_name(uint32_t mode);
XXBYTE_API xxbyte_status xxbyte_fas_mode_from_name(const char *name, uint32_t *mode);

/*
 * Container listing. xxbyte_disasm_file(XXBYTE_FAMILY_FAS, ...) lists
 *   - a FAS file: the header, both streams (decrypted for FAS4) with every
 *     instruction's stream offset, bytes and text, and comments: the
 *     control flow of the instruction ("call", "return", "jump",
 *     "branch"), the reconstructed vars-table entry of every v operand (heuristic: the
 *     n-th literal of the resource stream is v<n>), branch and entry
 *     targets, function starts (entry opcodes and defun targets), and
 *     triage tags for symbols and strings: [exec] [file] [registry] [com]
 *     [reactor] [startup] [net]; then the trailer;
 *   - a VLX file (magic "VRTLIB-1"): every record (u32 size, u16 type, u8
 *     name length, name, data, padded to 4 bytes), and the FAS listing of
 *     every record whose data is a FAS file (found by content, not type).
 * An opcode byte outside the set is listed as "db 0xNN" and the sweep goes
 * on with the next byte. Structural damage stops the listing with
 * TRUNCATED or INVALID_INSTRUCTION.
 */

#ifdef __cplusplus
}
#endif

#endif
