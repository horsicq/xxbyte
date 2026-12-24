/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_ZMACHINE_H
#define XXBYTE_XXBYTE_ZMACHINE_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_ZMACHINE
#error "the Z-machine decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Z-machine code (Infocom and Inform story files, versions 1-8), after the
 * Z-Machine Standards Document 1.1. One instruction per decode: the opcode
 * byte(s), the operand types byte(s), the operands, the store byte, the
 * branch byte(s) and, for print and print_ret, the inline Z-encoded text.
 *
 * Mode: the story file version, 1-8 (XXBYTE_ZMACHINE_MODE_DEFAULT = 5).
 * The version decides which opcodes exist and what some of them are (0OP:9
 * pop / catch, 1OP:15 not / call_1n, VAR:0 call / call_vs, VAR:4 sread /
 * aread, VAR:9 pull without / with a store in version 6, the 0OP save and
 * restore with a branch (1-3) or a store (4); 0xBE is the extended form
 * from version 5 on). Opcodes outside their version are invalid.
 *
 * Forms: long (0x00-0x7F, 2OP), short (0x80-0xBF: 1OP or 0OP), variable
 * (0xC0-0xDF 2OP, 0xE0-0xFF VAR, then one types byte, two for call_vs2 and
 * call_vn2), extended (0xBE, the EXT opcode number, a types byte). A types
 * byte with a given operand after an omitted one is invalid (standard
 * 4.4.3), as are 2OP:0, 2OP:29-31, the unused EXT numbers and 0xBE before
 * version 5.
 *
 * Operands (operands[], in this order):
 *   small constant     IMMEDIATE, size 1, value 0-255
 *   large constant     IMMEDIATE, size 2, value 0-65535 (raw)
 *   variable           REGISTER, size 1, value 0 (stack), 1-15 (locals),
 *                      16-255 (globals)
 *   variable reference the first operand of inc, dec, inc_chk, dec_chk,
 *                      store, load and pull (not in version 6) also has
 *                      XXBYTE_ZMACHINE_OPERAND_FLAG_VARREF: a constant
 *                      names the variable, a variable operand holds its
 *                      number
 *   jump               the operand of jump: a constant is the offset, and
 *                      the operand is BRANCH with the absolute target
 *                      (size 2 or 1); a variable operand stays REGISTER
 *   store              REGISTER with XXBYTE_ZMACHINE_OPERAND_FLAG_STORE;
 *                      call_vs2 with all 8 operands has no room for it:
 *                      xxbyte_zmachine_store_variable reads it always
 *   branch             BRANCH, absolute target, size 1 or 2; or, for the
 *                      offsets 0 and 1, IMMEDIATE 0 (rfalse) / 1 (rtrue)
 *                      with XXBYTE_ZMACHINE_OPERAND_FLAG_RETURN; both with
 *                      XXBYTE_ZMACHINE_OPERAND_FLAG_BRANCH_FALSE when the
 *                      branch is taken on a false condition
 * The routine operand of the calls and the operand of print_paddr are
 * packed addresses (their meaning depends on the version and, in versions
 * 6 and 7, on the header offsets); they stay IMMEDIATE.
 *
 * print and print_ret: table_offset is the offset of the text from the
 * opcode byte, table_count the number of 16-bit words (the last one has
 * bit 15 set).
 *
 * Text (xxbyte_format; xxasm accepts the same):
 *   add g10, 5 -> sp            variables sp, local0-local14, g00-gef
 *   je local0, 300, -1 ?0x4A2   branch on true to 0x4A2
 *   jz sp ?~rtrue               branch on false: return true
 *   inc local3 / inc [sp]       variable reference: constant / variable
 *   jump 0x512                  absolute target
 *   call_vs 0x1A2, 3 -> local1  routine operand in hexadecimal
 *   print "Hello,\n\"x\"\\"     text: \n (ZSCII 13), \" \\, \{N} ZSCII N
 *   print [0x11AA, 0x94A5]      text that the default encoding (below)
 *                               would not reproduce: the words
 * Large constants print signed (65535 as -1). Encodings that a canonical
 * assembler would not choose carry a marker:
 *   5:2       a large constant 0-255 (also local0:2 as a reference)
 *   ?L:2      a two-byte branch whose offset fits one byte
 *   0x40:1    jump with a one-byte (small constant) offset
 *   je.v      a 2OP in variable form with two small/variable operands
 * The default text encoding writes each character as alphabet A0, a shift
 * to A1 or A2, or the 10-bit ZSCII escape, in that order of preference,
 * with the standard alphabets of the version (versions 1-2: temporary
 * shifts 2 and 3; version 1: newline is Z-character 1), no abbreviations,
 * padded with 5.
 *
 * Groups: calls CALL; jump JUMP | STOP; branching opcodes CONDITIONAL;
 * rtrue, rfalse, ret, ret_popped, print_ret, throw RETURN | STOP; quit and
 * restart STOP.
 */
#define XXBYTE_ZMACHINE_MODE_DEFAULT 5u
#define XXBYTE_ZMACHINE_VERSION_MIN 1u
#define XXBYTE_ZMACHINE_VERSION_MAX 8u

#define XXBYTE_ZMACHINE_OPERAND_FLAG_VARREF 0x1000u
#define XXBYTE_ZMACHINE_OPERAND_FLAG_STORE 0x2000u
#define XXBYTE_ZMACHINE_OPERAND_FLAG_BRANCH_FALSE 0x4000u
#define XXBYTE_ZMACHINE_OPERAND_FLAG_RETURN 0x8000u

/* Opcode classes */
enum {
    XXBYTE_ZMACHINE_CLASS_2OP = 0,
    XXBYTE_ZMACHINE_CLASS_1OP,
    XXBYTE_ZMACHINE_CLASS_0OP,
    XXBYTE_ZMACHINE_CLASS_VAR,
    XXBYTE_ZMACHINE_CLASS_EXT
};

/* Instruction forms */
enum {
    XXBYTE_ZMACHINE_FORM_LONG = 0,
    XXBYTE_ZMACHINE_FORM_SHORT,
    XXBYTE_ZMACHINE_FORM_VARIABLE,
    XXBYTE_ZMACHINE_FORM_EXTENDED
};

/* Operand roles (xxbyte_zmachine_opcode_info.role) */
enum {
    XXBYTE_ZMACHINE_ROLE_NONE = 0,
    XXBYTE_ZMACHINE_ROLE_CALL,    /* operand 0 is a packed routine address */
    XXBYTE_ZMACHINE_ROLE_PSTRING, /* operand 0 is a packed string address */
    XXBYTE_ZMACHINE_ROLE_JUMP     /* jump: operand 0 is the offset */
};

typedef struct xxbyte_zmachine_opcode_info {
    const char *mnemonic;
    uint32_t id;       /* the instruction id */
    uint32_t group;
    uint8_t op_class;  /* XXBYTE_ZMACHINE_CLASS_* */
    uint8_t number;    /* opcode number in its class */
    uint8_t store;     /* a store byte follows the operands */
    uint8_t branch;    /* branch data follows */
    uint8_t text;      /* inline text follows */
    uint8_t varref;    /* operand 0 is a variable reference */
    uint8_t role;      /* XXBYTE_ZMACHINE_ROLE_* */
    uint8_t max_operands; /* 8 for call_vs2 and call_vn2, else 4 (2 for long, 1 or 0 for short) */
} xxbyte_zmachine_opcode_info;

/* The instruction of op_class/number in mode; UNSUPPORTED_MODE or
 * INVALID_INSTRUCTION when there is none. */
XXBYTE_API xxbyte_status xxbyte_zmachine_opcode_info_get(uint32_t mode, uint32_t op_class, uint32_t number, xxbyte_zmachine_opcode_info *info);
/* The instruction of a mnemonic in mode (case-insensitive). */
XXBYTE_API xxbyte_status xxbyte_zmachine_find_opcode(uint32_t mode, const char *mnemonic, xxbyte_zmachine_opcode_info *info);
/* The form of a decoded instruction (XXBYTE_ZMACHINE_FORM_*), or -1. */
XXBYTE_API int xxbyte_zmachine_form(const xxbyte_instruction *instruction);
/* The store variable of a decoded store instruction. */
XXBYTE_API xxbyte_status xxbyte_zmachine_store_variable(const xxbyte_instruction *instruction, uint32_t *variable);
/* The info of a decoded instruction. */
XXBYTE_API xxbyte_status xxbyte_zmachine_instruction_info(const xxbyte_instruction *instruction, xxbyte_zmachine_opcode_info *info);

/*
 * Z-encoded text. xxbyte_zmachine_encode_text writes the default encoding
 * (above) of count ZSCII codes (0-1023) for the version in mode into
 * words[0..capacity): *word_count receives the number of words needed
 * (at least 1; the last has bit 15 set). OUT_OF_MEMORY when capacity is
 * too small (*word_count is still set).
 */
XXBYTE_API xxbyte_status xxbyte_zmachine_encode_text(uint32_t mode, const uint16_t *zscii, size_t count, uint16_t *words, size_t capacity, size_t *word_count);

/*
 * Story files (.z1-.z8, and the ZCOD chunk of a Blorb .zblorb).
 * xxbyte_zmachine_parse_header checks the 64-byte header: version 1-8 and
 * the memory map (dynamic memory below the static base, high memory and
 * the initial PC inside the file). TRUNCATED when data is shorter than 64
 * bytes, UNSUPPORTED_FORMAT for other versions, INVALID_INSTRUCTION for an
 * inconsistent map.
 */
typedef struct xxbyte_zmachine_header {
    uint32_t version;
    uint32_t flags1, flags2;
    uint32_t release;
    uint8_t serial[6];
    uint32_t high_memory, initial_pc, dictionary, object_table, globals, static_memory, abbreviations;
    uint32_t file_length; /* bytes (the header field times 2, 4 or 8); 0 when unset */
    uint32_t checksum;
    uint32_t routines_offset, strings_offset; /* versions 6, 7 (bytes / 8) */
    uint32_t alphabet_table, terminating_table, header_extension, unicode_table; /* versions 5+ */
    uint32_t inform_version; /* the Inform version at 0x3C ("6.31" -> 631), 0 if none */
} xxbyte_zmachine_header;

XXBYTE_API xxbyte_status xxbyte_zmachine_parse_header(const uint8_t *data, size_t size, xxbyte_zmachine_header *header);
/* The byte address of a packed routine (or, with string nonzero, string)
 * address under header. */
XXBYTE_API uint32_t xxbyte_zmachine_unpack(const xxbyte_zmachine_header *header, uint32_t packed, int string);

/*
 * Decodes the Z-encoded text at byte address of the story data (with its
 * abbreviations, the version 5+ alphabet table and the Unicode translation
 * table) as UTF-8 into out: newlines as "\n". *end receives the address
 * after the text. INVALID_INSTRUCTION for nested abbreviations;
 * TRUNCATED when the text runs past the data.
 */
XXBYTE_API xxbyte_status xxbyte_zmachine_decode_text(const uint8_t *data, size_t size, const xxbyte_zmachine_header *header, uint32_t address, char *out,
                                                     size_t out_size, uint32_t *end);

/*
 * Container listing. xxbyte_disasm_file(XXBYTE_FAMILY_ZMACHINE, ...) lists a
 * story file or the ZCOD chunk of a Blorb file (IFRS form): the header, the
 * routines found from the initial PC, from constant call operands and by
 * scanning high memory at the routine alignment of the version, each with
 * its locals and decoded instructions; text instructions and print_paddr
 * get the text the story decodes to (with its abbreviations, alphabet and
 * Unicode tables) as a comment, constant calls the routine address.
 * XXBYTE_MODE_AUTO takes the version from the header; an explicit
 * mode overrides it.
 */

#ifdef __cplusplus
}
#endif

#endif
