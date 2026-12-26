/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_IFR_H
#define XXBYTE_XXBYTE_IFR_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_IFR
#error "the UEFI HII IFR decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * UEFI HII Internal Forms Representation (IFR): the opcode stream of a
 * forms package (EFI_HII_PACKAGE_FORMS, type 0x02), which describes the
 * form sets, forms, questions and expressions of a firmware setup
 * browser. Source: UEFI Specification 2.10, chapter 33 (33.3.8 for the
 * opcodes, 33.3.1 and 33.3.6 for the package list and the string
 * package). No reference tool was used: the decoder is spec-only. The
 * opcode values, the field order and sizes of every structure, the
 * EFI_IFR_TYPE values and the string block types were afterwards compared
 * with the EDK II header UefiInternalFormRepresentation.h (facts only) and
 * agree with it.
 *
 * Every opcode starts with EFI_IFR_OP_HEADER:
 *
 *     uint8_t OpCode; uint8_t Length : 7; uint8_t Scope : 1;
 *
 * Length counts the whole opcode, header included (2..127). An opcode
 * with Scope set opens a scope, which the matching EFI_IFR_END_OP (0x29)
 * closes. One xxbyte_decode call decodes one opcode; it keeps no scope
 * state (the container listing tracks the depth with a counter, without
 * recursion). All multi-byte fields are little-endian.
 *
 * Mode: 0 only (XXBYTE_IFR_MODE_DEFAULT).
 *
 * Opcodes: all 100 of UEFI 2.10, 0x01 (EFI_IFR_FORM_OP) to 0x64
 * (EFI_IFR_MATCH2_OP). The mnemonic is the spec name in lower case
 * without EFI_IFR_ and _OP: "form_set", "one_of_option", "eq_id_val_list",
 * "question_ref3", "end". Opcode 0x00 and 0x65..0xFF are
 * XXBYTE_STATUS_INVALID_INSTRUCTION, as is a Length below 2 or one too
 * short for the fixed part of the opcode's structure; a Length past the
 * end of the input is XXBYTE_STATUS_TRUNCATED.
 *
 * Text: the mnemonic, then the fields of the structure in order as
 * "name=value", separated by ", ":
 *
 *     form_set guid=A04A27F4-DF00-4D42-B552-39511302113D, title=0x2, help=0x3, flags=0x1, classes=93039971-8545-4B04-B45E-32EB8326040E, scope
 *     varstore guid=A04A27F4-DF00-4D42-B552-39511302113D, id=0x1, size=0x10, name="Setup"
 *     numeric prompt=0x6, help=0x7, question=0x1, varstore=0x1, varinfo=0x0, qflags=0x0, flags=0x10, min=0x0, max=0xFF, step=0x1, scope
 *     default id=0x0, type=0x0, value=0x7
 *     end
 *
 *   - numbers print as 0x%X; string ids, question ids, varstore ids, form
 *     ids and default ids are plain numbers;
 *   - a GUID prints in the registry form (the first three fields are
 *     little-endian in the file);
 *   - an ASCII name (varstore, varstore_efi) prints quoted, with \" \\ and
 *     \xNN escapes;
 *   - lists print space-separated: "values=0x1 0x2" (eq_id_val_list),
 *     "classes=GUID GUID" (form_set), "methods=0x5@GUID 0x6@GUID"
 *     (form_map: method title string id @ method GUID);
 *   - raw bytes print as hex digits: "data=0102" (guid), "extra=0102";
 *   - "scope" is last when the Scope bit is set.
 * The question header (EFI_IFR_QUESTION_HEADER) prints as prompt, help,
 * question, varstore, varinfo (VarName or VarOffset), qflags.
 *
 * Structures with optional or variable parts are read by Length:
 *   ref             form, refquestion, formset and devicepath follow the
 *                   question header as far as Length reaches (EFI_IFR_REF5
 *                   .. EFI_IFR_REF4)
 *   action          config is absent in EFI_IFR_ACTION_1
 *   question_ref3   devicepath, then guid (the _2 and _3 forms)
 *   one_of, numeric min, max, step, each 1 << (flags & 3) bytes
 *   one_of_option, default
 *                   the value is sized by type: 0..3 a number of 1, 2, 4,
 *                   8 bytes; 4 a boolean (1 byte); 5 "hour, minute,
 *                   second"; 6 "year, month, day"; 7 a string id; 0x0C
 *                   EFI_HII_REF "question, form, formset, devicepath".
 *                   Other types (OTHER, UNDEFINED, ACTION, BUFFER) have no
 *                   decoded value (EFI_IFR_DEFAULT_2 has none)
 *   form_set        flags, then flags & 3 class GUIDs
 *   varstore_efi    size and name are absent in the UEFI 2.3 structure
 *   eq_id_val_list  count, then count 16-bit values
 *   form_map        any number of methods
 * An optional part that does not fit, and any bytes after the structure,
 * print as "extra=HEX", so every opcode whose fixed part fits has a text
 * that reads back to the same bytes (xxasm).
 *
 * EFI_IFR_GUID_OP (0x5F) prints "guid guid=GUID, data=HEX". The UEFI
 * specification defines no payloads for it. The EDK II "Tiano" extension
 * (EFI_IFR_TIANO_GUID 0F0B1735-87A0-4193-B266-538C38AF48CE, followed by
 * a one-byte extended opcode) is decoded when the length matches exactly:
 *     tiano_label number=    tiano_banner title=, line=, align=
 *     tiano_timeout timeout= tiano_class class=    tiano_subclass subclass=
 * These five have opcode 0x5F and their own ids.
 *
 * Operands, in field order (the first XXBYTE_MAX_OPERANDS fields; the
 * text always shows all of them):
 *   number           IMMEDIATE, size its width
 *   string id        INDEX XXBYTE_INDEX_STRING
 *   question id      INDEX XXBYTE_IFR_INDEX_QUESTION
 *   varstore id      INDEX XXBYTE_IFR_INDEX_VARSTORE
 *   form id          INDEX XXBYTE_IFR_INDEX_FORM
 *   default id       INDEX XXBYTE_IFR_INDEX_DEFAULT
 *   rule id          INDEX XXBYTE_IFR_INDEX_RULE
 *   GUID, name, list, data
 *                    BYTES (value = offset in the opcode, size in bytes)
 * The resolver is not called. Groups: "ref" (go to a form) is
 * XXBYTE_GROUP_JUMP; "suppress_if", "gray_out_if" and "disable_if", whose
 * scope is shown or enabled conditionally, are XXBYTE_GROUP_CONDITIONAL.
 * IFR has no branches, so there are no BRANCH operands.
 */
#define XXBYTE_IFR_MODE_DEFAULT 0u

#define XXBYTE_IFR_OPCODE_FIRST 0x01u
#define XXBYTE_IFR_OPCODE_LAST 0x64u
#define XXBYTE_IFR_OPCODE_END 0x29u
#define XXBYTE_IFR_OPCODE_GUID 0x5Fu
#define XXBYTE_IFR_MAX_LENGTH 127u

#define XXBYTE_IFR_INDEX_QUESTION (XXBYTE_INDEX_FAMILY_FIRST + 0)
#define XXBYTE_IFR_INDEX_VARSTORE (XXBYTE_INDEX_FAMILY_FIRST + 1)
#define XXBYTE_IFR_INDEX_FORM (XXBYTE_INDEX_FAMILY_FIRST + 2)
#define XXBYTE_IFR_INDEX_DEFAULT (XXBYTE_INDEX_FAMILY_FIRST + 3)
#define XXBYTE_IFR_INDEX_RULE (XXBYTE_INDEX_FAMILY_FIRST + 4)

/*
 * One instruction form: the opcode table that the decoder, the formatter
 * and xxasm share. id is xxbyte_instruction.id, 1 .. xxbyte_ifr_op_count().
 *
 * prefix[0 .. prefix_size) are fixed bytes after the 2-byte header (the
 * GUID and extended opcode of the tiano_* forms; none otherwise).
 *
 * layout lists the fields after that as space-separated "T:name" tokens.
 * A "?" token starts an optional group: it is present when all of it fits
 * in Length (and its own condition holds), and nothing after an absent
 * group is read. T is:
 *   1 2 4 8  a number of that many bytes
 *   s q v f d  a 16-bit string / question / varstore / form / default id
 *   r        an 8-bit rule id
 *   g        a GUID (16 bytes)
 *   m        a number of 1 << (flags & 3) bytes ("flags": the field of
 *            that name before it)
 *   t        the value of EFI_IFR_TYPE "type" (the field of that name):
 *            the fields of xxbyte_ifr_type_layout(type)
 *   l        "count" 16-bit numbers (present when count > 0)
 *   c        flags & 3 GUIDs (present when that is > 0)
 *   M        (string id, GUID) pairs to the end of the opcode
 *   z        a NUL-terminated byte string that ends the opcode
 *   x        the rest of the opcode (present when not empty)
 * A form without prefix_size also takes "extra=HEX" after its fields.
 */
typedef struct xxbyte_ifr_op {
    uint8_t opcode;
    uint8_t prefix_size;
    const uint8_t *prefix;
    const char *name;
    const char *layout;
} xxbyte_ifr_op;

XXBYTE_API uint32_t xxbyte_ifr_op_count(void);
/* The form with this id, or NULL. */
XXBYTE_API const xxbyte_ifr_op *xxbyte_ifr_op_by_id(uint32_t id);
/* The layout of an EFI_IFR_TYPE_VALUE of this type ("1:value",
 * "1:hour 1:minute 1:second", ...), or NULL when the type has no decoded
 * value. */
XXBYTE_API const char *xxbyte_ifr_type_layout(uint32_t type);

/*
 * Container listing (xxbyte_disasm_file, "xxbyte_cli -f ifr -F"):
 *   - an HII package list (EFI_HII_PACKAGE_LIST_HEADER: GUID, 32-bit
 *     length, then packages up to EFI_HII_PACKAGE_END): every package gets
 *     a "; package" line; forms packages (type 0x02) are listed opcode by
 *     opcode, string packages (type 0x04) as "; 0xID "text"" lines (at
 *     most 256 characters of a string, and 32 of one that a duplicate
 *     block repeats; a cut text ends in "...");
 *   - a single forms package (EFI_HII_PACKAGE_HEADER with type 0x02 whose
 *     24-bit length is the file size);
 *   - otherwise a raw IFR opcode stream.
 * A package list is recognised by its package chain (lengths and types up
 * to the end package); one cut short by the end of the file still counts
 * when its first package is whole and the data does not start with a
 * decodable form_set opcode.
 * Addresses are file offsets. Opcodes are indented two spaces per open
 * scope (the depth is a counter; the indentation stops growing at 16
 * levels), and a "; N unclosed scope(s)" line follows a stream that ends
 * inside a scope. Bytes that do not decode are "db" lines: the Length
 * bytes of an opcode that is unknown or too short, else one byte. When
 * the package list has a string package, the strings that an opcode names
 * follow it as a comment ("; prompt="Boot order""), from the "en-US"
 * package if there is one and the first one otherwise. UCS-2 strings
 * print as UTF-8; SCSU strings are not decompressed (bytes outside ASCII
 * print as \xNN).
 *
 * With XXBYTE_LISTING_NO_ADDRESS | XXBYTE_LISTING_NO_BYTES the listing of
 * a stream is xxasm source for the same bytes. A truncated package list
 * or package is listed as far as it goes, and the result is
 * XXBYTE_STATUS_TRUNCATED.
 */

#ifdef __cplusplus
}
#endif

#endif
