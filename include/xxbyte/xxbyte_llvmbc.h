/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_LLVMBC_H
#define XXBYTE_XXBYTE_LLVMBC_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_LLVMBC
#error "the LLVM bitcode (bitstream) decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * LLVM bitcode: the LLVM bitstream container (LLVM's "LLVM Bitcode File
 * Format" document). A stream is a 32-bit magic followed by a sequence of
 * entries; every entry starts with an abbreviation id of the current
 * block's width (2 bits at the top level):
 *   0  END_BLOCK        ends the block, then aligns to 32 bits
 *   1  ENTER_SUBBLOCK   block id (VBR8), new abbreviation id width (VBR4),
 *                       align to 32 bits, block length in 32-bit words
 *   2  DEFINE_ABBREV    operand count (VBR5); per operand a literal bit and
 *                       a VBR8 value, or a 3-bit encoding (1 fixed, 2 VBR,
 *                       3 array, 4 char6, 5 blob) and a VBR5 width for
 *                       fixed and VBR
 *   3  UNABBREV_RECORD  code (VBR6), operand count (VBR6), operands (VBR6)
 *   4+ an abbreviated record, laid out by the abbreviation with that id:
 *                       the abbreviations from BLOCKINFO for the block id
 *                       first, then the ones the block defines itself
 *
 * The decode unit is one entry. Entries are bit-granular, so for this
 * family:
 *   - address is the BIT offset of the entry from the start of the
 *     bitstream (bit 0 is the first bit of the magic; for a wrapped file the
 *     first bit at the wrapper's offset field). Alignment to 32 bits is
 *     computed from it, so it must be the real stream offset.
 *   - code points at the byte that holds the entry's first bit, which is bit
 *     (address & 7) of code[0] (bits are numbered from the least significant
 *     bit of each byte, as the bitstream stores them);
 *   - size is the number of bytes from code[0] that the entry touches;
 *     xxbyte_llvmbc_entry_bits gives its exact length in bits (it is kept in
 *     table_offset; table_count is 0);
 *   - operand sizes are encoded widths in BITS, not bytes.
 * The plain linear sweep (xxbyte_disasm_buf) knows nothing of blocks and
 * abbreviations; use xxbyte_disasm_file or the stream walker below.
 *
 * The decode context (xxbyte_decode_ex) is a const xxbyte_llvmbc_state *:
 * the abbreviation id width, the block id and the abbreviations of the
 * current block. NULL is the top level: width 2, no block, no
 * abbreviations. An abbreviated record refers to its abbreviation in the
 * context (as code refers to the input): keep the abbreviation alive and
 * unchanged until the instruction is formatted or read.
 *
 * Modes: XXBYTE_LLVMBC_MODE_IR (LLVM IR block and record names, from
 * llvm-bcanalyzer and LLVMBitCodes.h; streams with the 'BC' 0xC0DE magic)
 * and XXBYTE_LLVMBC_MODE_GENERIC (any bitstream, e.g. clang's PCH, serialized
 * diagnostics or LLVM remarks: only BLOCKINFO and the names a BLOCKINFO
 * block gives with BLOCKNAME / SETRECORDNAME).
 *
 * Mnemonics and operand text (what xxasm reads back):
 *   enter_subblock BLOCK, WIDTH, WORDS     block name or number, the new
 *                                          abbreviation id width, the
 *                                          stored length in words
 *   end_block
 *   define_abbrev OP, OP, ...              lit(V), fixed(W), vbr(W), array,
 *                                          char6, blob: one per encoded
 *                                          operand (an array is followed by
 *                                          its element operand)
 *   record CODE, V, V, ...                 UNABBREV_RECORD: code name or
 *                                          number, then the operands
 *   record.N CODE, V, ...                  abbreviated record with id N: the
 *                                          code and the operand values in
 *                                          order, literals included; a char6
 *                                          array prints as one "string"; a
 *                                          blob as a string with \xNN, \\
 *                                          and \" escapes
 * Non-canonical encodings keep their exact form: a VBR written with more
 * chunks than needed prints as VALUE@CHUNKS (MODULE_BLOCK@2, 5@3), a hidden
 * VBR count as count@K (define_abbrev operand count, record operand count),
 * alen@K (array length) or blen@K (blob length); nonzero 32-bit alignment
 * padding as pad=0x.. after the entry (or bpad=0x.. / apad=0x.. for the
 * padding before / after a blob). A VBR whose high bits LLVM drops (a chunk
 * past bit 32 or 64) prints with a trailing '!' (5@13!): its exact bits are
 * not representable and the file listing writes such an entry as raw bits.
 *
 * Instruction fields: opcode = the abbreviation id; id = XXBYTE_LLVMBC_ID_*.
 * Operands:
 *   END_BLOCK        IMMEDIATE alignment padding (size = its width)
 *   ENTER_SUBBLOCK   INDEX _BLOCK block id, IMMEDIATE width, IMMEDIATE
 *                    words, IMMEDIATE alignment padding
 *   DEFINE_ABBREV    IMMEDIATE operand count (xxbyte_llvmbc_fields: the
 *                    operands)
 *   records          INDEX _RECORD code (extra = the block id; size 0 for a
 *                    literal code), IMMEDIATE operand count; abbreviated
 *                    records add IMMEDIATE abbreviation id and, for a blob,
 *                    DATA (value = bit address of the first blob byte, size
 *                    = blob length in bytes). The values: xxbyte_llvmbc_fields.
 * The resolver (xxbyte_format_ex) is called for the _BLOCK and _RECORD
 * operands, so BLOCKINFO names can be supplied (the walker's
 * xxbyte_llvmbc_walker_resolver does that: it gives a name only when the
 * name reads back as the same id, and the number otherwise).
 * Groups (IR mode, FUNCTION_BLOCK records): INST_RET RETURN|STOP, INST_BR
 * JUMP|STOP (one operand) or CONDITIONAL, INST_SWITCH SWITCH|STOP,
 * INST_INDIRECTBR JUMP|STOP, INST_CALL / INST_INVOKE / INST_CALLBR CALL,
 * INST_UNREACHABLE STOP, INST_RESUME THROW|STOP. Operands of IR records are
 * value / type / basic-block numbers, not addresses: there are no BRANCH
 * operands.
 */
#define XXBYTE_LLVMBC_MODE_IR 1u
#define XXBYTE_LLVMBC_MODE_GENERIC 2u
#define XXBYTE_LLVMBC_MODE_DEFAULT XXBYTE_LLVMBC_MODE_IR

#define XXBYTE_LLVMBC_ID_END_BLOCK 1u
#define XXBYTE_LLVMBC_ID_ENTER_SUBBLOCK 2u
#define XXBYTE_LLVMBC_ID_DEFINE_ABBREV 3u
#define XXBYTE_LLVMBC_ID_UNABBREV_RECORD 4u
#define XXBYTE_LLVMBC_ID_ABBREV_RECORD 5u

#define XXBYTE_LLVMBC_INDEX_BLOCK (XXBYTE_INDEX_FAMILY_FIRST + 0)
#define XXBYTE_LLVMBC_INDEX_RECORD (XXBYTE_INDEX_FAMILY_FIRST + 1)

/* An encoded field is not the shortest form (VBR chunks), or lost bits. */
#define XXBYTE_LLVMBC_OPERAND_FLAG_NONCANONICAL 0x1000u
#define XXBYTE_LLVMBC_OPERAND_FLAG_LOSSY 0x2000u

/* The block id of the top level (no block). */
#define XXBYTE_LLVMBC_NO_BLOCK 0xFFFFFFFFu
/* LLVM reads fixed and VBR fields of at most 32 bits per chunk. */
#define XXBYTE_LLVMBC_MAX_WIDTH 32u

/* Abbreviation operand encodings (the 3-bit codes; 0 is a literal). */
#define XXBYTE_LLVMBC_OP_LITERAL 0u
#define XXBYTE_LLVMBC_OP_FIXED 1u
#define XXBYTE_LLVMBC_OP_VBR 2u
#define XXBYTE_LLVMBC_OP_ARRAY 3u
#define XXBYTE_LLVMBC_OP_CHAR6 4u
#define XXBYTE_LLVMBC_OP_BLOB 5u

typedef struct xxbyte_llvmbc_abbrev_op {
    uint8_t kind;    /* XXBYTE_LLVMBC_OP_* */
    uint8_t chunks;  /* VBR chunks of the literal value / width as encoded */
    uint8_t lossy;   /* the literal / width lost high bits */
    uint8_t reserved;
    uint64_t value;  /* literal value, or the fixed / VBR width */
} xxbyte_llvmbc_abbrev_op;

typedef struct xxbyte_llvmbc_abbrev {
    uint32_t op_count;
    const xxbyte_llvmbc_abbrev_op *ops;
} xxbyte_llvmbc_abbrev;

typedef struct xxbyte_llvmbc_state {
    uint32_t abbrev_width;  /* abbreviation id width, 1..32 (2 at the top level) */
    uint32_t block_id;      /* XXBYTE_LLVMBC_NO_BLOCK at the top level */
    uint32_t abbrev_count;  /* abbreviations with ids 4 .. 3 + abbrev_count */
    const xxbyte_llvmbc_abbrev *const *abbrevs;
} xxbyte_llvmbc_state;

/* The bit length of a decoded entry. */
XXBYTE_API uint64_t xxbyte_llvmbc_entry_bits(const xxbyte_instruction *instruction);

/*
 * The fields of an entry in bit order: what each encoded field is, where it
 * is and what it holds. A DEFINE_ABBREV gives COUNT, then one ABBREV_OP per
 * operand (op = the operand); a record gives CODE, COUNT (unabbreviated
 * records only), then VALUE fields, ARRAY_LENGTH before an array's
 * elements, BLOB_LENGTH, PAD, BLOB and PAD for a blob; ENTER_SUBBLOCK and
 * END_BLOCK give no fields (their operands say everything).
 */
#define XXBYTE_LLVMBC_FIELD_CODE 1u
#define XXBYTE_LLVMBC_FIELD_COUNT 2u
#define XXBYTE_LLVMBC_FIELD_VALUE 3u
#define XXBYTE_LLVMBC_FIELD_ARRAY_LENGTH 4u
#define XXBYTE_LLVMBC_FIELD_BLOB_LENGTH 5u
#define XXBYTE_LLVMBC_FIELD_BLOB 6u /* value = byte count; bit = first byte */
#define XXBYTE_LLVMBC_FIELD_PAD 7u  /* value = the padding bits */
#define XXBYTE_LLVMBC_FIELD_ABBREV_OP 8u

typedef struct xxbyte_llvmbc_field {
    uint8_t role;     /* XXBYTE_LLVMBC_FIELD_* */
    uint8_t kind;     /* encoding: XXBYTE_LLVMBC_OP_*; VBR for unabbreviated records */
    uint8_t flags;    /* 1 = array element, 2 = non-canonical, 4 = lossy */
    uint8_t chunks;   /* VBR chunks (0 for other encodings) */
    uint32_t bits;    /* encoded width in bits */
    uint64_t bit;     /* bit address of the field */
    uint64_t value;   /* the value (char6: the character); for ABBREV_OP the
                         literal value or the width */
    uint32_t width;   /* VBR chunk width / fixed width (0 for literals) */
    uint32_t op;      /* ABBREV_OP: XXBYTE_LLVMBC_OP_* of the operand */
} xxbyte_llvmbc_field;

#define XXBYTE_LLVMBC_FIELD_FLAG_ELEMENT 1u
#define XXBYTE_LLVMBC_FIELD_FLAG_NONCANONICAL 2u
#define XXBYTE_LLVMBC_FIELD_FLAG_LOSSY 4u

/*
 * Fields first .. first + capacity - 1 of a decoded entry into fields;
 * *total receives the number of fields. fields may be NULL when capacity is
 * 0. Returns XXBYTE_STATUS_OK or XXBYTE_STATUS_INVALID_ARGUMENT.
 */
XXBYTE_API xxbyte_status xxbyte_llvmbc_fields(const xxbyte_instruction *instruction, size_t first, xxbyte_llvmbc_field *fields, size_t capacity, size_t *total);

/* Built-in names (NULL when there is none): mode IR has the LLVM IR names,
 * every mode the BLOCKINFO block's. */
XXBYTE_API const char *xxbyte_llvmbc_block_name(uint32_t mode, uint32_t block_id);
XXBYTE_API const char *xxbyte_llvmbc_record_name(uint32_t mode, uint32_t block_id, uint64_t code);
/* Reverse lookups; return 0 when the name is unknown. Case-sensitive. */
XXBYTE_API int xxbyte_llvmbc_block_from_name(uint32_t mode, const char *name, uint32_t *block_id);
XXBYTE_API int xxbyte_llvmbc_record_from_name(uint32_t mode, uint32_t block_id, const char *name, uint64_t *code);

/* Mode names "ir" and "generic". */
XXBYTE_API const char *xxbyte_llvmbc_mode_name(uint32_t mode);
XXBYTE_API xxbyte_status xxbyte_llvmbc_mode_from_name(const char *name, uint32_t *mode);

/*
 * The stream walker: decodes a bitstream entry by entry and keeps the block
 * stack, the abbreviations and the BLOCKINFO contents (abbreviations and
 * names) the way LLVM's reader does: a block inherits the BLOCKINFO
 * abbreviations of its id when it is entered, and each BLOCKINFO block
 * builds a new set that replaces the previous one when it ends. stream[0..size) is the whole bitstream
 * starting with the magic, which the walker skips (bit 32 is the first
 * entry). Errors stop the walk: xxbyte_llvmbc_walker_next then keeps
 * returning the error.
 */
typedef struct xxbyte_llvmbc_walker xxbyte_llvmbc_walker;

XXBYTE_API xxbyte_status xxbyte_llvmbc_walker_create(uint32_t mode, const uint8_t *stream, size_t size, xxbyte_llvmbc_walker **walker);
XXBYTE_API void xxbyte_llvmbc_walker_free(xxbyte_llvmbc_walker *walker);
/*
 * Decodes the next entry and applies it. Returns XXBYTE_STATUS_OK,
 * XXBYTE_STATUS_END_OF_INPUT at the end of the stream (fewer than 32 bits
 * left at the top level, as LLVM stops there), or the decode error; an
 * END_BLOCK at the top level and a malformed BLOCKINFO block are
 * XXBYTE_STATUS_INVALID_INSTRUCTION. The instruction stays valid until the
 * next call (the abbreviations it uses until its block ends).
 */
XXBYTE_API xxbyte_status xxbyte_llvmbc_walker_next(xxbyte_llvmbc_walker *walker, xxbyte_instruction *instruction);
/* Bit position of the next entry, block depth, and the current state. */
XXBYTE_API uint64_t xxbyte_llvmbc_walker_bit(const xxbyte_llvmbc_walker *walker);
XXBYTE_API uint32_t xxbyte_llvmbc_walker_depth(const xxbyte_llvmbc_walker *walker);
XXBYTE_API const xxbyte_llvmbc_state *xxbyte_llvmbc_walker_state(const xxbyte_llvmbc_walker *walker);
/* Names as LLVM's tools show them: the BLOCKINFO names first, then the
 * built-in ones of the mode; NULL when there is none. */
XXBYTE_API const char *xxbyte_llvmbc_walker_block_name(const xxbyte_llvmbc_walker *walker, uint32_t block_id);
XXBYTE_API const char *xxbyte_llvmbc_walker_record_name(const xxbyte_llvmbc_walker *walker, uint32_t block_id, uint64_t code);
/* An xxbyte_resolver (context = the walker) that prints those names. */
XXBYTE_API size_t xxbyte_llvmbc_walker_resolver(void *walker, const xxbyte_instruction *instruction, uint32_t operand_index, char *buffer, size_t buffer_size);

/*
 * Container listing. xxbyte_disasm_file(XXBYTE_FAMILY_LLVMBC, ...) lists a
 * bitcode file: a Darwin wrapper header (magic 0x0B17C0DE) if there is one,
 * the magic, every entry indented by block depth with BLOCKINFO names, and
 * any bytes outside the stream. The listing is xxasm source for the llvmbc
 * processors: assembling it gives the file back bit for bit. Each line ends
 * with the entry's bit address as "; BYTE.BIT" (hex byte offset from the
 * start of the stream, then the bit) unless XXBYTE_LISTING_NO_ADDRESS is
 * set. Where an entry does not decode, a comment gives the error and the
 * rest of the stream is listed as raw_bits / raw_bytes lines. With
 * XXBYTE_MODE_AUTO the mode follows the magic: IR for 'BC' 0xC0DE (or a
 * wrapper), GENERIC for clang's 'CPCH', 'DIAG', 'RMRK' and the other
 * known bitstream magics; other data is XXBYTE_STATUS_INVALID_INSTRUCTION
 * unless a mode is given.
 */

#ifdef __cplusplus
}
#endif

#endif
