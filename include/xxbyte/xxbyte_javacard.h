/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_JAVACARD_H
#define XXBYTE_XXBYTE_JAVACARD_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_JAVACARD
#error "the Java Card bytecode decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Java Card bytecode: the bytecodes of the method_info structures in the
 * Method component of a CAP file (Java Card Platform Virtual Machine
 * Specification, Classic Edition 3.1, chapters 6 and 7). Instructions are
 * byte aligned, operands big-endian, and there is no switch padding.
 *
 * Mode: XXBYTE_JAVACARD_MODE_DEFAULT (the only one). Every opcode of the
 * specification decodes, including the optional int instructions; the
 * reserved impdep1 and impdep2 (0xFE, 0xFF) decode without operands.
 * 0xB9-0xFD are undefined.
 *
 * Addresses: branch offsets are relative to the opcode of the branch. In
 * a CAP listing every address is a byte offset into the info item of the
 * Method component (compact CAP files) or into the method component block
 * (extended CAP files), the space the exception handlers, the Descriptor
 * and the constant pool use.
 *
 * Mnemonic ids: id = opcode + 1 for the opcodes 0x00-0xB8
 * (XXBYTE_JAVACARD_ID_NOP = 1 ... putfield_i_this = 0xB9), then impdep1
 * and impdep2. Valid ids are 1 to XXBYTE_JAVACARD_ID_COUNT - 1.
 *
 * Operands:
 *   sconst_<s>, iconst_<i>     implicit IMMEDIATE (SIGNED)
 *   bspush, bipush             IMMEDIATE s1; sspush, sipush s2; iipush s4
 *   [asi]load, [asi]store, ret INDEX LOCAL u1; the _<n> forms implicit
 *   sinc, iinc                 INDEX LOCAL u1, IMMEDIATE s1; sinc_w, iinc_w s2
 *   dup_x, swap_x              IMMEDIATE m (the high nibble, size 1) and
 *                              IMMEDIATE n (the low nibble, size 0): "dup_x 2, 1"
 *   if<cond>, goto, ...        BRANCH, s1 offset; the _w forms and jsr s2
 *   getstatic, putstatic,      INDEX CONSTANT u2 (the package constant pool,
 *   invoke*, new, anewarray,   printed "#N")
 *   getfield_<t>_w, putfield_<t>_w
 *   getfield_<t>, putfield_<t> INDEX CONSTANT u1; the _this forms too
 *   invokeinterface            IMMEDIATE nargs u1, INDEX CONSTANT u2,
 *                              INDEX XXBYTE_JAVACARD_INDEX_METHOD_TOKEN u1
 *   newarray                   IMMEDIATE atype, printed "boolean", "byte",
 *                              "short", "int" (10-13) or as a number
 *   checkcast, instanceof      IMMEDIATE atype ("class" 0, "boolean" ..
 *                              "int" 10-13, "reference" 14, or a number),
 *                              INDEX CONSTANT u2
 *   stableswitch, itableswitch BRANCH default, IMMEDIATE low, IMMEDIATE high
 *                              (s2, or s4 for itableswitch); table_count =
 *                              high - low + 1 s2 offsets at table_offset
 *   slookupswitch,             BRANCH default, IMMEDIATE npairs u2;
 *   ilookupswitch              table_count pairs (s2 or s4 match, s2 offset)
 * The switches print like javap: "stableswitch {0: 28, 1: 33, default: 40}".
 * Groups: conditional branches CONDITIONAL; goto JUMP | STOP; jsr and the
 * invokes CALL; ret and the returns RETURN | STOP; athrow THROW | STOP; the
 * switches SWITCH | STOP.
 */
#define XXBYTE_JAVACARD_MODE_DEFAULT 0u

#define XXBYTE_JAVACARD_ID_NOP 1u
#define XXBYTE_JAVACARD_ID_PUTFIELD_I_THIS 0xB9u
#define XXBYTE_JAVACARD_ID_IMPDEP1 0xBAu
#define XXBYTE_JAVACARD_ID_IMPDEP2 0xBBu
#define XXBYTE_JAVACARD_ID_COUNT 0xBCu

/* The interface method token of invokeinterface. */
#define XXBYTE_JAVACARD_INDEX_METHOD_TOKEN (XXBYTE_INDEX_FAMILY_FIRST + 0)

/* Array type codes (newarray, checkcast, instanceof). */
#define XXBYTE_JAVACARD_T_BOOLEAN 10u
#define XXBYTE_JAVACARD_T_BYTE 11u
#define XXBYTE_JAVACARD_T_SHORT 12u
#define XXBYTE_JAVACARD_T_INT 13u
#define XXBYTE_JAVACARD_T_REFERENCE 14u

/* The mnemonic of id, or NULL when id is not valid. */
XXBYTE_API const char *xxbyte_javacard_mnemonic(uint32_t id);
/* The opcode byte of id, or -1 when id is not valid. */
XXBYTE_API int xxbyte_javacard_opcode(uint32_t id);
/* "boolean", "byte", "short", "int" for 10-13, "reference" for 14 and
 * "class" for 0; NULL otherwise. */
XXBYTE_API const char *xxbyte_javacard_type_name(uint32_t atype);

/* A method_header_info or extended_method_header_info (JCVMS 6.10.4). */
typedef struct xxbyte_javacard_method_header {
    uint8_t flags;      /* 0x8 ACC_EXTENDED, 0x4 ACC_ABSTRACT */
    uint8_t max_stack;
    uint8_t nargs;
    uint8_t max_locals;
    uint8_t size;       /* 2, or 4 for an extended header */
} xxbyte_javacard_method_header;

#define XXBYTE_JAVACARD_METHOD_ACC_EXTENDED 0x8u
#define XXBYTE_JAVACARD_METHOD_ACC_ABSTRACT 0x4u

/* Parses the method header at data[0]. Returns XXBYTE_STATUS_TRUNCATED
 * when it does not fit in size. */
XXBYTE_API xxbyte_status xxbyte_javacard_parse_method_header(const uint8_t *data, size_t size, xxbyte_javacard_method_header *header);

/*
 * Container listing. xxbyte_disasm_file(XXBYTE_FAMILY_JAVACARD, ...) reads
 *   - a CAP file: a JAR/ZIP whose entries <dir>/javacard/<Component>.cap
 *     (or .capx, names case-insensitive) are the components; each javacard
 *     directory is listed as one CAP file (stored and deflated entries,
 *     CRC-32 checked);
 *   - the components concatenated (tag, size, info; the Header first),
 *     as the reference load order writes them; or one Method component.
 * Compact and extended (CAP format 2.3) files are read. The listing shows
 * the header (format, flags, package AIDs and names), the imports, the
 * applets, the constant pool (each entry resolved), and every method of
 * the Descriptor component: its class, token, flags, signature, header and
 * bytecodes, then its exception handlers. A constant-pool operand gets a
 * "// ..." comment with the resolved entry. Names come from the Debug
 * component when there is one; otherwise classes print as their Class
 * component offset ("class@0x0012") and methods by token or offset.
 * Imported packages print by name for the Java Card API AIDs this library
 * knows, else by AID. Without a Descriptor component the method area is
 * swept linearly, since a method_info does not record its length.
 */

#ifdef __cplusplus
}
#endif

#endif
