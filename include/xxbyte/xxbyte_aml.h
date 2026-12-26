/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_AML_H
#define XXBYTE_XXBYTE_AML_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_AML
#error "the ACPI Machine Language decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * ACPI Machine Language (AML): the byte code of the DSDT, SSDT, PSDT and
 * OSDT tables, after the ACPI 6.5 specification (chapter 20 for the
 * grammar, chapter 5 for the table header).
 *
 * AML is a prefix notation: an opcode is followed by its operands, which
 * are opcodes themselves. One decoded instruction is one opcode with the
 * fields that are not terms: its PkgLength, the NameString it declares, and
 * its byte, word, dword, qword and string data. The terms an opcode takes
 * (TermArg, SuperName, Target, and the lists that run to the end of a
 * package) are the instructions that follow it:
 *
 *     Method 0xB, M2, 0x02        14 0B 4D 32 5F 5F 02
 *     Return                      A4
 *     Add                         72
 *     Arg0                        68
 *     Arg1                        69
 *     NullName                    00
 *
 * There is one mode, XXBYTE_AML_MODE_DEFAULT.
 *
 * Mnemonics are the ASL operator names (Store, Add, If, Method,
 * OperationRegion, CreateDWordField, ...), with these exceptions: integer
 * and string constants are Byte, Word, DWord, QWord and String; the
 * processor declaration (0x5B 0x83) is ProcessorOp; the pairs 0x92 0x93,
 * 0x92 0x94 and 0x92 0x95 are one instruction each, LNotEqual, LLessEqual
 * and LGreaterEqual (the same bytes as LNot followed by LEqual, LGreater or
 * LLess); 0x5B 0x2A is Unload (reserved since ACPI 6.4).
 *
 * Some bytes are not opcodes and can only be told apart by where they
 * stand. These are pseudo-instructions, decoded with a context
 * (xxbyte_decode_ex and xxbyte_aml_context) or by xxbyte_aml_walk, which
 * keeps track of the grammar:
 *
 *     Ref NAME             a NameString used as a term (also what a name
 *                          decodes to without a context)
 *     Call NAME, N         the same bytes, where NAME is known to be a
 *                          method that takes N arguments (the next N terms)
 *     NullName             the null name 0x00 as a Target (no target); the
 *                          same byte is Zero where a term is expected
 *     DefName NAME         the name declared by CreateField and the
 *                          Create...Field opcodes, which follows their terms
 *     MatchOp MEQ          a Match operator byte (MTR MEQ MLE MLT MGE MGT,
 *                          or 0xNN)
 *     FieldFlags 0x01      the flags byte of BankField, after its bank value
 *     Timeout 0xFFFF       the timeout word of Acquire, after its mutex
 *     ByteList 0102ff      raw data: a Buffer's initializer
 *     NamedField NAME, N   the elements of a Field, IndexField or
 *     ReservedField N      BankField list; N is a bit count, encoded as a
 *     AccessField T, A     PkgLength; ConnectField is the byte 0x02 and is
 *     ExtAccessField T, A, L   followed by a Ref or a Buffer
 *     ConnectField
 *
 * Text. Operands are separated by ", ":
 *   PkgLength   0x1F; with ":N" when it is encoded in more bytes than
 *               needed (N = 1..4 bytes), and ":N:R" when the reserved bits
 *               4-5 of a multi-byte lead byte are R (1..3).
 *   NameString  \ or ^... prefixes and the name segments joined by ".",
 *               without their trailing underscores: \_SB.PCI0, ^^FOO, M2,
 *               "\" alone for the root, "null" for the null name. One
 *               segment is encoded bare, two with DualNamePrefix and more
 *               with MultiNamePrefix; a MultiNamePrefix that holds 0, 1 or
 *               2 segments is written <0>, <1>AAAA, <2>AAAA.BBBB after the
 *               prefixes.
 *   integers    hexadecimal in the width of the field: 0x0A, 0x1000,
 *               0x12345678.
 *   strings     in double quotes, with \" \\ and \xNN (bytes below 0x20
 *               and above 0x7E).
 *   ByteList    lowercase hexadecimal digits.
 *
 * Operands:
 *   PkgLength       IMMEDIATE, XXBYTE_AML_OPERAND_PKGLENGTH set, size =
 *                   encoded bytes, extra = the reserved bits; an opcode
 *                   with a PkgLength also has, last, an IMPLICIT BRANCH
 *                   operand: the address after its package
 *   NameString      BYTES, kind XXBYTE_AML_BYTES_NAME (value = offset in
 *                   the instruction, size = encoded bytes; see
 *                   xxbyte_aml_format_name)
 *   String          BYTES, kind XXBYTE_AML_BYTES_STRING (without the NUL)
 *   ByteList        BYTES, kind XXBYTE_AML_BYTES_DATA
 *   byte/word/...   IMMEDIATE, size 1, 2, 4 or 8
 *   Local0..Local7  INDEX LOCAL, IMPLICIT;  Arg0..Arg6  INDEX ARGUMENT,
 *                   IMPLICIT
 *   Call            the name, then IMMEDIATE the argument count (size 0),
 *                   with XXBYTE_AML_OPERAND_GUESSED when the walk guessed it
 * Groups: Call is CALL; If and While are CONDITIONAL (the BRANCH operand is
 * where control goes when the predicate is false) and Else, Break and
 * Continue JUMP; Return is RETURN | STOP; Fatal is THROW | STOP; the
 * pseudo-instructions other than Ref, Call, NullName and DefName are
 * PAYLOAD.
 *
 * id is opcode + 1 for an opcode (opcode: 0x00..0xFF, 0x5B00..0x5BFF for
 * the ExtOpPrefix opcodes, 0x9293..0x9295), and XXBYTE_AML_ID_* for the
 * pseudo-instructions.
 */
#define XXBYTE_AML_MODE_DEFAULT 0u

#define XXBYTE_AML_ID_REF 0x10001u
#define XXBYTE_AML_ID_CALL 0x10002u
#define XXBYTE_AML_ID_NULLNAME 0x10003u
#define XXBYTE_AML_ID_DEFNAME 0x10004u
#define XXBYTE_AML_ID_MATCHOP 0x10005u
#define XXBYTE_AML_ID_FIELDFLAGS 0x10006u
#define XXBYTE_AML_ID_TIMEOUT 0x10007u
#define XXBYTE_AML_ID_BYTELIST 0x10008u
#define XXBYTE_AML_ID_NAMEDFIELD 0x10009u
#define XXBYTE_AML_ID_RESERVEDFIELD 0x1000Au
#define XXBYTE_AML_ID_ACCESSFIELD 0x1000Bu
#define XXBYTE_AML_ID_EXTACCESSFIELD 0x1000Cu
#define XXBYTE_AML_ID_CONNECTFIELD 0x1000Du

/* Operand flags. */
#define XXBYTE_AML_OPERAND_PKGLENGTH 0x1000u /* IMMEDIATE: a PkgLength */
#define XXBYTE_AML_OPERAND_GUESSED 0x2000u   /* Call: the argument count is a guess */

/* kind of a BYTES operand. */
#define XXBYTE_AML_BYTES_NAME 128u
#define XXBYTE_AML_BYTES_STRING 129u
#define XXBYTE_AML_BYTES_DATA 130u

/* Where the bytes stand (xxbyte_decode_ex). xxbyte_decode is TERM. */
typedef enum xxbyte_aml_context_kind {
    XXBYTE_AML_CONTEXT_TERM = 0,    /* an opcode; a NameString is Ref */
    XXBYTE_AML_CONTEXT_CALL,        /* TERM, but a NameString is Call with argc */
    XXBYTE_AML_CONTEXT_TARGET,      /* TERM, but 0x00 is NullName */
    XXBYTE_AML_CONTEXT_DEFNAME,     /* DefName */
    XXBYTE_AML_CONTEXT_MATCHOP,     /* MatchOp (one byte) */
    XXBYTE_AML_CONTEXT_FIELDFLAGS,  /* FieldFlags (one byte) */
    XXBYTE_AML_CONTEXT_TIMEOUT,     /* Timeout (two bytes) */
    XXBYTE_AML_CONTEXT_BYTELIST,    /* ByteList of size bytes (all of the input when size is 0) */
    XXBYTE_AML_CONTEXT_FIELD        /* one field list element */
} xxbyte_aml_context_kind;

typedef struct xxbyte_aml_context {
    uint32_t kind;  /* xxbyte_aml_context_kind */
    uint32_t argc;  /* CALL: the argument count, 0..7 */
    uint32_t size;  /* BYTELIST: the byte count */
    uint32_t flags; /* CALL: XXBYTE_AML_OPERAND_GUESSED or 0 */
} xxbyte_aml_context;

/*
 * The opcode table. fields are the parts of the instruction after the
 * opcode, in order: p PkgLength, n NameString, b w d q byte, word, dword
 * and qword data, s a NUL-terminated string. args are what follows the
 * instruction: t a term, S a SuperName and T a Target (a term, or a name
 * that may be a method call; T may also be NullName), N a name or term that
 * is never a call (RefOf, ObjectType, CondRefOf, the CopyObject target),
 * D DefName, M MatchOp, f FieldFlags, o Timeout, and then to the end of the
 * package L a term list, P package elements, F a field list, B a ByteList.
 */
typedef struct xxbyte_aml_opcode_info {
    uint32_t opcode;
    uint32_t group; /* XXBYTE_GROUP_* */
    const char *name;
    const char *fields;
    const char *args;
} xxbyte_aml_opcode_info;

XXBYTE_API size_t xxbyte_aml_opcode_count(void);
/* index < xxbyte_aml_opcode_count(), in opcode order; NULL otherwise. */
XXBYTE_API const xxbyte_aml_opcode_info *xxbyte_aml_opcode_at(size_t index);
/* By opcode (see id above) or by mnemonic, case-insensitive; NULL when unknown. */
XXBYTE_API const xxbyte_aml_opcode_info *xxbyte_aml_opcode_find(uint32_t opcode);
XXBYTE_API const xxbyte_aml_opcode_info *xxbyte_aml_opcode_from_name(const char *name);

/*
 * The text of an encoded NameString name[0..size), as the formatter prints
 * it. Returns the full length; writes at most capacity - 1 characters and a
 * NUL when capacity is not 0. Returns 0 when the bytes are not exactly one
 * NameString.
 */
XXBYTE_API size_t xxbyte_aml_format_name(const uint8_t *name, size_t size, char *buffer, size_t capacity);
/*
 * Encodes the text of a NameString (the forms above; segments shorter than
 * four characters are padded with '_'). Sets *size to the encoded length,
 * and writes it when it fits in capacity (name may be NULL to measure).
 * Returns XXBYTE_STATUS_OK, INVALID_INSTRUCTION for bad text, or
 * OUT_OF_MEMORY when capacity is too small.
 */
XXBYTE_API xxbyte_status xxbyte_aml_encode_name(const char *text, size_t length, uint8_t *name, size_t capacity, size_t *size);

/*
 * Reads a PkgLength at code[0]: its value, encoded size (1..4) and reserved
 * bits. Returns OK or TRUNCATED.
 */
XXBYTE_API xxbyte_status xxbyte_aml_read_pkglength(const uint8_t *code, size_t size, uint32_t *value, uint32_t *bytes, uint32_t *reserved);
/* The smallest encoding of value (1..4 bytes), or 0 when value > 0x0FFFFFFF. */
XXBYTE_API uint32_t xxbyte_aml_pkglength_size(uint32_t value);

/* --- Walking a term list ------------------------------------------- */

#define XXBYTE_AML_ITEM_INSTRUCTION 0u /* a decoded instruction */
#define XXBYTE_AML_ITEM_RAW 1u         /* bytes that do not decode: the rest of the enclosing list */
#define XXBYTE_AML_ITEM_MISSING 2u     /* a package ended before an operand (no bytes) */

#define XXBYTE_AML_ITEM_STATEMENT 0x0001u /* a direct member of a term list */
#define XXBYTE_AML_ITEM_ELEMENT 0x0002u   /* a direct member of a package or field list */
#define XXBYTE_AML_ITEM_GUESSED 0x0004u   /* Call whose argument count is a guess */
#define XXBYTE_AML_ITEM_UNRESOLVED 0x0008u /* Ref to a name that is not declared in the input */

typedef struct xxbyte_aml_item {
    uint32_t kind;   /* XXBYTE_AML_ITEM_* */
    uint32_t flags;
    uint32_t depth;  /* nesting: 0 for the outermost term list */
    xxbyte_status status; /* RAW: why decoding stopped */
    uint64_t offset; /* from the start of the input */
    uint64_t size;   /* bytes covered (the instruction, or the raw run) */
    xxbyte_aml_context context; /* what decodes the instruction */
} xxbyte_aml_item;

/* instruction is NULL unless item->kind is INSTRUCTION. Return nonzero to stop. */
typedef int (*xxbyte_aml_visitor)(void *user, const xxbyte_instruction *instruction, const xxbyte_aml_item *item);

/* A method declared elsewhere (another table): its absolute path as text
 * ("\_SB.PCI0.MTH0") and argument count. */
typedef struct xxbyte_aml_method {
    const char *path;
    uint32_t argc;
} xxbyte_aml_method;

#define XXBYTE_AML_WALK_NO_GUESS 0x0001u /* never guess the argument count of an undeclared name */

typedef struct xxbyte_aml_options {
    uint32_t flags; /* XXBYTE_AML_WALK_* */
    const xxbyte_aml_method *methods;
    size_t method_count;
} xxbyte_aml_options;

typedef struct xxbyte_aml_stats {
    uint64_t instructions;
    uint64_t raw_bytes;   /* bytes in RAW items */
    uint32_t raw_runs;
    uint32_t missing;     /* MISSING items */
    uint32_t methods;     /* Method declarations and External method declarations */
    uint32_t names;       /* other declared names */
    uint32_t calls;       /* Call instructions */
    uint32_t guessed;     /* of them, guessed */
    uint32_t unresolved;  /* Ref to undeclared names */
    uint32_t max_depth;
    uint32_t passes;      /* declaration passes made before the listing pass */
} xxbyte_aml_stats;

/* The deepest nesting the walk follows; deeper input becomes a RAW item
 * with XXBYTE_STATUS_LIMIT_REACHED. */
#define XXBYTE_AML_MAX_DEPTH 1024u
/* A scope path longer than this many segments is not tracked. */
#define XXBYTE_AML_MAX_PATH 64u
/* The most '^' prefixes of a NameString; a longer run is not a name
 * (XXBYTE_STATUS_INVALID_INSTRUCTION). The grammar sets no limit, but a
 * decoder that reads any run makes a sweep over a megabyte of '^' quadratic. */
#define XXBYTE_AML_MAX_PREFIXES 255u

/*
 * Walks the term list aml[0..size) (the body of a table, after its 36-byte
 * header), calling visitor for every instruction in order. The items cover
 * every byte exactly once, so the texts of the instructions, with "db" for
 * the RAW bytes, assemble back to the input.
 *
 * Calls need the argument count of the method: the walk first collects the
 * Method and External declarations of the whole input, with their scopes
 * (and options->methods), and the other declared names, which shadow
 * methods of outer scopes. A name that is declared nowhere is a Ref; when
 * it stands as a statement, the constants, locals, arguments, buffers and
 * packages that follow it (at most seven) are taken as its arguments, as
 * iasl does, unless XXBYTE_AML_WALK_NO_GUESS is set.
 *
 * address is the address of aml[0]. visitor may be NULL (statistics only);
 * options and stats may be NULL. Returns OK, INVALID_ARGUMENT or
 * OUT_OF_MEMORY. Time and memory are linear in size for any input.
 */
XXBYTE_API xxbyte_status xxbyte_aml_walk(const uint8_t *aml, size_t size, uint64_t address, const xxbyte_aml_options *options, xxbyte_aml_visitor visitor, void *user,
                                         xxbyte_aml_stats *stats);

/* --- Tables --------------------------------------------------------- */

#define XXBYTE_AML_TABLE_HEADER_SIZE 36u

typedef struct xxbyte_aml_table_header {
    char signature[5];
    uint32_t length;      /* of the whole table, header included */
    uint8_t revision;
    uint8_t checksum;
    char oem_id[7];
    char oem_table_id[9];
    uint32_t oem_revision;
    char creator_id[5];
    uint32_t creator_revision;
    int checksum_ok;      /* the bytes of the table sum to 0 (0 when the table is truncated) */
    int has_aml;          /* DSDT, SSDT, PSDT or OSDT */
} xxbyte_aml_table_header;

/*
 * Reads the header of the table at data[0]. Returns OK (when length is
 * larger than size the table is truncated: checksum_ok is 0),
 * TRUNCATED when size < 36, and INVALID_INSTRUCTION when the signature is
 * not four characters of A-Z, 0-9 and '_' or length < 36. Bytes of the text
 * fields outside 0x20..0x7E are returned as '?', trailing NULs dropped.
 */
XXBYTE_API xxbyte_status xxbyte_aml_table_header_read(const uint8_t *data, size_t size, xxbyte_aml_table_header *header);

/*
 * Container listing (xxbyte_disasm_file, "xxbyte_cli -f aml -F"). The file
 * is one of
 *   - an ACPI table, or several tables one after another (as "acpidump -b"
 *     or /sys/firmware/acpi/tables hold them);
 *   - the text of "acpidump" (each table as "SIGN @ 0x..." and hex lines;
 *     the root pointer, "RSD PTR @ 0x...", is listed as bytes);
 *   - a bare term list (anything else).
 * For each table the header is listed as a comment and 36 bytes of "db",
 * then the term list of a DSDT, SSDT, PSDT or OSDT, one instruction per
 * line, indented by its nesting, or the bytes of another table as "db".
 * The FACS, which has a length but not this header, is listed as bytes:
 *
 *     ; ACPI table SSDT, 53 bytes, revision 2, checksum 0x4E (ok), OEM "XXBYTE" "TEST0001" 0x00000001, creator "INTL" 0x20260930
 *     00000000  53 53 44 54 35 00 00 ..  db 0x53, 0x53, 0x44, 0x54, 0x35, 0x00, 0x00, 0x00
 *     ...
 *     00000024  14 10 4D 32 5F 5F 02     Method 0x10, M2, 0x02  ; 2 arguments, NotSerialized, to 0x35
 *     0000002B  A4                         Return
 *     0000002C  72                           Add
 *     0000002D  68                             Arg0
 *     ...
 *
 * Bytes that do not decode are listed as "db" after a comment line, to the
 * end of the term list they are in. With XXBYTE_LISTING_NO_ADDRESS and
 * XXBYTE_LISTING_NO_BYTES the listing is xxasm source for the same bytes.
 * Returns INVALID_INSTRUCTION for an empty file.
 */

#ifdef __cplusplus
}
#endif

#endif
