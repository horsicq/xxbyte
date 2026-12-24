/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_AMX_H
#define XXBYTE_XXBYTE_AMX_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_AMX
#error "the Pawn AMX bytecode decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Pawn abstract machine (AMX) P-code: the code of compiled Pawn scripts
 * (.amx: SA-MP / open.mp, AMX Mod X plugins, embedded Pawn). Code is a
 * sequence of little-endian cells (2, 4 or 8 bytes); an instruction is an
 * opcode cell followed by parameter cells. Opcode numbers, mnemonics and
 * operands follow the Pawn sources of each release (Apache-2.0, ITB
 * CompuPhase; see tools/amx/README.md).
 *
 * Mode: XXBYTE_AMX_MODE(file version, cell size in bytes).
 *   version 7, 8   Pawn 3.0-3.2 without macro opcodes (SA-MP 0.3 scripts
 *                  are version 8); 135 is sysreq.d, 8 adds break
 *   version 9      Pawn 3.2 with macro opcodes (push2..push5, load.both,
 *                  const, sysreq.n)
 *   version 10     Pawn 3.3: packed opcodes (load.p.pri: the parameter in
 *                  the upper half of the opcode cell), overlays (icall,
 *                  iretn, iswitch, icasetbl), position-independent code
 *   version 11     Pawn 4.x: the reorganized instruction set (stor,
 *                  sysreq, pushm.c, load2, call.ovl, ...)
 *   cell size      2 (16-bit cells), 4 (the default) or 8 (64-bit)
 * The unit size is the cell size. In versions 7-9 the parameter of a jump,
 * call, switch or case-table entry is the absolute code offset; in
 * versions 10 and 11 it is relative to the opcode (to the case-table cell
 * for table entries), and BRANCH operands are absolute addresses in the
 * caller's address space either way (the code offset when listing a file).
 * In versions 10 and 11 the opcode is the lower half of the opcode cell; an
 * unpacked opcode with nonzero upper bits is invalid. Opcode 0 is invalid
 * before version 11, where it is nop. Each version decodes the opcodes its
 * loader accepts (amx_BrowseRelocate / VerifyPcode of the release);
 * version 11 decodes all 175 opcodes of pawndisasm, including sysreq.d,
 * sysreq.nd and the overlay opcodes.
 *
 * Operands (cell values; DATA and FRAME operands are XXBYTE_OPERAND_MEMORY
 * with kind XXBYTE_AMX_REG_DAT / _FRM / _STK, value the offset, size the
 * cell size when the instruction reads or writes the cell, 0 when it only
 * forms the address: addr.pri, push.adr, ...):
 *   constants            IMMEDIATE, SIGNED                "const.pri -5"
 *   data addresses       MEMORY DAT, hexadecimal          "load.pri 0x1C"
 *   frame offsets        MEMORY FRM, signed decimal       "load.s.pri -4"
 *   pick                 MEMORY STK                       "pick 8"
 *   jump, call, switch   BRANCH, absolute, hexadecimal    "jzer 0x44"
 *   sysreq, sysreq.c,    INDEX XXBYTE_AMX_INDEX_NATIVE    "sysreq.n 2, 8"
 *   sysreq.n             (then IMMEDIATE byte count)
 *   sysreq.d, sysreq.nd  IMMEDIATE native address, hex    "sysreq.d 0x401000"
 *   call.ovl, icall      INDEX XXBYTE_AMX_INDEX_OVERLAY   "call.ovl 3"
 *   packed operands      as their unpacked form, with XXBYTE_AMX_OPERAND_FLAG_PACKED
 *                        and size 0: the upper half of the opcode cell,
 *                        sign-extended ("load.p.s.pri -4")
 * lref and sref operands carry XXBYTE_AMX_OPERAND_FLAG_INDIRECT (the cell
 * at the address holds the address). Data addresses print masked to the
 * cell size: a packed data address -4 prints as 0xFFFFFFFC in 32-bit mode.
 *
 * Table instructions (table_count, table_offset):
 *   casetbl      IMMEDIATE record count, BRANCH default target, then
 *                table_count (key, target) records: "casetbl 0x108, [1,
 *                0xA0], [2, 0xC8]"; group SWITCH | PAYLOAD; xxbyte_switch_entry
 *                and xxbyte_amx_case_entry read the records
 *   casetbl.ovl  the same with overlay indices (INDEX _OVERLAY) instead of
 *   icasetbl     targets: "casetbl.ovl 0, [1, 2]"; PAYLOAD only
 *   pushm.c ...  IMMEDIATE count (PACKED in pushm.p.*), then count values
 *   pushrm.* (v11)  of the element kind: "pushm.c 1, 2, 3", "pushm.s -4, -8"
 *   file, symbol IMMEDIATE byte count, then the bytes as cells:
 *   (v7, v8)     "symbol 0x4, 0x6261" (the count must be a multiple of the
 *                cell size)
 * xxbyte_amx_list_value reads the list and blob cells.
 *
 * Groups: jumps, jump.pri and the switch opcodes JUMP | STOP; conditional
 * jumps CONDITIONAL; call, call.pri, call.ovl, icall and the sysreq opcodes
 * CALL; ret, retn, retn.ovl, iretn, halt and halt.p RETURN | STOP.
 */
#define XXBYTE_AMX_MODE(version, cell_bytes) (((uint32_t)(cell_bytes) << 8) | (uint32_t)(version))
#define XXBYTE_AMX_MODE_VERSION(mode) ((uint32_t)(mode) & 0xFFu)
#define XXBYTE_AMX_MODE_CELL(mode) (((uint32_t)(mode) >> 8) & 0xFu)
#define XXBYTE_AMX_MODE_DEFAULT XXBYTE_AMX_MODE(11, 4)
#define XXBYTE_AMX_VERSION_MIN 7u
#define XXBYTE_AMX_VERSION_MAX 11u

#define XXBYTE_AMX_INDEX_NATIVE (XXBYTE_INDEX_FAMILY_FIRST + 0)
#define XXBYTE_AMX_INDEX_OVERLAY (XXBYTE_INDEX_FAMILY_FIRST + 1)

#define XXBYTE_AMX_REG_DAT 0u /* data segment */
#define XXBYTE_AMX_REG_FRM 1u /* stack frame */
#define XXBYTE_AMX_REG_STK 2u /* stack pointer */

#define XXBYTE_AMX_OPERAND_FLAG_PACKED 0x1000u
#define XXBYTE_AMX_OPERAND_FLAG_INDIRECT 0x2000u

/* Operand kinds (xxbyte_amx_opcode_info) */
enum {
    XXBYTE_AMX_KIND_NONE = 0,
    XXBYTE_AMX_KIND_CONST,
    XXBYTE_AMX_KIND_DATA,
    XXBYTE_AMX_KIND_FRAME,
    XXBYTE_AMX_KIND_STACK,
    XXBYTE_AMX_KIND_JUMP,
    XXBYTE_AMX_KIND_CALL,
    XXBYTE_AMX_KIND_JREL,          /* jrel (v7-v10): relative to the next instruction */
    XXBYTE_AMX_KIND_NATIVE,
    XXBYTE_AMX_KIND_NATIVE_ADDRESS,
    XXBYTE_AMX_KIND_OVERLAY
};

/* Instruction layouts */
enum {
    XXBYTE_AMX_FORM_FIXED = 0,   /* operand_count operands */
    XXBYTE_AMX_FORM_CASETBL,     /* casetbl */
    XXBYTE_AMX_FORM_CASETBL_OVL, /* casetbl.ovl, icasetbl */
    XXBYTE_AMX_FORM_LIST,        /* pushm.c and friends: count, values */
    XXBYTE_AMX_FORM_BLOB         /* file, symbol: byte count, bytes */
};

typedef struct xxbyte_amx_opcode_info {
    const char *mnemonic;
    uint32_t opcode;
    uint32_t id;
    uint32_t group;
    uint8_t form;          /* XXBYTE_AMX_FORM_* */
    uint8_t packed;        /* the (first) parameter is in the opcode cell */
    uint8_t operand_count; /* FIXED: number of operands */
    uint8_t indirect;      /* lref, sref */
    uint8_t address;       /* only forms the address (addr.pri, push.adr) */
    uint8_t kinds[5];      /* FIXED: operand kinds; LIST: kinds[0] is the element kind */
} xxbyte_amx_opcode_info;

/* The instruction-set entry of opcode in mode; UNSUPPORTED_MODE or
 * INVALID_INSTRUCTION when there is none. */
XXBYTE_API xxbyte_status xxbyte_amx_opcode_info_get(uint32_t mode, uint32_t opcode, xxbyte_amx_opcode_info *info);
/* The opcode of a mnemonic in mode (case-insensitive). */
XXBYTE_API xxbyte_status xxbyte_amx_find_opcode(uint32_t mode, const char *mnemonic, uint32_t *opcode);
/* Number of opcode slots of mode (valid or not), 0 for an invalid mode. */
XXBYTE_API uint32_t xxbyte_amx_opcode_count(uint32_t mode);

/* Record index (0 .. table_count-1) of casetbl, casetbl.ovl or icasetbl:
 * key and target (an absolute address for casetbl, an overlay index for the
 * overlay tables). */
XXBYTE_API xxbyte_status xxbyte_amx_case_entry(const xxbyte_instruction *instruction, uint32_t index, int64_t *key, int64_t *target);
/* Cell index (0 .. table_count-1) of a list (pushm.*) or blob (file,
 * symbol), sign-extended. */
XXBYTE_API xxbyte_status xxbyte_amx_list_value(const xxbyte_instruction *instruction, uint32_t index, int64_t *value);

/* Mode names "v11", "v11-16", "v11-64", "v8", ... (32-bit cells have no
 * suffix); NULL for an invalid mode. */
XXBYTE_API const char *xxbyte_amx_mode_name(uint32_t mode);
XXBYTE_API xxbyte_status xxbyte_amx_mode_from_name(const char *name, uint32_t *mode);

/*
 * The header of an .amx file (AMX_HEADER; 56 bytes before file version 10,
 * 60 with the overlay table offset from version 10 on). All fields are
 * file offsets as the file has them.
 */
typedef struct xxbyte_amx_header {
    uint32_t size;
    uint16_t magic;        /* 0xF1E2 16-bit, 0xF1E0 32-bit, 0xF1E1 64-bit cells */
    uint8_t file_version;
    uint8_t amx_version;
    uint16_t flags;
    uint16_t defsize;      /* table record size */
    uint32_t cod, dat, hea, stp, cip;
    uint32_t publics, natives, libraries, pubvars, tags, nametable, overlays; /* overlays 0 before v10 */
    uint32_t header_size;
    uint32_t cell_size;    /* from the magic */
    uint32_t mode;         /* XXBYTE_AMX_MODE(file_version, cell_size) */
} xxbyte_amx_header;

#define XXBYTE_AMX_FLAG_OVERLAY 0x0001u   /* v10+ */
#define XXBYTE_AMX_FLAG_DEBUG 0x0002u
#define XXBYTE_AMX_FLAG_COMPACT 0x0004u   /* v7-v10: compact encoding */
#define XXBYTE_AMX_FLAG_SLEEP 0x0008u
#define XXBYTE_AMX_FLAG_NOCHECKS_V10 0x0010u /* v7-v10 */
#define XXBYTE_AMX_FLAG_NOCHECKS 0x0004u  /* v11 */
#define XXBYTE_AMX_FLAG_CRYPT 0x0010u     /* v11 */
#define XXBYTE_AMX_FLAG_DSEG_INIT 0x0020u

/* Parses and checks the header (magic, version 7-11, defsize, ordered
 * in-range table offsets). INVALID_INSTRUCTION for anything else,
 * TRUNCATED when data is shorter than the header, UNSUPPORTED_FORMAT for
 * other file versions. */
XXBYTE_API xxbyte_status xxbyte_amx_parse_header(const uint8_t *data, size_t size, xxbyte_amx_header *header);

/*
 * Expands the compact encoding (AMX_FLAG_COMPACT, file versions 7-10) of
 * the code and data: in[0..in_size) (the file from hdr.cod to hdr.size)
 * into out[0..out_size) (hdr.hea - hdr.cod bytes). Every cell is a big-
 * endian sequence of 7-bit groups, bit 7 set on all but the last byte,
 * sign-extended from bit 6 of the first byte. TRUNCATED when the input
 * ends early, INVALID_INSTRUCTION when it holds more cells than fit.
 */
XXBYTE_API xxbyte_status xxbyte_amx_expand(const uint8_t *in, size_t in_size, uint32_t cell_size, uint8_t *out, size_t out_size);

/*
 * Container listing. xxbyte_disasm_file(XXBYTE_FAMILY_AMX, ...) lists an
 * .amx file: the header, the public functions, natives, libraries, public
 * variables, tags and overlays (names from the name table, or the inline
 * names of 19-character records), the code (compact encoding expanded) with
 * a header line at every public function and every proc, native names for
 * sysreq operands and public names for call targets, and the data segment
 * as hexadecimal cells. XXBYTE_MODE_AUTO takes the mode from the header; an
 * explicit mode overrides the version and the cell size. Encrypted files
 * (AMX_FLAG_CRYPT, v11) are reported, not listed.
 */

#ifdef __cplusplus
}
#endif

#endif
