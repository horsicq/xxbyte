/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * ACPI Machine Language: the table header (ACPI 6.5, 5.2.6), and the
 * listing of ACPI tables, of the text of "acpidump", and of bare term
 * lists.
 */

#include "xxbyte_aml_internal.h"

#if XXBYTE_USE_AML

#include "xxbyte/xxbyte_xxfc.h"

#include <xxfclib/memory/xx_memory.h>

#define BYTES_SHOWN 8u
#define BYTES_COLUMN 25u
#define MAX_INDENT 48u

static int aml_signature_char(uint8_t c)
{
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

static void aml_copy_text(char *to, const uint8_t *from, size_t n)
{
    size_t i;

    for (i = 0; i < n; ++i) {
        to[i] = from[i] == 0 ? '\0' : (from[i] < 0x20 || from[i] > 0x7E || from[i] == '"') ? '?' : (char)from[i];
    }
    to[n] = '\0';
}

static int aml_is_definition_block(const uint8_t *signature)
{
    return memcmp(signature, "DSDT", 4) == 0 || memcmp(signature, "SSDT", 4) == 0 || memcmp(signature, "PSDT", 4) == 0 || memcmp(signature, "OSDT", 4) == 0;
}

xxbyte_status xxbyte_aml_table_header_read(const uint8_t *data, size_t size, xxbyte_aml_table_header *header)
{
    size_t i;

    if (header == NULL || (data == NULL && size != 0)) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    memset(header, 0, sizeof(*header));
    if (size < XXBYTE_AML_TABLE_HEADER_SIZE) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    for (i = 0; i < 4; ++i) {
        if (!aml_signature_char(data[i])) {
            return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
    }
    header->length = xxbyte_u32le(data + 4);
    if (header->length < XXBYTE_AML_TABLE_HEADER_SIZE) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    aml_copy_text(header->signature, data, 4);
    header->revision = data[8];
    header->checksum = data[9];
    aml_copy_text(header->oem_id, data + 10, 6);
    aml_copy_text(header->oem_table_id, data + 16, 8);
    header->oem_revision = xxbyte_u32le(data + 24);
    aml_copy_text(header->creator_id, data + 28, 4);
    header->creator_revision = xxbyte_u32le(data + 32);
    header->has_aml = aml_is_definition_block(data);
    if (header->length <= size) {
        uint8_t sum = 0;
        for (i = 0; i < header->length; ++i) {
            sum = (uint8_t)(sum + data[i]);
        }
        header->checksum_ok = sum == 0;
    }
    return XXBYTE_STATUS_OK;
}

/* --- Listing ----------------------------------------------------------- */

typedef struct aml_listing {
    xx_buf_t *out;
    uint32_t listing_flags;
    uint32_t format_flags;
    const uint8_t *aml;   /* the term list being walked */
    uint64_t address;     /* of aml[0] */
    int failed;
} aml_listing;

static int put_prefix(xx_buf_t *out, uint32_t listing_flags, uint64_t address, const uint8_t *bytes, size_t count)
{
    size_t i;
    size_t width = 0;
    size_t shown = count < BYTES_SHOWN ? count : BYTES_SHOWN;

    if ((listing_flags & XXBYTE_LISTING_NO_ADDRESS) == 0 && !xx_buf_appendf(out, "%08llX  ", (unsigned long long)address)) {
        return 0;
    }
    if ((listing_flags & XXBYTE_LISTING_NO_BYTES) != 0) {
        return 1;
    }
    for (i = 0; i < shown; ++i) {
        if (i + 1 == BYTES_SHOWN && count > BYTES_SHOWN) {
            if (!xx_buf_append_str(out, " ..")) {
                return 0;
            }
            width += 3;
            break;
        }
        if (!xx_buf_appendf(out, i == 0 ? "%02X" : " %02X", bytes[i])) {
            return 0;
        }
        width += i == 0 ? 2u : 3u;
    }
    while (width < BYTES_COLUMN) {
        if (!xx_buf_append_char(out, ' ')) {
            return 0;
        }
        ++width;
    }
    return 1;
}

static int put_indent(xx_buf_t *out, uint32_t depth)
{
    uint32_t n = depth * 2u < MAX_INDENT ? depth * 2u : MAX_INDENT;

    while (n-- != 0) {
        if (!xx_buf_append_char(out, ' ')) {
            return 0;
        }
    }
    return 1;
}

/* "db" lines for bytes[0..count). */
static int put_db(xx_buf_t *out, uint32_t listing_flags, uint64_t address, const uint8_t *bytes, size_t count, uint32_t depth)
{
    size_t at = 0;

    while (at < count) {
        size_t n = count - at < BYTES_SHOWN ? count - at : BYTES_SHOWN;
        size_t i;
        if (!put_prefix(out, listing_flags, address + at, bytes + at, n) || !put_indent(out, depth) || !xx_buf_append_str(out, "db")) {
            return 0;
        }
        for (i = 0; i < n; ++i) {
            if (!xx_buf_appendf(out, i == 0 ? " 0x%02X" : ", 0x%02X", bytes[at + i])) {
                return 0;
            }
        }
        if (!xx_buf_append_char(out, '\n')) {
            return 0;
        }
        at += n;
    }
    return 1;
}

static int put_field_flags(xx_buf_t *out, uint32_t flags)
{
    static const char *const access[] = {"AnyAcc", "ByteAcc", "WordAcc", "DWordAcc", "QWordAcc", "BufferAcc"};
    static const char *const update[] = {"Preserve", "WriteAsOnes", "WriteAsZeros", "update 3"};
    uint32_t a = flags & 15u;

    if (a < 6) {
        if (!xx_buf_append_str(out, access[a])) {
            return 0;
        }
    } else if (!xx_buf_appendf(out, "access %u", (unsigned)a)) {
        return 0;
    }
    return xx_buf_appendf(out, ", %s, %s", (flags & 0x10u) != 0 ? "Lock" : "NoLock", update[(flags >> 5) & 3u]) ? 1 : 0;
}

/* The comment of an instruction (after "  ; "); nothing for most. */
static int put_comment(aml_listing *l, const xxbyte_instruction *insn, const xxbyte_aml_item *item)
{
    static const char *const types[] = {"UnknownObj", "IntObj", "StrObj", "BuffObj", "PkgObj", "FieldUnitObj", "DeviceObj", "EventObj", "MethodObj",
                                        "MutexObj", "OpRegionObj", "PowerResObj", "ProcessorObj", "ThermalZoneObj", "BuffFieldObj", "DDBHandleObj", "DebugObj"};
    static const char *const spaces[] = {"SystemMemory", "SystemIO", "PCI_Config", "EmbeddedControl", "SMBus", "SystemCMOS", "PciBarTarget", "IPMI",
                                         "GeneralPurposeIO", "GenericSerialBus", "PCC"};
    xx_buf_t *out = l->out;
    size_t mark = out->size;
    const xxbyte_operand *last = insn->operand_count != 0 ? &insn->operands[insn->operand_count - 1] : NULL;
    int first = 1;

#define SEP() (xx_buf_append_str(out, first ? "  ; " : ", ") ? (first = 0, 1) : 0)
    switch (insn->id) {
        case 0x14 + 1: {
            uint32_t flags = (uint32_t)insn->operands[2].value;
            if (!SEP() || !xx_buf_appendf(out, "%u argument%s, %s", (unsigned)(flags & 7u), (flags & 7u) == 1 ? "" : "s", (flags & 8u) != 0 ? "Serialized" : "NotSerialized")) {
                return 0;
            }
            if ((flags >> 4) != 0 && !xx_buf_appendf(out, ", sync level %u", (unsigned)(flags >> 4))) {
                return 0;
            }
            break;
        }
        case 0x15 + 1: {
            uint32_t type = (uint32_t)insn->operands[1].value;
            if (type < sizeof(types) / sizeof(types[0]) && (!SEP() || !xx_buf_append_str(out, types[type]))) {
                return 0;
            }
            break;
        }
        case 0x5B80 + 1: {
            uint32_t space = (uint32_t)insn->operands[1].value;
            if (!SEP() || (space < sizeof(spaces) / sizeof(spaces[0]) ? !xx_buf_append_str(out, spaces[space]) : !xx_buf_appendf(out, "%s 0x%02X", space >= 0x80 ? "OEM space" : "space", (unsigned)space))) {
                return 0;
            }
            break;
        }
        case 0x5B81 + 1:
        case 0x5B86 + 1:
            if (!SEP() || !put_field_flags(out, (uint32_t)insn->operands[insn->id == 0x5B81 + 1 ? 2 : 3].value)) {
                return 0;
            }
            break;
        case XXBYTE_AML_ID_FIELDFLAGS:
            if (!SEP() || !put_field_flags(out, (uint32_t)insn->operands[0].value)) {
                return 0;
            }
            break;
        case XXBYTE_AML_ID_NAMEDFIELD:
        case XXBYTE_AML_ID_RESERVEDFIELD:
            if (!SEP() || !xx_buf_appendf(out, "%llu bit%s", (unsigned long long)insn->operands[insn->operand_count - 1].value, insn->operands[insn->operand_count - 1].value == 1 ? "" : "s")) {
                return 0;
            }
            break;
        default:
            break;
    }
    if (last != NULL && last->type == XXBYTE_OPERAND_BRANCH && (!SEP() || !xx_buf_appendf(out, "to 0x%llX", (unsigned long long)last->value))) {
        return 0;
    }
    if ((item->flags & XXBYTE_AML_ITEM_GUESSED) != 0 && (!SEP() || !xx_buf_append_str(out, "undeclared, argument count guessed"))) {
        return 0;
    }
    if ((item->flags & XXBYTE_AML_ITEM_UNRESOLVED) != 0 && (!SEP() || !xx_buf_append_str(out, "undeclared"))) {
        return 0;
    }
#undef SEP
    (void)mark;
    return 1;
}

static int aml_list_visitor(void *user, const xxbyte_instruction *insn, const xxbyte_aml_item *item)
{
    aml_listing *l = (aml_listing *)user;
    xx_buf_t *out = l->out;
    int ok;

    if (item->kind == XXBYTE_AML_ITEM_MISSING) {
        ok = xx_buf_appendf(out, "; missing operand at 0x%llX\n", (unsigned long long)(l->address + item->offset)) ? 1 : 0;
    } else if (item->kind == XXBYTE_AML_ITEM_RAW) {
        ok = xx_buf_appendf(out, "; not AML at 0x%llX (%s), %llu byte%s\n", (unsigned long long)(l->address + item->offset), xxbyte_status_string(item->status),
                            (unsigned long long)item->size, item->size == 1 ? "" : "s") &&
             put_db(out, l->listing_flags, l->address + item->offset, l->aml + item->offset, (size_t)item->size, item->depth);
    } else {
        ok = put_prefix(out, l->listing_flags, insn->address, insn->code, insn->size) && put_indent(out, item->depth) &&
             xxbyte_format_buf(insn, l->format_flags, NULL, NULL, out) && put_comment(l, insn, item) && xx_buf_append_char(out, '\n');
    }
    if (!ok) {
        l->failed = 1;
    }
    return !ok;
}

static xxbyte_status aml_list_terms(aml_listing *l, const uint8_t *aml, size_t size, uint64_t address)
{
    xxbyte_aml_stats stats;
    xxbyte_status status;

    l->aml = aml;
    l->address = address;
    status = xxbyte_aml_walk(aml, size, address, NULL, aml_list_visitor, l, &stats);
    if (status != XXBYTE_STATUS_OK) {
        return status;
    }
    if (l->failed ||
        !xx_buf_appendf(l->out, "; %llu instruction%s, %u method%s, %u call%s (%u guessed), %u undeclared name%s", (unsigned long long)stats.instructions,
                        stats.instructions == 1 ? "" : "s", (unsigned)stats.methods, stats.methods == 1 ? "" : "s", (unsigned)stats.calls, stats.calls == 1 ? "" : "s",
                        (unsigned)stats.guessed, (unsigned)stats.unresolved, stats.unresolved == 1 ? "" : "s") ||
        (stats.raw_bytes != 0 && !xx_buf_appendf(l->out, ", %llu byte%s not AML", (unsigned long long)stats.raw_bytes, stats.raw_bytes == 1 ? "" : "s")) ||
        (stats.missing != 0 && !xx_buf_appendf(l->out, ", %u missing operand%s", (unsigned)stats.missing, stats.missing == 1 ? "" : "s")) || !xx_buf_append_char(l->out, '\n')) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    return XXBYTE_STATUS_OK;
}

/* One table at data[0..size) (size >= 36, header valid); address is that of data[0]. */
static xxbyte_status aml_list_table(aml_listing *l, const uint8_t *data, size_t size, uint64_t address, const xxbyte_aml_table_header *h)
{
    xx_buf_t *out = l->out;
    size_t length = h->length <= size ? h->length : size;

    if (memcmp(data, "FACS", 4) == 0) {
        /* the FACS has a signature and a length, but not the header of the other tables */
        if (!xx_buf_appendf(out, "; ACPI table FACS, %u bytes%s: firmware ACPI control structure, no table header or checksum\n", (unsigned)h->length,
                            h->length > size ? " (truncated)" : "") ||
            !put_db(out, l->listing_flags, address, data, length, 0)) {
            return XXBYTE_STATUS_OUT_OF_MEMORY;
        }
        return XXBYTE_STATUS_OK;
    }
    if (!xx_buf_appendf(out, "; ACPI table %s, %u byte%s, revision %u, checksum 0x%02X (%s), OEM \"%s\" \"%s\" 0x%08X, creator \"%s\" 0x%08X\n", h->signature, (unsigned)h->length,
                        h->length == 1 ? "" : "s", (unsigned)h->revision, (unsigned)h->checksum, h->length > size ? "table truncated" : h->checksum_ok ? "ok" : "bad",
                        h->oem_id, h->oem_table_id, (unsigned)h->oem_revision, h->creator_id, (unsigned)h->creator_revision)) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    if (h->length > size && !xx_buf_appendf(out, "; truncated: %llu of %u bytes\n", (unsigned long long)size, (unsigned)h->length)) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    if (!put_db(out, l->listing_flags, address, data, XXBYTE_AML_TABLE_HEADER_SIZE, 0)) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    if (!h->has_aml) {
        if (!xx_buf_appendf(out, "; %s is not a definition block: %llu bytes of data\n", h->signature, (unsigned long long)(length - XXBYTE_AML_TABLE_HEADER_SIZE)) ||
            !put_db(out, l->listing_flags, address + XXBYTE_AML_TABLE_HEADER_SIZE, data + XXBYTE_AML_TABLE_HEADER_SIZE, length - XXBYTE_AML_TABLE_HEADER_SIZE, 0)) {
            return XXBYTE_STATUS_OUT_OF_MEMORY;
        }
        return XXBYTE_STATUS_OK;
    }
    return aml_list_terms(l, data + XXBYTE_AML_TABLE_HEADER_SIZE, length - XXBYTE_AML_TABLE_HEADER_SIZE, address + XXBYTE_AML_TABLE_HEADER_SIZE);
}

/* Is the table header at data[0] one to list as a table? */
static int aml_table_at(const uint8_t *data, size_t size, xxbyte_aml_table_header *h)
{
    if (xxbyte_aml_table_header_read(data, size, h) != XXBYTE_STATUS_OK) {
        return 0;
    }
    return h->length <= size || h->has_aml;
}

static xxbyte_status aml_list_binary(aml_listing *l, const uint8_t *data, size_t size)
{
    xxbyte_aml_table_header h;
    size_t at = 0;
    unsigned tables = 0;

    while (at < size && aml_table_at(data + at, size - at, &h)) {
        size_t length = h.length <= size - at ? h.length : size - at;
        xxbyte_status status = aml_list_table(l, data + at, size - at, at, &h);
        if (status != XXBYTE_STATUS_OK) {
            return status;
        }
        at += length;
        ++tables;
    }
    if (tables == 0) {
        if (!xx_buf_appendf(l->out, "; AML term list, %llu byte%s\n", (unsigned long long)size, size == 1 ? "" : "s")) {
            return XXBYTE_STATUS_OUT_OF_MEMORY;
        }
        return aml_list_terms(l, data, size, 0);
    }
    if (at < size && (!xx_buf_appendf(l->out, "; %llu byte%s after the last table\n", (unsigned long long)(size - at), size - at == 1 ? "" : "s") ||
                      !put_db(l->out, l->listing_flags, at, data + at, size - at, 0))) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    return XXBYTE_STATUS_OK;
}

/* --- acpidump text ------------------------------------------------------- */

static int aml_hex(uint8_t c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/* "SIGN @ 0x..." at line[0..n), or "RSD PTR @ 0x..." (the root pointer): the length of the name, 0 when it is no title. */
static size_t aml_dump_title(const uint8_t *line, size_t n)
{
    if (n >= 9 && line[4] == ' ' && line[5] == '@' && line[6] == ' ' && line[7] == '0' && line[8] == 'x' && line[0] > 0x20 && line[0] < 0x7F) {
        return 4;
    }
    if (n >= 12 && memcmp(line, "RSD PTR @ 0x", 12) == 0) {
        return 7;
    }
    return 0;
}

/* The bytes of a "  0010: 54 45 ...  text" line; -1 when it is not one. */
static int aml_dump_line(const uint8_t *line, size_t n, uint8_t bytes[16])
{
    size_t at = 0, digits = 0;
    int count = 0;

    while (at < n && (line[at] == ' ' || line[at] == '\t')) {
        ++at;
    }
    while (at < n && aml_hex(line[at]) >= 0) {
        ++at;
        ++digits;
    }
    if (digits == 0 || at >= n || line[at] != ':') {
        return -1;
    }
    ++at;
    while (count < 16 && n - at >= 3 && line[at] == ' ' && aml_hex(line[at + 1]) >= 0 && aml_hex(line[at + 2]) >= 0 &&
           (n - at == 3 || line[at + 3] == ' ' || line[at + 3] == '\r')) {
        bytes[count++] = (uint8_t)(aml_hex(line[at + 1]) << 4 | aml_hex(line[at + 2]));
        at += 3;
    }
    return count;
}

/* Is the file the text of acpidump: its first non-blank line a table title? */
static int aml_is_dump_text(const uint8_t *data, size_t size)
{
    size_t at = 0;

    while (at < size && (data[at] == ' ' || data[at] == '\t' || data[at] == '\r' || data[at] == '\n')) {
        ++at;
    }
    return aml_dump_title(data + at, size - at) != 0;
}

static xxbyte_status aml_list_dump_text(aml_listing *l, const uint8_t *data, size_t size)
{
    uint8_t *table = NULL;
    size_t capacity = 0, count = 0, at = 0;
    char title[8] = "";
    int have = 0;
    xxbyte_status status = XXBYTE_STATUS_OK;

    for (;;) {
        const uint8_t *line = data + at;
        size_t n = 0;
        size_t is_title;
        int got = -1;
        uint8_t bytes[16];

        while (at + n < size && data[at + n] != '\n') {
            ++n;
        }
        is_title = at < size ? aml_dump_title(line, n) : 0;
        if (at < size && !is_title) {
            got = aml_dump_line(line, n, bytes);
        }
        if (at >= size || is_title) {
            if (have) { /* the table collected so far */
                xxbyte_aml_table_header h;
                if (!xx_buf_appendf(l->out, "; acpidump table \"%s\", %llu byte%s\n", title, (unsigned long long)count, count == 1 ? "" : "s")) {
                    status = XXBYTE_STATUS_OUT_OF_MEMORY;
                } else if (count != 0 && aml_table_at(table, count, &h)) {
                    status = aml_list_table(l, table, count, 0, &h);
                    if (status == XXBYTE_STATUS_OK && h.length < count &&
                        (!xx_buf_appendf(l->out, "; %llu byte%s after the table\n", (unsigned long long)(count - h.length), count - h.length == 1 ? "" : "s") ||
                         !put_db(l->out, l->listing_flags, h.length, table + h.length, count - h.length, 0))) {
                        status = XXBYTE_STATUS_OUT_OF_MEMORY;
                    }
                } else if (!put_db(l->out, l->listing_flags, 0, table, count, 0)) {
                    status = XXBYTE_STATUS_OUT_OF_MEMORY;
                }
                if (status != XXBYTE_STATUS_OK) {
                    break;
                }
            }
            if (at >= size) {
                break;
            }
            aml_copy_text(title, line, is_title);
            have = 1;
            count = 0;
        } else if (got > 0 && have) {
            if (count + (size_t)got > capacity) {
                size_t wanted = capacity != 0 ? capacity * 2 : 4096;
                uint8_t *grown = (uint8_t *)xx_mem_realloc(table, wanted);
                if (grown == NULL) {
                    status = XXBYTE_STATUS_OUT_OF_MEMORY;
                    break;
                }
                table = grown;
                capacity = wanted;
            }
            memcpy(table + count, bytes, (size_t)got);
            count += (size_t)got;
        }
        at += n + (at + n < size ? 1u : 0u);
    }
    xx_mem_free(table);
    return status;
}

xxbyte_status xxbyte_aml_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    aml_listing l;
    xxbyte_status status;

    if (out == NULL || (data == NULL && size != 0)) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    if (mode != XXBYTE_MODE_AUTO && mode != XXBYTE_AML_MODE_DEFAULT) {
        return XXBYTE_STATUS_UNSUPPORTED_MODE;
    }
    if (size == 0) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    memset(&l, 0, sizeof(l));
    l.out = out;
    l.listing_flags = listing_flags;
    l.format_flags = (listing_flags & XXBYTE_LISTING_UPPERCASE) != 0 ? XXBYTE_FORMAT_UPPERCASE : XXBYTE_FORMAT_DEFAULT;
    status = aml_is_dump_text(data, size) ? aml_list_dump_text(&l, data, size) : aml_list_binary(&l, data, size);
    if (status == XXBYTE_STATUS_OK && (l.failed || !xx_buf_ok(out))) {
        status = XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    return status;
}

#endif
