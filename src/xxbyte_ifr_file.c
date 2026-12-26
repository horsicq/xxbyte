/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * IFR containers: an HII package list (UEFI 2.10, 33.3.1), a single forms
 * package, or a raw opcode stream; string packages (33.3.6) supply the
 * texts of the string ids.
 */

#include "xxbyte_ifr_internal.h"

#if XXBYTE_USE_IFR

#include "xxbyte/xxbyte_xxfc.h"

#include <xxfclib/memory/xx_memory.h>

#define BYTES_PER_ROW 12u
#define BYTES_COLUMN (BYTES_PER_ROW * 3u - 1u)
#define MAX_INDENT 16u
#define STRING_COMMENT_LIMIT 64u
#define STRING_LIST_LIMIT 256u
#define STRING_DUPLICATE_LIMIT 32u /* a duplicate block is 3 bytes: its text is listed short */

#define PACKAGE_FORMS 0x02u
#define PACKAGE_STRINGS 0x04u
#define PACKAGE_END 0xDFu

/* One string of a string package: text bytes at offset (without the
 * terminator). */
typedef struct ifr_string {
    uint32_t id;
    uint32_t offset;
    uint32_t size;
    uint8_t ucs2;
    uint8_t duplicate; /* named by a duplicate block */
} ifr_string;

/* The strings of a package that have a text, by ascending id. The table
 * holds one entry per string, not one per id: skip blocks cost nothing. */
typedef struct ifr_strings {
    const uint8_t *data; /* the package */
    ifr_string *table;   /* NULL when there is none */
    uint32_t count;      /* entries */
} ifr_strings;

/* The entry of a string id among table[0 .. count), or NULL. */
static const ifr_string *find_string(const ifr_string *table, uint32_t count, uint32_t id)
{
    uint32_t low = 0, high = count;

    while (low < high) {
        uint32_t middle = low + (high - low) / 2u;
        if (table[middle].id == id) {
            return &table[middle];
        }
        if (table[middle].id < id) {
            low = middle + 1u;
        } else {
            high = middle;
        }
    }
    return NULL;
}

static const char *package_type_name(uint32_t type)
{
    switch (type) {
        case 0x00:
            return "all";
        case 0x01:
            return "guid";
        case 0x02:
            return "forms";
        case 0x04:
            return "strings";
        case 0x05:
            return "fonts";
        case 0x06:
            return "images";
        case 0x07:
            return "simple fonts";
        case 0x08:
            return "device path";
        case 0x09:
            return "keyboard layout";
        case 0x0A:
            return "animations";
        case 0xDF:
            return "end";
        default:
            return type >= 0xE0u ? "system" : "unknown";
    }
}

static uint32_t u24le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
}

/* The length of the NUL-terminated text at data[at .. size), or SIZE_MAX
 * when it is not terminated. */
static size_t text_length(const uint8_t *data, size_t size, size_t at, int ucs2)
{
    size_t i;

    if (ucs2) {
        for (i = at; i + 2u <= size; i += 2u) {
            if (data[i] == 0 && data[i + 1u] == 0) {
                return i - at;
            }
        }
    } else {
        for (i = at; i < size; ++i) {
            if (data[i] == 0) {
                return i - at;
            }
        }
    }
    return SIZE_MAX;
}

/*
 * Walks the string blocks of the string package pkg[0 .. size). With
 * table not NULL fills table[0 .. capacity) with the strings in id order.
 * Returns the number of entries (with table NULL an upper bound: every
 * duplicate block is counted); stops quietly at damage.
 */
static uint32_t walk_strings(const uint8_t *pkg, size_t size, ifr_string *table, uint32_t capacity)
{
    size_t at;
    uint32_t id = 1;
    uint32_t entries = 0;

    if (size < 47u) {
        return 0;
    }
    at = xxbyte_u32le(pkg + 8);
    if (at < 47u || at >= size) {
        return 0;
    }
    while (at < size && id <= 0xFFFFu) {
        uint8_t type = pkg[at];
        size_t header;
        uint32_t count = 1;
        int ucs2;

        if (type == 0x00) {
            break;
        }
        if (type >= 0x10 && type <= 0x17) {
            ucs2 = type >= 0x14;
            header = 1u + ((type & 1u) ? 1u : 0u); /* font identifier */
            if (type & 2u) {                       /* string count */
                if (size - at < header + 2u) {
                    break;
                }
                count = xxbyte_u16le(pkg + at + header);
                header += 2u;
            }
            if (size - at < header) {
                break;
            }
            at += header;
            for (; count != 0 && id <= 0xFFFFu; --count, ++id) {
                size_t length = text_length(pkg, size, at, ucs2);
                if (length == SIZE_MAX) {
                    return entries;
                }
                if (table != NULL && entries < capacity) {
                    table[entries].id = id;
                    table[entries].offset = (uint32_t)at;
                    table[entries].size = (uint32_t)length;
                    table[entries].ucs2 = (uint8_t)ucs2;
                    table[entries].duplicate = 0;
                }
                ++entries;
                at += length + (ucs2 ? 2u : 1u);
            }
            if (count != 0) {
                break;
            }
        } else if (type == 0x20) { /* duplicate */
            uint32_t other;
            if (size - at < 3u) {
                break;
            }
            other = xxbyte_u16le(pkg + at + 1u);
            if (table == NULL) {
                ++entries;
            } else if (entries < capacity && other < id) {
                const ifr_string *source = find_string(table, entries, other);
                if (source != NULL) {
                    table[entries] = *source;
                    table[entries].id = id;
                    table[entries].duplicate = 1;
                    ++entries;
                }
            }
            ++id;
            at += 3u;
        } else if (type == 0x21) { /* skip2 */
            if (size - at < 3u) {
                break;
            }
            id += xxbyte_u16le(pkg + at + 1u);
            at += 3u;
        } else if (type == 0x22) { /* skip1 */
            if (size - at < 2u) {
                break;
            }
            id += pkg[at + 1u];
            at += 2u;
        } else if (type >= 0x30 && type <= 0x32) { /* ext1, ext2, ext4: type, type2, length */
            size_t width = type == 0x30 ? 1u : type == 0x31 ? 2u : 4u;
            size_t length;
            if (size - at < 2u + width) {
                break;
            }
            length = width == 1u ? pkg[at + 2u] : width == 2u ? xxbyte_u16le(pkg + at + 2u) : xxbyte_u32le(pkg + at + 2u);
            if (length < 2u + width || length > size - at) {
                break;
            }
            at += length;
        } else {
            break;
        }
    }
    return entries;
}

static void strings_free(ifr_strings *s)
{
    xx_mem_free(s->table);
    s->table = NULL;
    s->count = 0;
}

/* Returns 0 only when out of memory. */
static int strings_load(ifr_strings *s, const uint8_t *pkg, size_t size)
{
    uint32_t count = walk_strings(pkg, size, NULL, 0);

    s->data = pkg;
    s->table = NULL;
    s->count = 0;
    if (count == 0) {
        return 1;
    }
    s->table = (ifr_string *)xx_mem_alloc((size_t)count * sizeof(ifr_string));
    if (s->table == NULL) {
        return 0;
    }
    memset(s->table, 0, (size_t)count * sizeof(ifr_string));
    s->count = walk_strings(pkg, size, s->table, count);
    return 1;
}

/* Appends the text of one string, quoted, at most limit characters. */
static int put_string(xx_buf_t *out, const ifr_strings *s, const ifr_string *e, uint32_t limit)
{
    const uint8_t *p = s->data + e->offset;
    uint32_t step = e->ucs2 ? 2u : 1u;
    uint32_t i;
    uint32_t shown = 0;

    if (!xx_buf_append_char(out, '"')) {
        return 0;
    }
    for (i = 0; i + step <= e->size; i += step, ++shown) {
        uint32_t c = e->ucs2 ? xxbyte_u16le(p + i) : p[i];
        int ok;
        if (shown == limit) {
            return xx_buf_append_str(out, "...\"") ? 1 : 0;
        }
        if (c == '"' || c == '\\') {
            ok = xx_buf_appendf(out, "\\%c", (int)c);
        } else if (c >= 0x20 && c < 0x7F) {
            ok = xx_buf_append_char(out, (char)c);
        } else if (!e->ucs2 || c < 0x20 || c == 0x7F) {
            ok = xx_buf_appendf(out, "\\x%02X", (unsigned)c);
        } else if (c < 0x800u) {
            ok = xx_buf_append_char(out, (char)(0xC0u | (c >> 6))) && xx_buf_append_char(out, (char)(0x80u | (c & 0x3Fu)));
        } else if (c >= 0xD800u && c <= 0xDFFFu) {
            ok = xx_buf_appendf(out, "\\u%04X", (unsigned)c);
        } else {
            ok = xx_buf_append_char(out, (char)(0xE0u | (c >> 12))) && xx_buf_append_char(out, (char)(0x80u | ((c >> 6) & 0x3Fu))) &&
                 xx_buf_append_char(out, (char)(0x80u | (c & 0x3Fu)));
        }
        if (!ok) {
            return 0;
        }
    }
    return xx_buf_append_char(out, '"') ? 1 : 0;
}

static int put_prefix(xx_buf_t *out, uint32_t listing_flags, uint64_t address, const uint8_t *bytes, size_t count)
{
    size_t i;
    size_t width = 0;

    if ((listing_flags & XXBYTE_LISTING_NO_ADDRESS) == 0 && !xx_buf_appendf(out, "%08llX  ", (unsigned long long)address)) {
        return 0;
    }
    if ((listing_flags & XXBYTE_LISTING_NO_BYTES) != 0) {
        return 1;
    }
    for (i = 0; i < count && i < BYTES_PER_ROW; ++i) {
        if (!xx_buf_appendf(out, i == 0 ? "%02X" : " %02X", bytes[i])) {
            return 0;
        }
        width += i == 0 ? 2u : 3u;
    }
    while (width < BYTES_COLUMN + 2u) {
        if (!xx_buf_append_char(out, ' ')) {
            return 0;
        }
        ++width;
    }
    return 1;
}

/* The bytes after the first row, on lines of their own. */
static int put_more_bytes(xx_buf_t *out, uint32_t listing_flags, uint64_t address, const uint8_t *bytes, size_t count)
{
    size_t i;

    if ((listing_flags & XXBYTE_LISTING_NO_BYTES) != 0) {
        return 1;
    }
    for (i = BYTES_PER_ROW; i < count; ++i) {
        if (i % BYTES_PER_ROW == 0) {
            if ((listing_flags & XXBYTE_LISTING_NO_ADDRESS) == 0 && !xx_buf_appendf(out, "%08llX  ", (unsigned long long)(address + i))) {
                return 0;
            }
            if (!xx_buf_appendf(out, "%02X", bytes[i])) {
                return 0;
            }
        } else if (!xx_buf_appendf(out, " %02X", bytes[i])) {
            return 0;
        }
        if ((i + 1u) % BYTES_PER_ROW == 0 || i + 1u == count) {
            if (!xx_buf_append_char(out, '\n')) {
                return 0;
            }
        }
    }
    return 1;
}

static int put_indent(xx_buf_t *out, uint32_t depth)
{
    uint32_t i;

    for (i = 0; i < depth && i < MAX_INDENT; ++i) {
        if (!xx_buf_append_str(out, "  ")) {
            return 0;
        }
    }
    return 1;
}

static const char *known_guid(const uint8_t *p)
{
    static const uint8_t tiano[16] = {0x35, 0x17, 0x0B, 0x0F, 0xA0, 0x87, 0x93, 0x41, 0xB2, 0x66, 0x53, 0x8C, 0x38, 0xAF, 0x48, 0xCE};
    static const uint8_t framework[16] = {0x1A, 0x5D, 0xCA, 0x31, 0x11, 0xD5, 0x31, 0x49, 0xB7, 0x82, 0xAE, 0x6B, 0x2B, 0x17, 0x8C, 0xD7};
    static const uint8_t bit_varstore[16] = {0x8B, 0xD6, 0xDD, 0x82, 0x63, 0x91, 0x87, 0x41, 0x9B, 0x27, 0x20, 0xA8, 0xFD, 0x60, 0xA7, 0x1D};

    if (memcmp(p, tiano, 16) == 0) {
        return "EDK II Tiano extension";
    }
    if (memcmp(p, framework, 16) == 0) {
        return "EDK II Framework extension";
    }
    if (memcmp(p, bit_varstore, 16) == 0) {
        return "EDK II bit varstore";
    }
    return NULL;
}

/* The "; name="text", ..." comment of an opcode. */
static int put_comment(xx_buf_t *out, const uint8_t *code, const ifr_strings *strings)
{
    xxbyte_ifr_parsed p;
    uint32_t i;
    int any = 0;

    if (xxbyte_ifr_parse(code, (size_t)(code[1] & 0x7Fu), &p) != XXBYTE_STATUS_OK) {
        return 1;
    }
    if (p.id == XXBYTE_IFR_OPCODE_GUID && p.field_count != 0) {
        const char *name = known_guid(code + p.fields[0].offset);
        if (name != NULL) {
            return xx_buf_appendf(out, "  ; %s", name) ? 1 : 0;
        }
    }
    if (strings == NULL || strings->table == NULL) {
        return 1;
    }
    for (i = 0; i < p.field_count; ++i) {
        const xxbyte_ifr_field *f = &p.fields[i];
        const ifr_string *e;
        uint32_t j;
        if (f->type != 's' || f->value == 0) {
            continue;
        }
        e = find_string(strings->table, strings->count, (uint32_t)f->value);
        if (e == NULL) {
            continue;
        }
        if (!xx_buf_append_str(out, any ? ", " : "  ; ")) {
            return 0;
        }
        for (j = 0; j < f->name_size; ++j) {
            if (!xx_buf_append_char(out, f->name[j])) {
                return 0;
            }
        }
        if (!xx_buf_append_char(out, '=') || !put_string(out, strings, e, STRING_COMMENT_LIMIT)) {
            return 0;
        }
        any = 1;
    }
    return 1;
}

static int put_db(xx_buf_t *out, const uint8_t *bytes, size_t count)
{
    size_t i;

    if (!xx_buf_append_str(out, "db")) {
        return 0;
    }
    for (i = 0; i < count; ++i) {
        if (!xx_buf_appendf(out, i == 0 ? " 0x%02X" : ", 0x%02X", bytes[i])) {
            return 0;
        }
    }
    return 1;
}

/* Lists the opcode stream data[begin .. end). */
static xxbyte_status list_stream(const uint8_t *data, size_t begin, size_t end, uint32_t listing_flags, const ifr_strings *strings, xx_buf_t *out)
{
    uint32_t format_flags = XXBYTE_FORMAT_DEFAULT;
    size_t at = begin;
    uint32_t depth = 0;

    if ((listing_flags & XXBYTE_LISTING_UPPERCASE) != 0) {
        format_flags |= XXBYTE_FORMAT_UPPERCASE;
    }
    if ((listing_flags & XXBYTE_LISTING_EXACT) != 0) {
        format_flags |= XXBYTE_FORMAT_EXACT;
    }
    while (at < end) {
        xxbyte_instruction insn;
        const uint8_t *code = data + at;
        size_t left = end - at;
        size_t n;
        int opens;

        if (xxbyte_decode(XXBYTE_FAMILY_IFR, XXBYTE_IFR_MODE_DEFAULT, code, left, at, &insn) == XXBYTE_STATUS_OK) {
            n = insn.size;
            opens = (code[1] & 0x80u) != 0;
            if (insn.opcode == XXBYTE_IFR_OPCODE_END && depth != 0) {
                --depth;
            }
            if (!put_prefix(out, listing_flags, at, code, n) || !put_indent(out, depth) || !xxbyte_format_buf(&insn, format_flags, NULL, NULL, out) ||
                !put_comment(out, code, strings)) {
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
        } else {
            /* keep the opcode framing when the header allows it */
            n = left >= 2u ? (size_t)(code[1] & 0x7Fu) : 1u;
            opens = 0;
            if (n >= 2u && n <= left) {
                opens = (code[1] & 0x80u) != 0;
            } else if (n > left && code[0] >= XXBYTE_IFR_OPCODE_FIRST && code[0] <= XXBYTE_IFR_OPCODE_LAST) {
                n = left; /* a known opcode cut short */
            } else {
                n = 1u;
            }
            if (!put_prefix(out, listing_flags, at, code, n) || !put_indent(out, depth) || !put_db(out, code, n)) {
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
        }
        if (!xx_buf_append_char(out, '\n') || !put_more_bytes(out, listing_flags, at, code, n)) {
            return XXBYTE_STATUS_OUT_OF_MEMORY;
        }
        if (opens && depth != 0xFFFFFFFFu) {
            ++depth;
        }
        at += n;
    }
    if (depth != 0 && !xx_buf_appendf(out, "; %u unclosed scope%s\n", (unsigned)depth, depth == 1 ? "" : "s")) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    return xx_buf_ok(out) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
}

/* The language of a string package ("" when it has none in bounds). */
static void package_language(const uint8_t *pkg, size_t size, char language[32])
{
    size_t i;

    language[0] = '\0';
    if (size < 47u) {
        return;
    }
    for (i = 0; i < 31u && 46u + i < size && pkg[46u + i] != 0; ++i) {
        language[i] = pkg[46u + i] >= 0x20 && pkg[46u + i] < 0x7F && pkg[46u + i] != '"' ? (char)pkg[46u + i] : '?';
    }
    language[i] = '\0';
}

static xxbyte_status list_strings(const uint8_t *pkg, size_t size, xx_buf_t *out)
{
    ifr_strings s;
    uint32_t i;

    if (!strings_load(&s, pkg, size)) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    for (i = 0; i < s.count; ++i) {
        const ifr_string *e = &s.table[i];
        if (!xx_buf_appendf(out, ";   0x%04X ", (unsigned)e->id) || !put_string(out, &s, e, e->duplicate ? STRING_DUPLICATE_LIMIT : STRING_LIST_LIMIT) || !xx_buf_append_char(out, '\n')) {
            strings_free(&s);
            return XXBYTE_STATUS_OUT_OF_MEMORY;
        }
    }
    strings_free(&s);
    return XXBYTE_STATUS_OK;
}

static int known_package_type(uint32_t type)
{
    return type <= 0x0Au ? type != 0x03u : type >= PACKAGE_END;
}

/*
 * 2 when data is a whole HII package list: the packages after the header
 * chain up to an end package or to the length of the list. 1 when the
 * chain runs off the end of the file after at least one whole package (a
 * list cut short). 0 otherwise.
 */
static int is_package_list(const uint8_t *data, size_t size)
{
    size_t total;
    size_t at = 20u;

    if (size < 24u) {
        return 0;
    }
    total = xxbyte_u32le(data + 16);
    if (total < 24u) {
        return 0;
    }
    for (;;) {
        size_t length;
        if (at == total) {
            return 2;
        }
        if (total - at < 4u) {
            return 0;
        }
        if (size - at < 4u) {
            return at > 20u;
        }
        length = u24le(data + at);
        if (length < 4u || length > total - at || !known_package_type(data[at + 3u])) {
            return 0;
        }
        if (length > size - at) {
            return at > 20u;
        }
        if (data[at + 3u] == PACKAGE_END) {
            return 2;
        }
        at += length;
        if (at == size) {
            return 1;
        }
    }
}

static xxbyte_status list_package_list(const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    size_t total = xxbyte_u32le(data + 16);
    size_t at;
    size_t strings_at = 0;
    size_t strings_size = 0;
    uint32_t index = 0;
    int truncated = 0;
    int ended = 0;
    ifr_strings strings;
    xxbyte_status status = XXBYTE_STATUS_OK;

    if (total > size) {
        total = size;
        truncated = 1;
    }
    /* the string package for the comments: "en-US", else the first */
    for (at = 20u; total - at >= 4u;) {
        size_t length = u24le(data + at);
        uint32_t type = data[at + 3u];
        if (length < 4u || type == PACKAGE_END) {
            break;
        }
        if (length > total - at) {
            length = total - at;
        }
        if (type == PACKAGE_STRINGS) {
            char language[32];
            package_language(data + at, length, language);
            if (strings_size == 0 || strcmp(language, "en-US") == 0) {
                int first = strings_size == 0;
                strings_at = at;
                strings_size = length;
                if (!first) {
                    break;
                }
            }
        }
        at += length;
    }
    strings.data = NULL;
    strings.table = NULL;
    strings.count = 0;
    if (strings_size != 0 && !strings_load(&strings, data + strings_at, strings_size)) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    if (!xx_buf_append_str(out, "; HII package list ") || !xxbyte_ifr_put_guid(out, data) ||
        !xx_buf_appendf(out, ", length 0x%X%s\n", (unsigned)xxbyte_u32le(data + 16), truncated ? " (truncated)" : "")) {
        strings_free(&strings);
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    for (at = 20u; at < total && !ended; ++index) {
        size_t length;
        uint32_t type;
        int cut = 0;

        if (total - at < 4u) {
            truncated = 1;
            break;
        }
        length = u24le(data + at);
        type = data[at + 3u];
        if (length < 4u) {
            if (!xx_buf_appendf(out, "; package %u at 0x%llX: bad length 0x%X\n", (unsigned)index, (unsigned long long)at, (unsigned)length)) {
                status = XXBYTE_STATUS_OUT_OF_MEMORY;
            } else {
                status = XXBYTE_STATUS_INVALID_INSTRUCTION;
            }
            break;
        }
        if (length > total - at) {
            length = total - at;
            cut = 1;
            truncated = 1;
        }
        if (!xx_buf_appendf(out, "; package %u at 0x%llX: type 0x%02X (%s), length 0x%X%s", (unsigned)index, (unsigned long long)at, (unsigned)type,
                            package_type_name(type), (unsigned)u24le(data + at), cut ? " (truncated)" : "")) {
            status = XXBYTE_STATUS_OUT_OF_MEMORY;
            break;
        }
        if (type == PACKAGE_STRINGS) {
            char language[32];
            package_language(data + at, length, language);
            if (!xx_buf_appendf(out, ", language \"%s\"", language)) {
                status = XXBYTE_STATUS_OUT_OF_MEMORY;
                break;
            }
        }
        if (!xx_buf_append_char(out, '\n')) {
            status = XXBYTE_STATUS_OUT_OF_MEMORY;
            break;
        }
        if (type == PACKAGE_FORMS) {
            status = list_stream(data, at + 4u, at + length, listing_flags, &strings, out);
        } else if (type == PACKAGE_STRINGS) {
            status = list_strings(data + at, length, out);
        } else if (type == PACKAGE_END) {
            ended = 1;
        }
        if (status != XXBYTE_STATUS_OK) {
            break;
        }
        at += length;
    }
    strings_free(&strings);
    if (status != XXBYTE_STATUS_OK) {
        return status;
    }
    if (!xx_buf_ok(out)) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    return truncated ? XXBYTE_STATUS_TRUNCATED : XXBYTE_STATUS_OK;
}

xxbyte_status xxbyte_ifr_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    int kind;

    if (out == NULL || (data == NULL && size != 0)) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    if (mode != XXBYTE_MODE_AUTO && mode != XXBYTE_IFR_MODE_DEFAULT) {
        return XXBYTE_STATUS_UNSUPPORTED_MODE;
    }
    if (size >= 4u && data[3] == PACKAGE_FORMS && u24le(data) == size) {
        if (!xx_buf_appendf(out, "; HII forms package, length 0x%X\n", (unsigned)size)) {
            return XXBYTE_STATUS_OUT_OF_MEMORY;
        }
        return list_stream(data, 4u, size, listing_flags, NULL, out);
    }
    kind = is_package_list(data, size);
    if (kind == 1) {
        /* a cut list, unless the data reads as a stream that starts with a form set */
        xxbyte_ifr_parsed first;
        if (data[0] == 0x0Eu && xxbyte_ifr_parse(data, size, &first) == XXBYTE_STATUS_OK) {
            kind = 0;
        }
    }
    if (kind != 0) {
        return list_package_list(data, size, listing_flags, out);
    }
    if (!xx_buf_appendf(out, "; IFR opcode stream, %llu byte%s\n", (unsigned long long)size, size == 1 ? "" : "s")) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    return list_stream(data, 0, size, listing_flags, NULL, out);
}

#endif
