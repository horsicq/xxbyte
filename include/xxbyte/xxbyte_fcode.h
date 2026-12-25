/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_FCODE_H
#define XXBYTE_XXBYTE_FCODE_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_FCODE
#error "the Open Firmware FCode decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Open Firmware FCode: the tokenized Forth of IEEE Std 1275-1994 (plug-in
 * device drivers in expansion ROMs). One decoded instruction is one FCode
 * token with its inline operands.
 *
 * An FCode number is 0x000 .. 0xFFF. The byte 0x00 is end0, the bytes
 * 0x10 .. 0xFF are the one-byte tokens 0x010 .. 0x0FF, and a byte
 * 0x01 .. 0x0F is the high part of a two-byte token 0x100 .. 0xFFF.
 * 0x000 .. 0x2FF are the standard's, 0x300 .. 0x5FF reserved, 0x600 ..
 * 0x7FF vendor-unique and 0x800 .. 0xFFF program-defined (new-token,
 * named-token, external-token).
 *
 * The FCode number that follows b('), b(to), new-token, named-token and
 * external-token is itself in token encoding (one byte, or two when the
 * first is 0x01 .. 0x0F). For the numbers 0x100 .. 0xFFF, which is what
 * tokenizers write after the three defining tokens, that is the same as a
 * 16-bit big-endian number.
 *
 * Modes: the width of the branch offsets, which is a state of the FCode
 * evaluator and not part of a token:
 *   XXBYTE_FCODE_MODE_OFFSET16  16-bit offsets: after start0, start1,
 *                               start2, start4 or offset16 (default)
 *   XXBYTE_FCODE_MODE_OFFSET8   8-bit offsets: after version1, until
 *                               offset16
 * A caller that walks a program switches the mode after those tokens (see
 * xxbyte_fcode_next_mode); the file listing does.
 *
 * Mnemonics: the standard's FCode names ("dup", "b(lit)", "b?branch",
 * "my-space", ...), with the obsolete ones under their old names, and
 * "token" with the FCode number as its operand for a number without a
 * standard name (reserved, vendor-unique and program-defined numbers).
 * Every byte sequence decodes; a token whose second byte or operand runs
 * past the end is XXBYTE_STATUS_TRUNCATED.
 *
 * Text and operands:
 *   b(lit) 0x12345678                IMMEDIATE, 4 bytes, big-endian
 *   b(') 0x047    b(to) 0x805        INDEX (XXBYTE_FCODE_INDEX_TOKEN): an
 *                                    FCode number in token encoding (size 1
 *                                    or 2)
 *   b(") "text"                      BYTES: a length byte and the
 *                                    characters (value = offset of the
 *                                    characters, size = their count)
 *   bbranch 0x1c   b?branch 0x1c     BRANCH: the absolute target, the
 *   b(loop) b(+loop) b(do) b(?do)    address of the offset field plus the
 *   b(of) b(endof)                   signed offset (size 1 or 2, extra =
 *                                    the raw offset field)
 *   new-token 0x802                  INDEX: the new FCode number, in
 *   named-token "foo", 0x800         token encoding; named-token and
 *   external-token "bar", 0x801      external-token: BYTES (the name) first
 *   start1 0x08, 0x286c, 0x0000008f  IMMEDIATE format (1 byte), checksum
 *   start0 start2 start4 version1    (2) and length (4)
 *   token 0x800                      INDEX: the token's own number
 *                                    (IMPLICIT, size 1 or 2)
 * A string prints between double quotes; '"' and '\' as \" and \\, and
 * bytes outside 0x20 .. 0x7E as \xNN. Numbers are hexadecimal. The resolver
 * is called for the INDEX and BRANCH operands.
 *
 * Groups: bbranch and b(endof) are JUMP, b(leave) JUMP (no target);
 * b?branch, b(loop), b(+loop), b(?do) and b(of) CONDITIONAL; execute,
 * $call-method, call-package, $call-parent, catch, evaluate, byte-load and
 * every program-defined token (0x800 .. 0xFFF) CALL; exit and b(;) RETURN;
 * throw, abort and ferror THROW; end0 and end1 STOP. b(do) carries the
 * offset to the end of its loop and has no group.
 */
#define XXBYTE_FCODE_MODE_OFFSET16 0u
#define XXBYTE_FCODE_MODE_OFFSET8 1u
#define XXBYTE_FCODE_MODE_DEFAULT XXBYTE_FCODE_MODE_OFFSET16

/* xxbyte_index_kind of an FCode number operand. */
#define XXBYTE_FCODE_INDEX_TOKEN XXBYTE_INDEX_FAMILY_FIRST

#define XXBYTE_FCODE_END0 0x000u
#define XXBYTE_FCODE_B_LIT 0x010u
#define XXBYTE_FCODE_B_TICK 0x011u
#define XXBYTE_FCODE_B_QUOTE 0x012u
#define XXBYTE_FCODE_BBRANCH 0x013u
#define XXBYTE_FCODE_BQBRANCH 0x014u
#define XXBYTE_FCODE_B_LOOP 0x015u
#define XXBYTE_FCODE_B_PLUS_LOOP 0x016u
#define XXBYTE_FCODE_B_DO 0x017u
#define XXBYTE_FCODE_B_QDO 0x018u
#define XXBYTE_FCODE_B_OF 0x01Cu
#define XXBYTE_FCODE_B_MARK 0x0B1u
#define XXBYTE_FCODE_B_RESOLVE 0x0B2u
#define XXBYTE_FCODE_NEW_TOKEN 0x0B5u
#define XXBYTE_FCODE_NAMED_TOKEN 0x0B6u
#define XXBYTE_FCODE_B_COLON 0x0B7u
#define XXBYTE_FCODE_B_SEMICOLON 0x0C2u
#define XXBYTE_FCODE_B_TO 0x0C3u
#define XXBYTE_FCODE_B_ENDOF 0x0C6u
#define XXBYTE_FCODE_EXTERNAL_TOKEN 0x0CAu
#define XXBYTE_FCODE_OFFSET16 0x0CCu
#define XXBYTE_FCODE_START0 0x0F0u
#define XXBYTE_FCODE_START1 0x0F1u
#define XXBYTE_FCODE_START2 0x0F2u
#define XXBYTE_FCODE_START4 0x0F3u
#define XXBYTE_FCODE_FERROR 0x0FCu
#define XXBYTE_FCODE_VERSION1 0x0FDu
#define XXBYTE_FCODE_END1 0x0FFu
#define XXBYTE_FCODE_FIRST_PROGRAM_DEFINED 0x800u
#define XXBYTE_FCODE_LAST 0xFFFu

/* Inline operands of a token (xxbyte_fcode_token_operands). */
typedef enum xxbyte_fcode_operands {
    XXBYTE_FCODE_OPERANDS_NONE = 0,
    XXBYTE_FCODE_OPERANDS_LITERAL,     /* b(lit): 4 bytes */
    XXBYTE_FCODE_OPERANDS_TOKEN,       /* b('), b(to): a token */
    XXBYTE_FCODE_OPERANDS_STRING,      /* b("): length byte, characters */
    XXBYTE_FCODE_OPERANDS_OFFSET,      /* the branches: 8- or 16-bit offset */
    XXBYTE_FCODE_OPERANDS_NEW_TOKEN,   /* new-token: an FCode number (a token) */
    XXBYTE_FCODE_OPERANDS_NAMED_TOKEN, /* named-token, external-token: string, FCode number (a token) */
    XXBYTE_FCODE_OPERANDS_HEADER       /* start0/1/2/4, version1: format, checksum, length */
} xxbyte_fcode_operands;

/* Token properties (xxbyte_fcode_token_flags). */
#define XXBYTE_FCODE_TOKF_NAMED 0x0001u    /* has a standard name */
#define XXBYTE_FCODE_TOKF_OBSOLETE 0x0002u /* obsolete in IEEE 1275-1994 */
#define XXBYTE_FCODE_TOKF_64BIT 0x0004u    /* 64-bit extension (Open Firmware 64-bit recommended practice) */
#define XXBYTE_FCODE_TOKF_RESERVED 0x0008u /* 0x000 .. 0x5FF without a standard name */
#define XXBYTE_FCODE_TOKF_VENDOR 0x0010u   /* 0x600 .. 0x7FF */
#define XXBYTE_FCODE_TOKF_PROGRAM 0x0020u  /* 0x800 .. 0xFFF */
#define XXBYTE_FCODE_TOKF_UNENCODABLE 0x0040u /* 0x001 .. 0x00F: a byte 0x01 .. 0x0F is a prefix, 0x00 0xNN is end0 */
#define XXBYTE_FCODE_TOKF_PRACTICE 0x0080u /* push-package, pop-package, interpose (Interposition recommended practice) */

/* The standard name of an FCode number, or NULL when it has none. */
XXBYTE_API const char *xxbyte_fcode_token_name(uint32_t fcode);
/* The FCode number of a standard name, case-insensitive; also takes
 * "memory-test-issue" (as fcode-utils names 0x122, memory-test-suite).
 * Returns 0 when the name is unknown. */
XXBYTE_API int xxbyte_fcode_token_from_name(const char *name, uint32_t *fcode);
XXBYTE_API uint32_t xxbyte_fcode_token_flags(uint32_t fcode);
XXBYTE_API xxbyte_fcode_operands xxbyte_fcode_token_operands(uint32_t fcode);
/* Number of FCode numbers with a standard name, and the index-th of them in
 * ascending order (XXBYTE_FCODE_LAST + 1 when index is out of range). */
XXBYTE_API uint32_t xxbyte_fcode_token_count(void);
XXBYTE_API uint32_t xxbyte_fcode_token_at(uint32_t index);

/* The FCode number of a decoded instruction (id - 1). */
#define XXBYTE_FCODE_NUMBER(instruction) ((instruction)->id - 1u)

/* The mode that follows a token decoded in mode: OFFSET16 after start0,
 * start1, start2, start4 and offset16, OFFSET8 after version1, else mode. */
XXBYTE_API uint32_t xxbyte_fcode_next_mode(uint32_t mode, uint32_t fcode);

/* Mode names "offset16" and "offset8" (from_name also takes "16" and "8"). */
XXBYTE_API const char *xxbyte_fcode_mode_name(uint32_t mode);
XXBYTE_API xxbyte_status xxbyte_fcode_mode_from_name(const char *name, uint32_t *mode);

/*
 * The 8-byte FCode program header: the start token (start0, start1,
 * start2, start4 or version1), the format byte (0x08 for IEEE 1275), the
 * 16-bit checksum and the 32-bit length of the program, header included;
 * all big-endian. The checksum is the 16-bit sum of the bytes after the
 * header, up to the length.
 */
typedef struct xxbyte_fcode_header {
    uint32_t start;             /* the start token: 0xF0 .. 0xF3 or 0xFD */
    uint32_t format;
    uint32_t checksum;          /* as stored */
    uint32_t length;            /* as stored */
    uint32_t body_size;         /* bytes after the header that are present and within length */
    uint32_t computed_checksum; /* over those bytes */
    int length_ok;              /* length >= 8 and the whole program is present */
    int checksum_ok;            /* length_ok and the checksums agree */
} xxbyte_fcode_header;

/* Reads the header at data[0]. INVALID_INSTRUCTION when data[0] is not a
 * start token, TRUNCATED when fewer than 8 bytes are present. */
XXBYTE_API xxbyte_status xxbyte_fcode_read_header(const uint8_t *data, size_t size, xxbyte_fcode_header *header);
/* The 16-bit sum of size bytes. */
XXBYTE_API uint32_t xxbyte_fcode_checksum(const uint8_t *data, size_t size);

/*
 * One image of a PCI expansion ROM (PCI Local Bus Specification, and the
 * PCI Bus Binding to IEEE 1275): the ROM header (0x55 0xAA, the pointer to
 * the PCI Data Structure at 0x18) and the PCI Data Structure ("PCIR"). In
 * an Open Firmware image (code type 1) the 16-bit little-endian field at
 * offset 2 of the ROM header points to the FCode program.
 */
#define XXBYTE_FCODE_PCI_CODE_X86 0u
#define XXBYTE_FCODE_PCI_CODE_OPEN_FIRMWARE 1u
#define XXBYTE_FCODE_PCI_CODE_HPPA 2u
#define XXBYTE_FCODE_PCI_CODE_EFI 3u

typedef struct xxbyte_fcode_pci_image {
    uint64_t offset;         /* of the ROM header in the file */
    uint32_t pcir_offset;    /* from the ROM header */
    uint32_t vendor_id, device_id;
    uint32_t vpd_offset;     /* PCIR + 8: vital product data / device list pointer */
    uint32_t pcir_length;
    uint32_t pcir_revision;
    uint32_t class_code;     /* 24 bits: base class, sub-class, interface */
    uint64_t image_size;     /* the image length field * 512 */
    uint32_t code_revision;
    uint32_t code_type;
    uint32_t indicator;
    int last;                /* indicator bit 7 */
    uint32_t fcode_offset;   /* code type 1: from the ROM header; else 0 */
} xxbyte_fcode_pci_image;

/*
 * Reads the image whose ROM header is at data[offset]. INVALID_INSTRUCTION
 * without the 0x55 0xAA signature or without "PCIR" at the pointer,
 * TRUNCATED when the ROM header or the PCI Data Structure runs past size.
 * The next image is at offset + image_size unless last is set or image_size
 * is 0.
 */
XXBYTE_API xxbyte_status xxbyte_fcode_pci_image_at(const uint8_t *data, size_t size, uint64_t offset, xxbyte_fcode_pci_image *image);
/* "x86", "Open Firmware", "HP PA-RISC", "EFI" or "unknown". */
XXBYTE_API const char *xxbyte_fcode_pci_code_type_name(uint32_t code_type);

/*
 * Container listing (xxbyte_disasm_file, "xxbyte_cli -f fcode -F"): a raw
 * FCode file (one or more programs, each with its header), a headerless
 * fragment, or a PCI expansion ROM with one or more images:
 *
 *     ; PCI expansion ROM image 0 at 0x00000000: PCIR at 0x001c, vendor 0x1234, device 0x5678, class 0x020000, ...
 *     ; FCode program at 0x00000034: start1, format 0x08, length 143, checksum 0x286c (ok)
 *     00000034  F1 08 28 6C 00 00 00 8F  start1 0x08, 0x286c, 0x0000008f
 *     0000003C  B6 03 66 6F 6F 08 00     named-token "foo", 0x800
 *     00000043  B7                       b(:)
 *     00000044  47                       dup
 *     ...
 *     00000051  08 00                    token 0x800 ; foo
 *
 * The listing follows the offset width (version1, start0/1/2/4, offset16)
 * and names the program-defined tokens it has seen defined, in a comment. A
 * program with a header ends at its first end0 or end1 (or at its length);
 * bytes of the program after that and a truncated last token are listed as
 * "db" lines. A fragment (no start token at the first byte) is decoded to
 * its end in the given mode; XXBYTE_MODE_AUTO is the default mode. The
 * start tokens and offset16 set the offset width whatever mode is given.
 * In a ROM, images of other code types are described and skipped.
 * A file that starts with 0x55 0xAA but has no PCI Data Structure is
 * XXBYTE_STATUS_INVALID_INSTRUCTION.
 */

#ifdef __cplusplus
}
#endif

#endif
