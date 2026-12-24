/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * SpiderMonkey stencil XDR reader and listing (xxbyte_disasm_file). The
 * layout below was found by compiling probe scripts with the reference js
 * shell (162.0.2) and reading the XDR buffers it produced; see
 * tools/spidermonkey/README.md for the method and docs in
 * include/xxbyte/xxbyte_spidermonkey.h.
 *
 *   u32 build id length, build id
 *   u32 content length, u32 content hash (HashBytes, 32-bit words)
 *   content:
 *     source: u8 flags (1 file name, 2 display URL, 4 source-map URL),
 *       the file name (u32 length + Latin-1), the URLs (u32 length +
 *       UTF-16), u32 start line, u32 start column, u8 source type
 *       (7 uncompressed UTF-16: u32 length + text; 8, 9 retrievable and 10
 *       missing: nothing)
 *     marker 0xD9C098D3
 *     atoms: u32 slots, u32 count, then per atom u32 slot, align 4,
 *       u32 hash, u32 length, u32 flags (bit 0 two-byte), the characters
 *     u8 can-lazily-parse, u32 function key, u8 wide, 7 counts (u32 when
 *       wide, else u8): scripts, GC things, scopes, script extras, regexps,
 *       BigInts, object literals
 *     marker 0x892C25EF, align, scopes (20 bytes each)
 *     marker 0x638C4FB3, scope data (per scope but With: header words, the
 *       first of which is the binding count, then the bindings)
 *     marker 0xB030C2AF, regexps (u32 atom, u32 flags)
 *     marker 0x4B24F449, BigInts (u32 length: 0 then an int64, else UTF-16
 *       source digits)
 *     marker 0x9AFAAE45, object literals (u8 kind, u32 properties, u32 code
 *       length, align when not empty, code)
 *     marker 0xAAD52687, u8 kind 0x8C single / 0x8D vector / 0x8E map, then
 *       0x21 0xAB 0x21; (count;) per entry ((map) u32 script,) u32 size,
 *       nothing more when 0, else align, u32 hash and the
 *       ImmutableScriptData bytes
 *     marker 0x1BD8F533, align, GC things (u32 each)
 *     marker 0x840458FF, align, scripts (20 bytes each)
 *     marker 0xA90E489D, align, script extras (36 bytes each)
 *     module metadata (modules only), marker 0x16DDA135 at the very end
 */

#include "xxbyte_spidermonkey_internal.h"

#if XXBYTE_USE_SPIDERMONKEY

#include "xxbyte/xxbyte_xxfc.h"

#include <xxfclib/memory/xx_memory.h>

#define SM_MARK_SOURCE 0xD9C098D3u
#define SM_MARK_SCOPES 0x892C25EFu
#define SM_MARK_NAMES 0x638C4FB3u
#define SM_MARK_REGEXP 0xB030C2AFu
#define SM_MARK_BIGINT 0x4B24F449u
#define SM_MARK_OBJLIT 0x9AFAAE45u
#define SM_MARK_SHARED 0xAAD52687u
#define SM_MARK_GCTHINGS 0x1BD8F533u
#define SM_MARK_SCRIPTS 0x840458FFu
#define SM_MARK_EXTRA 0xA90E489Du
#define SM_MARK_END 0x16DDA135u

#define SM_ISD_HEADER 33u
#define SM_TEXT_LIMIT 200u

typedef struct sm_rd {
    const uint8_t *d;
    size_t size, pos;
    xxbyte_status st;
} sm_rd;

typedef struct sm_atom {
    const uint8_t *chars;
    uint32_t length;
    int two_byte;
} sm_atom;

typedef struct sm_scope {
    uint32_t enclosing, frame_slot, env_slots, function;
    uint8_t kind, flags;
    uint32_t header[6];
    uint32_t header_count;
    const uint8_t *names;
    uint32_t name_count;
} sm_scope;

typedef struct sm_bigint {
    const uint8_t *chars;
    uint32_t length;
    int64_t value;
} sm_bigint;

typedef struct sm_objlit {
    uint8_t kind;
    uint32_t properties;
    const uint8_t *code;
    uint32_t length;
} sm_objlit;

typedef struct sm_shared {
    const uint8_t *isd;
    uint32_t size;
    uint32_t hash;
} sm_shared;

typedef struct sm_xdr {
    uint32_t mode;
    const uint8_t *data;
    size_t size;
    const uint8_t *build_id;
    uint32_t build_id_length;
    uint32_t content_length, content_hash, computed_hash;
    uint8_t source_flags, source_type;
    const uint8_t *file_name, *display_url, *map_url, *text;
    uint32_t file_name_length, display_url_length, map_url_length, text_length;
    uint32_t line, column;
    sm_atom *atoms;
    uint32_t atom_slots, atom_count;
    uint8_t lazy;
    uint32_t function_key;
    uint32_t counts[7];
    sm_scope *scopes;
    const uint8_t *regexps;
    sm_bigint *bigints;
    sm_objlit *objlits;
    uint8_t shared_kind;
    sm_shared *shared; /* one per script */
    uint32_t shared_entries;
    const uint8_t *gcthings, *scripts, *extras;
    const uint8_t *module;
    size_t module_size;
} sm_xdr;

enum { C_SCRIPTS, C_GCTHINGS, C_SCOPES, C_EXTRAS, C_REGEXPS, C_BIGINTS, C_OBJLITS };

static uint32_t rd16(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

uint32_t xxbyte_sm_hash_bytes(const uint8_t *data, size_t size)
{
    /* mozilla::AddToHash over 32-bit words, then the remaining bytes
       (sign-extended, as char is on x86) */
    uint32_t h = 0;
    size_t i = 0;
    for (; i + 4 <= size; i += 4) h = 0x9E3779B9u * (((h << 5) | (h >> 27)) ^ rd32(data + i));
    for (; i < size; ++i) h = 0x9E3779B9u * (((h << 5) | (h >> 27)) ^ (uint32_t)(int32_t)(int8_t)data[i]);
    return h;
}

static int need(sm_rd *r, size_t n)
{
    if (r->st != XXBYTE_STATUS_OK) return 0;
    if (n > r->size - r->pos) {
        r->st = XXBYTE_STATUS_TRUNCATED;
        return 0;
    }
    return 1;
}

static uint32_t u8(sm_rd *r)
{
    if (!need(r, 1)) return 0;
    return r->d[r->pos++];
}

static uint32_t u32(sm_rd *r)
{
    uint32_t v;
    if (!need(r, 4)) return 0;
    v = rd32(r->d + r->pos);
    r->pos += 4;
    return v;
}

static const uint8_t *raw(sm_rd *r, uint64_t n)
{
    const uint8_t *p;
    if (n > SIZE_MAX || !need(r, (size_t)n)) return NULL;
    p = r->d + r->pos;
    r->pos += (size_t)n;
    return p;
}

static void align4(sm_rd *r)
{
    size_t pad = (4u - (r->pos & 3u)) & 3u;
    if (need(r, pad)) r->pos += pad;
}

static void marker(sm_rd *r, uint32_t value)
{
    if (u32(r) != value && r->st == XXBYTE_STATUS_OK) r->st = XXBYTE_STATUS_INVALID_INSTRUCTION;
}

/* count elements of at least min_size bytes must fit in what is left */
static int plausible(sm_rd *r, uint64_t count, uint64_t min_size)
{
    if (r->st != XXBYTE_STATUS_OK) return 0;
    if (count * min_size > r->size - r->pos) {
        r->st = XXBYTE_STATUS_TRUNCATED;
        return 0;
    }
    return 1;
}

static void *alloc(sm_rd *r, uint64_t count, size_t size)
{
    void *p;
    if (r->st != XXBYTE_STATUS_OK) return NULL;
    if (!count) count = 1;
    p = xx_mem_calloc((size_t)count, size);
    if (!p) r->st = XXBYTE_STATUS_OUT_OF_MEMORY;
    return p;
}

/* header words of a scope kind's data, -1: no data, -2: unknown */
static int scope_words(uint8_t kind)
{
    switch (kind) {
        case 0: return 4;  /* function */
        case 1: return 2;  /* function body var */
        case 2:            /* lexical */
        case 3:            /* simple catch */
        case 4:            /* catch */
        case 5:            /* named lambda */
        case 6:            /* strict named lambda */
        case 7: return 4;  /* function lexical */
        case 8: return 3;  /* class body */
        case 9: return -1; /* with */
        case 12:           /* global */
        case 13: return 3; /* non-syntactic */
        case 14: return 6; /* module */
        default: return -2;
    }
}

static const char *scope_kind_name(uint8_t kind)
{
    static const char *const names[] = {"function", "function-body-var", "lexical", "simple-catch", "catch", "named-lambda", "strict-named-lambda",
                                        "function-lexical", "class-body", "with", "eval", "strict-eval", "global", "non-syntactic", "module"};
    return kind < sizeof(names) / sizeof(names[0]) ? names[kind] : "?";
}

static void sm_free(sm_xdr *x)
{
    xx_mem_free(x->atoms);
    xx_mem_free(x->scopes);
    xx_mem_free(x->bigints);
    xx_mem_free(x->objlits);
    xx_mem_free(x->shared);
}

static void read_isd(sm_rd *r, sm_xdr *x, uint32_t script)
{
    uint32_t size = u32(r);
    uint32_t hash;
    const uint8_t *p;
    if (r->st != XXBYTE_STATUS_OK || !size) return;
    align4(r);
    hash = u32(r);
    p = raw(r, size);
    if (!p) return;
    if (script >= x->counts[C_SCRIPTS] || x->shared[script].isd || size < SM_ISD_HEADER) {
        r->st = XXBYTE_STATUS_INVALID_INSTRUCTION;
        return;
    }
    x->shared[script].isd = p;
    x->shared[script].size = size;
    x->shared[script].hash = hash;
}

static xxbyte_status sm_parse(sm_xdr *x, uint32_t mode, const uint8_t *data, size_t size)
{
    sm_rd r;
    uint32_t i, n, wide;
    memset(x, 0, sizeof(*x));
    x->mode = mode;
    x->data = data;
    x->size = size;
    r.d = data;
    r.size = size;
    r.pos = 0;
    r.st = XXBYTE_STATUS_OK;

    x->build_id_length = u32(&r);
    if (r.st == XXBYTE_STATUS_OK && x->build_id_length > 256) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    x->build_id = raw(&r, x->build_id_length);
    x->content_length = u32(&r);
    x->content_hash = u32(&r);
    if (r.st != XXBYTE_STATUS_OK) return r.st;
    if (x->content_length != size - r.pos) return x->content_length > size - r.pos ? XXBYTE_STATUS_TRUNCATED : XXBYTE_STATUS_INVALID_INSTRUCTION;
    x->computed_hash = xxbyte_sm_hash_bytes(data + r.pos, x->content_length);

    /* source */
    x->source_flags = (uint8_t)u8(&r);
    if (x->source_flags & ~7u) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    if (x->source_flags & 1u) {
        x->file_name_length = u32(&r);
        x->file_name = raw(&r, x->file_name_length);
    }
    if (x->source_flags & 2u) {
        x->display_url_length = u32(&r);
        x->display_url = raw(&r, (uint64_t)x->display_url_length * 2u);
    }
    if (x->source_flags & 4u) {
        x->map_url_length = u32(&r);
        x->map_url = raw(&r, (uint64_t)x->map_url_length * 2u);
    }
    x->line = u32(&r);
    x->column = u32(&r);
    x->source_type = (uint8_t)u8(&r);
    if (r.st != XXBYTE_STATUS_OK) return r.st;
    if (x->source_type == 7) {
        x->text_length = u32(&r);
        x->text = raw(&r, (uint64_t)x->text_length * 2u);
    } else if (x->source_type != 8 && x->source_type != 9 && x->source_type != 10) {
        return x->source_type <= 6 ? XXBYTE_STATUS_UNSUPPORTED_FORMAT : XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    marker(&r, SM_MARK_SOURCE);

    /* atoms */
    x->atom_slots = u32(&r);
    x->atom_count = u32(&r);
    if (!plausible(&r, x->atom_count, 16) || x->atom_count > x->atom_slots) return r.st != XXBYTE_STATUS_OK ? r.st : XXBYTE_STATUS_INVALID_INSTRUCTION;
    if (!plausible(&r, x->atom_slots, 0) || x->atom_slots > 0x0FFFFFFFu) return r.st != XXBYTE_STATUS_OK ? r.st : XXBYTE_STATUS_INVALID_INSTRUCTION;
    x->atoms = (sm_atom *)alloc(&r, x->atom_slots, sizeof(sm_atom));
    for (i = 0; i < x->atom_count && r.st == XXBYTE_STATUS_OK; ++i) {
        uint32_t slot = u32(&r), length, flags;
        align4(&r);
        (void)u32(&r); /* hash */
        length = u32(&r);
        flags = u32(&r);
        if (r.st != XXBYTE_STATUS_OK) break;
        if (slot >= x->atom_slots || x->atoms[slot].chars) return XXBYTE_STATUS_INVALID_INSTRUCTION;
        x->atoms[slot].two_byte = (int)(flags & 1u);
        x->atoms[slot].length = length;
        x->atoms[slot].chars = raw(&r, (uint64_t)length * ((flags & 1u) ? 2u : 1u));
        if (!x->atoms[slot].chars && r.st == XXBYTE_STATUS_OK) x->atoms[slot].chars = data + r.pos; /* empty atom */
    }

    x->lazy = (uint8_t)u8(&r);
    x->function_key = u32(&r);
    wide = u8(&r);
    if (wide > 1) return r.st != XXBYTE_STATUS_OK ? r.st : XXBYTE_STATUS_INVALID_INSTRUCTION;
    for (i = 0; i < 7; ++i) x->counts[i] = wide ? u32(&r) : u8(&r);
    if (r.st != XXBYTE_STATUS_OK) return r.st;

    /* scopes */
    marker(&r, SM_MARK_SCOPES);
    n = x->counts[C_SCOPES];
    if (n) align4(&r);
    if (!plausible(&r, n, 20)) return r.st;
    x->scopes = (sm_scope *)alloc(&r, n, sizeof(sm_scope));
    for (i = 0; i < n && r.st == XXBYTE_STATUS_OK; ++i) {
        const uint8_t *p = raw(&r, 20);
        if (!p) break;
        x->scopes[i].enclosing = rd32(p);
        x->scopes[i].frame_slot = rd32(p + 4);
        x->scopes[i].env_slots = rd32(p + 8);
        x->scopes[i].function = rd32(p + 12);
        x->scopes[i].kind = p[16];
        x->scopes[i].flags = p[17];
    }
    marker(&r, SM_MARK_NAMES);
    for (i = 0; i < n && r.st == XXBYTE_STATUS_OK; ++i) {
        sm_scope *s = &x->scopes[i];
        int words = scope_words(s->kind);
        uint32_t w;
        if (words == -2) return XXBYTE_STATUS_UNSUPPORTED_FORMAT;
        if (words < 0) continue;
        s->header_count = (uint32_t)words;
        for (w = 0; w < (uint32_t)words; ++w) s->header[w] = u32(&r);
        s->name_count = s->header[0];
        s->names = raw(&r, (uint64_t)s->name_count * 4u);
    }

    marker(&r, SM_MARK_REGEXP);
    x->regexps = raw(&r, (uint64_t)x->counts[C_REGEXPS] * 8u);

    marker(&r, SM_MARK_BIGINT);
    n = x->counts[C_BIGINTS];
    if (!plausible(&r, n, 4)) return r.st;
    x->bigints = (sm_bigint *)alloc(&r, n, sizeof(sm_bigint));
    for (i = 0; i < n && r.st == XXBYTE_STATUS_OK; ++i) {
        uint32_t length = u32(&r);
        if (length) {
            x->bigints[i].length = length;
            x->bigints[i].chars = raw(&r, (uint64_t)length * 2u);
        } else {
            const uint8_t *p = raw(&r, 8);
            if (p) x->bigints[i].value = (int64_t)((uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32));
        }
    }

    marker(&r, SM_MARK_OBJLIT);
    n = x->counts[C_OBJLITS];
    if (!plausible(&r, n, 9)) return r.st;
    x->objlits = (sm_objlit *)alloc(&r, n, sizeof(sm_objlit));
    for (i = 0; i < n && r.st == XXBYTE_STATUS_OK; ++i) {
        x->objlits[i].kind = (uint8_t)u8(&r);
        x->objlits[i].properties = u32(&r);
        x->objlits[i].length = u32(&r);
        if (x->objlits[i].length) {
            align4(&r);
            x->objlits[i].code = raw(&r, x->objlits[i].length);
        }
    }

    /* bytecode */
    marker(&r, SM_MARK_SHARED);
    x->shared_kind = (uint8_t)u8(&r);
    if (r.st == XXBYTE_STATUS_OK && (u8(&r) != 0x21 || u8(&r) != 0xAB || u8(&r) != 0x21) && r.st == XXBYTE_STATUS_OK) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    /* every script has a 20-byte entry further on: bounds the allocation */
    if (!plausible(&r, x->counts[C_SCRIPTS], 20)) return r.st;
    x->shared = (sm_shared *)alloc(&r, x->counts[C_SCRIPTS], sizeof(sm_shared));
    if (r.st != XXBYTE_STATUS_OK) return r.st;
    if (x->shared_kind == 0x8C) {
        x->shared_entries = 1;
        read_isd(&r, x, 0);
    } else if (x->shared_kind == 0x8D || x->shared_kind == 0x8E) {
        n = u32(&r);
        if (!plausible(&r, n, 4)) return r.st;
        if (x->shared_kind == 0x8D && n > x->counts[C_SCRIPTS]) return XXBYTE_STATUS_INVALID_INSTRUCTION;
        x->shared_entries = n;
        for (i = 0; i < n && r.st == XXBYTE_STATUS_OK; ++i) read_isd(&r, x, x->shared_kind == 0x8E ? u32(&r) : i);
    } else if (r.st == XXBYTE_STATUS_OK) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }

    marker(&r, SM_MARK_GCTHINGS);
    if (x->counts[C_GCTHINGS]) align4(&r);
    x->gcthings = raw(&r, (uint64_t)x->counts[C_GCTHINGS] * 4u);
    marker(&r, SM_MARK_SCRIPTS);
    if (x->counts[C_SCRIPTS]) align4(&r);
    x->scripts = raw(&r, (uint64_t)x->counts[C_SCRIPTS] * 20u);
    marker(&r, SM_MARK_EXTRA);
    if (x->counts[C_EXTRAS]) align4(&r);
    x->extras = raw(&r, (uint64_t)x->counts[C_EXTRAS] * 36u);
    if (r.st != XXBYTE_STATUS_OK) return r.st;
    if (r.size - r.pos < 4) return XXBYTE_STATUS_TRUNCATED;
    x->module = data + r.pos;
    x->module_size = r.size - r.pos - 4;
    r.pos = r.size - 4;
    marker(&r, SM_MARK_END);
    if (r.st != XXBYTE_STATUS_OK) return r.st;
    /* every script's GC things must be inside the list */
    for (i = 0; i < x->counts[C_SCRIPTS]; ++i) {
        const uint8_t *s = x->scripts + 20u * i;
        uint64_t end = (uint64_t)rd32(s) + rd32(s + 4);
        if (end > x->counts[C_GCTHINGS]) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    return XXBYTE_STATUS_OK;
}

/* ---- text ---- */

static void put_utf8(xx_buf_t *out, uint32_t c)
{
    if (c < 0x80) {
        xx_buf_append_char(out, (char)c);
    } else if (c < 0x800) {
        xx_buf_append_char(out, (char)(0xC0 | (c >> 6)));
        xx_buf_append_char(out, (char)(0x80 | (c & 0x3F)));
    } else if (c < 0x10000) {
        xx_buf_append_char(out, (char)(0xE0 | (c >> 12)));
        xx_buf_append_char(out, (char)(0x80 | ((c >> 6) & 0x3F)));
        xx_buf_append_char(out, (char)(0x80 | (c & 0x3F)));
    } else {
        xx_buf_append_char(out, (char)(0xF0 | (c >> 18)));
        xx_buf_append_char(out, (char)(0x80 | ((c >> 12) & 0x3F)));
        xx_buf_append_char(out, (char)(0x80 | ((c >> 6) & 0x3F)));
        xx_buf_append_char(out, (char)(0x80 | (c & 0x3F)));
    }
}

/* a quoted string: chars are Latin-1 bytes or UTF-16LE units */
static void put_string(xx_buf_t *out, const uint8_t *chars, uint32_t length, int two_byte, uint32_t limit)
{
    uint32_t i;
    xx_buf_append_char(out, '"');
    for (i = 0; i < length && i < limit; ++i) {
        uint32_t c = two_byte ? rd16(chars + 2u * i) : chars[i];
        if (two_byte && c >= 0xD800 && c < 0xDC00 && i + 1 < length) {
            uint32_t lo = rd16(chars + 2u * (i + 1));
            if (lo >= 0xDC00 && lo < 0xE000) {
                put_utf8(out, 0x10000u + ((c - 0xD800u) << 10) + (lo - 0xDC00u));
                ++i;
                continue;
            }
        }
        if (c == '"' || c == '\\') {
            xx_buf_append_char(out, '\\');
            xx_buf_append_char(out, (char)c);
        } else if (c == '\n') {
            xx_buf_append_str(out, "\\n");
        } else if (c == '\t') {
            xx_buf_append_str(out, "\\t");
        } else if (c == '\r') {
            xx_buf_append_str(out, "\\r");
        } else if (c < 0x20 || c == 0x7F) {
            xx_buf_appendf(out, "\\x%02X", (unsigned)c);
        } else if (c >= 0xD800 && c < 0xE000) {
            xx_buf_appendf(out, "\\u%04X", (unsigned)c);
        } else {
            put_utf8(out, c);
        }
    }
    xx_buf_append_char(out, '"');
    if (length > limit) xx_buf_appendf(out, "... (%u characters)", (unsigned)length);
}

static const char static_chars[] = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ$_";

/* a TaggedParserAtomIndex */
static void put_atom(xx_buf_t *out, const sm_xdr *x, uint32_t atom)
{
    uint32_t tag = atom >> 28, sub = (atom >> 16) & 0xFFFu, low = atom & 0xFFFFu;
    if (atom == 0) {
        xx_buf_append_str(out, "<null>");
    } else if (tag == 1) {
        uint32_t index = atom & 0x0FFFFFFFu;
        if (index < x->atom_slots && x->atoms[index].chars) put_string(out, x->atoms[index].chars, x->atoms[index].length, x->atoms[index].two_byte, SM_TEXT_LIMIT);
        else xx_buf_appendf(out, "<atom %u>", (unsigned)index);
    } else if (tag == 2 && sub == 0) {
        const char *s = xxbyte_spidermonkey_well_known_atom(x->mode, low);
        if (s) put_string(out, (const uint8_t *)s, (uint32_t)strlen(s), 0, SM_TEXT_LIMIT);
        else xx_buf_appendf(out, "<well-known %u>", (unsigned)low);
    } else if (tag == 2 && sub == 1 && low < 256) {
        uint8_t c = (uint8_t)low;
        put_string(out, &c, 1, 0, 1);
    } else if (tag == 2 && sub == 2 && low < 64 * 64) {
        uint8_t c[2];
        c[0] = (uint8_t)static_chars[low >> 6];
        c[1] = (uint8_t)static_chars[low & 63];
        put_string(out, c, 2, 0, 2);
    } else if (tag == 2 && sub == 3 && low < 256) {
        xx_buf_appendf(out, "\"%u\"", (unsigned)low);
    } else {
        xx_buf_appendf(out, "<atom 0x%08X>", (unsigned)atom);
    }
}

static void put_function_name(xx_buf_t *out, const sm_xdr *x, uint32_t script)
{
    uint32_t atom;
    if (script >= x->counts[C_SCRIPTS]) {
        xx_buf_appendf(out, "#%u", (unsigned)script);
        return;
    }
    atom = rd32(x->scripts + 20u * script + 8);
    xx_buf_appendf(out, "#%u ", (unsigned)script);
    if (!script) xx_buf_append_str(out, "<top level>");
    else if (atom) put_atom(out, x, atom);
    else xx_buf_append_str(out, "<anonymous>");
}

static void put_bigint(xx_buf_t *out, const sm_xdr *x, uint32_t index)
{
    const sm_bigint *b;
    uint32_t i;
    if (index >= x->counts[C_BIGINTS]) {
        xx_buf_appendf(out, "<bigint %u>", (unsigned)index);
        return;
    }
    b = &x->bigints[index];
    if (!b->chars) {
        xx_buf_appendf(out, "%lldn", (long long)b->value);
        return;
    }
    for (i = 0; i < b->length && i < SM_TEXT_LIMIT; ++i) {
        uint32_t c = rd16(b->chars + 2u * i);
        if (c >= 0x20 && c < 0x7F) xx_buf_append_char(out, (char)c);
        else xx_buf_append_char(out, '?');
    }
    xx_buf_append_char(out, 'n');
}

static void put_regexp(xx_buf_t *out, const sm_xdr *x, uint32_t index)
{
    /* flag bits as the 162 shell stores them (probed with one regexp per flag) */
    static const struct {
        uint32_t bit;
        char letter;
    } letters[] = {{0x40, 'd'}, {0x02, 'g'}, {0x01, 'i'}, {0x04, 'm'}, {0x20, 's'}, {0x10, 'u'}, {0x80, 'v'}, {0x08, 'y'}};
    uint32_t flags, i, known = 0;
    if (index >= x->counts[C_REGEXPS]) {
        xx_buf_appendf(out, "<regexp %u>", (unsigned)index);
        return;
    }
    xx_buf_append_str(out, "regexp ");
    put_atom(out, x, rd32(x->regexps + 8u * index));
    flags = rd32(x->regexps + 8u * index + 4);
    xx_buf_append_str(out, " flags ");
    for (i = 0; i < sizeof(letters) / sizeof(letters[0]); ++i) {
        if (flags & letters[i].bit) xx_buf_append_char(out, letters[i].letter);
        known |= letters[i].bit;
    }
    if (!flags) xx_buf_append_str(out, "none");
    if (flags & ~known) xx_buf_appendf(out, " (0x%X)", (unsigned)flags);
}

/* a TaggedScriptThingIndex */
static void put_gcthing(xx_buf_t *out, const sm_xdr *x, uint32_t thing)
{
    uint32_t tag = thing >> 28, index = thing & 0x0FFFFFFFu;
    switch (tag) {
        case 1:
        case 2:
            xx_buf_append_str(out, "atom ");
            put_atom(out, x, thing);
            break;
        case 3:
            xx_buf_append_str(out, "bigint ");
            put_bigint(out, x, index);
            break;
        case 4: xx_buf_appendf(out, "object literal #%u", (unsigned)index); break;
        case 5: put_regexp(out, x, index); break;
        case 6:
            xx_buf_appendf(out, "scope #%u", (unsigned)index);
            if (index < x->counts[C_SCOPES]) xx_buf_appendf(out, " %s", scope_kind_name(x->scopes[index].kind));
            break;
        case 7:
            xx_buf_append_str(out, "function ");
            put_function_name(out, x, index);
            break;
        default:
            if (thing == 0) xx_buf_append_str(out, "null");
            else xx_buf_appendf(out, "thing 0x%08X", (unsigned)thing);
            break;
    }
}

static const char *objlit_kind(uint8_t kind)
{
    switch (kind) {
        case 0: return "array";
        case 2: return "object";
        case 3: return "shape";
        default: return "kind";
    }
}

static void put_objlit(xx_buf_t *out, const sm_xdr *x, uint32_t index)
{
    const sm_objlit *o = &x->objlits[index];
    uint32_t pos = 0, shown = 0;
    xx_buf_appendf(out, ";   %u: %s", (unsigned)index, objlit_kind(o->kind));
    if (strcmp(objlit_kind(o->kind), "kind") == 0) xx_buf_appendf(out, " %u", (unsigned)o->kind);
    xx_buf_appendf(out, ", %u properties:", (unsigned)o->properties);
    /* entries: u8 op, u32 key (atom, or element index for arrays), value */
    while (pos + 5 <= o->length && shown < 64) {
        uint8_t op = o->code[pos];
        uint32_t key = rd32(o->code + pos + 1);
        pos += 5;
        xx_buf_append_char(out, ' ');
        if (o->kind == 0) xx_buf_appendf(out, "[%u]", (unsigned)key);
        else put_atom(out, x, key);
        if (o->kind == 3 && op == 4) { /* a shape: keys only */
            ++shown;
            continue;
        }
        xx_buf_append_char(out, '=');
        if (op == 1 && pos + 8 <= o->length) {
            uint64_t v = (uint64_t)rd32(o->code + pos) | ((uint64_t)rd32(o->code + pos + 4) << 32);
            if ((v >> 32) == 0xFFF90000u) xx_buf_appendf(out, "%d", (int)(int32_t)(uint32_t)v);
            else {
                xx_buf_t *b = out;
                xxbyte_fmt f;
                f.out = b;
                f.flags = 0;
                f.resolver = NULL;
                f.context = NULL;
                xxbyte_sm_fmt_double(&f, v);
            }
            pos += 8;
        } else if (op == 2 && pos + 4 <= o->length) {
            put_atom(out, x, rd32(o->code + pos));
            pos += 4;
        } else if (op == 3) {
            xx_buf_append_str(out, "null");
        } else if (op == 4) {
            xx_buf_append_str(out, "undefined");
        } else if (op == 5) {
            xx_buf_append_str(out, "true");
        } else if (op == 6) {
            xx_buf_append_str(out, "false");
        } else {
            xx_buf_appendf(out, "<op %u>", (unsigned)op);
            break;
        }
        ++shown;
    }
    if (pos < o->length) xx_buf_appendf(out, " (+%u bytes)", (unsigned)(o->length - pos));
    xx_buf_append_char(out, '\n');
}

static void put_binding(xx_buf_t *out, const sm_xdr *x, uint32_t name)
{
    put_atom(out, x, name & 0x3FFFFFFFu);
    if (name & 0x40000000u) xx_buf_append_str(out, "(closed)");
    if (name & 0x80000000u) xx_buf_append_str(out, "(top-level-function)");
}

/* ---- per script ---- */

typedef struct sm_isd {
    uint32_t opt, code_length, main, nfixed, nslots, body_scope, ic_entries, fun_length, property_estimate, flags;
    const uint8_t *code, *notes;
    uint32_t note_length;
    const uint8_t *arrays[3]; /* resume offsets, scope notes, try notes */
    uint32_t array_bytes[3];
} sm_isd;

static int isd_parse(const uint8_t *p, uint32_t size, sm_isd *s)
{
    uint32_t idx[3], slots = 0, k, begin;
    memset(s, 0, sizeof(*s));
    if (size < SM_ISD_HEADER) return 0;
    s->opt = rd32(p);
    s->code_length = rd32(p + 4);
    s->main = rd32(p + 8);
    s->nfixed = rd32(p + 12);
    s->nslots = rd32(p + 16);
    s->body_scope = rd32(p + 20);
    s->ic_entries = rd32(p + 24);
    s->fun_length = rd16(p + 28);
    s->property_estimate = rd16(p + 30);
    s->flags = p[32];
    idx[0] = s->flags & 3u;
    idx[1] = (s->flags >> 2) & 3u;
    idx[2] = (s->flags >> 4) & 3u;
    for (k = 0; k < 3; ++k)
        if (idx[k] > slots) slots = idx[k];
    if ((s->flags & 0xC0u) || idx[1] < idx[0] || idx[2] < idx[1]) return 0;
    if (s->opt > size || s->opt < SM_ISD_HEADER + 4u * slots || s->code_length > s->opt - SM_ISD_HEADER - 4u * slots) return 0;
    s->code = p + SM_ISD_HEADER;
    s->notes = s->code + s->code_length;
    s->note_length = s->opt - 4u * slots - SM_ISD_HEADER - s->code_length;
    begin = s->opt;
    for (k = 0; k < 3; ++k) {
        uint32_t prev = k ? idx[k - 1] : 0, end;
        if (idx[k] == prev) {
            s->arrays[k] = p + begin;
            s->array_bytes[k] = 0;
            continue;
        }
        end = rd32(p + s->opt - 4u * idx[k]);
        if (end < begin || end > size) return 0;
        s->arrays[k] = p + begin;
        s->array_bytes[k] = end - begin;
        begin = end;
    }
    if (s->array_bytes[0] % 4u || s->array_bytes[1] % 16u || s->array_bytes[2] % 16u) return 0;
    return 1;
}

typedef struct sm_listctx {
    const sm_xdr *x;
    uint32_t gc_offset, gc_length;
} sm_listctx;

static void put_prefix(xx_buf_t *out, uint32_t listing_flags, uint64_t address, const uint8_t *bytes, size_t size)
{
    size_t i, shown = size < 8 ? size : 8, width = 0;
    if (!(listing_flags & XXBYTE_LISTING_NO_ADDRESS)) xx_buf_appendf(out, "%08llX  ", (unsigned long long)address);
    if (listing_flags & XXBYTE_LISTING_NO_BYTES) return;
    for (i = 0; i < shown; ++i) {
        if (i + 1 == 8 && size > 8) {
            xx_buf_append_str(out, "..");
            width += 2;
            break;
        }
        xx_buf_appendf(out, i ? " %02X" : "%02X", bytes[i]);
        width += i ? 3 : 2;
    }
    while (width < 25) {
        xx_buf_append_char(out, ' ');
        ++width;
    }
}

static const char *try_kind(uint32_t kind)
{
    switch (kind) {
        case 0: return "catch";
        case 1: return "finally";
        case 2: return "for-in";
        case 3: return "destructuring";
        case 4: return "for-of";
        case 5: return "loop";
        default: return "kind";
    }
}

static void list_code(const sm_listctx *c, const sm_isd *s, uint32_t listing_flags, xx_buf_t *out)
{
    const sm_xdr *x = c->x;
    uint32_t pc = 0;
    uint32_t flags = (listing_flags & XXBYTE_LISTING_UPPERCASE) ? XXBYTE_FORMAT_UPPERCASE : 0;
    while (pc < s->code_length) {
        xxbyte_instruction insn;
        xxbyte_status st = xxbyte_decode(XXBYTE_FAMILY_SPIDERMONKEY, x->mode, s->code + pc, s->code_length - pc, pc, &insn);
        uint32_t i;
        if (st != XXBYTE_STATUS_OK) {
            put_prefix(out, listing_flags, pc, s->code + pc, 1);
            xx_buf_appendf(out, "db 0x%02X\n", s->code[pc]);
            ++pc;
            continue;
        }
        put_prefix(out, listing_flags, pc, s->code + pc, insn.size);
        xxbyte_format_buf(&insn, flags, NULL, NULL, out);
        for (i = 0; i < insn.operand_count; ++i) {
            const xxbyte_operand *o = &insn.operands[i];
            if (o->type != XXBYTE_OPERAND_INDEX || o->kind < XXBYTE_SPIDERMONKEY_INDEX_GCTHING || o->kind > XXBYTE_SPIDERMONKEY_INDEX_BIGINT) continue;
            xx_buf_append_str(out, "  ; ");
            if ((uint64_t)o->value < c->gc_length) put_gcthing(out, x, rd32(x->gcthings + 4u * (c->gc_offset + (uint32_t)o->value)));
            else xx_buf_append_str(out, "<no such GC thing>");
        }
        xx_buf_append_char(out, '\n');
        if (insn.group & XXBYTE_GROUP_SWITCH) {
            int64_t low = insn.operands[1].value, high = insn.operands[2].value, k;
            for (k = 0; low <= high && k <= high - low && k < 4096; ++k) {
                uint64_t e = (uint64_t)insn.operands[3].value + (uint64_t)k;
                if (e >= s->array_bytes[0] / 4u) {
                    xx_buf_appendf(out, ";           case %lld: <no resume offset %llu>\n", (long long)(low + k), (unsigned long long)e);
                    break;
                }
                xx_buf_appendf(out, ";           case %lld: 0x%04x\n", (long long)(low + k), (unsigned)rd32(s->arrays[0] + 4u * e));
            }
        }
        pc += insn.size;
    }
}

static void list_script(const sm_xdr *x, uint32_t index, uint32_t listing_flags, xx_buf_t *out)
{
    const uint8_t *sc = x->scripts + 20u * index;
    uint32_t gc_offset = rd32(sc), gc_length = rd32(sc + 4), lazy_scope = rd32(sc + 12);
    uint32_t fun_flags = rd16(sc + 16), flags = rd16(sc + 18), i;
    sm_listctx c;
    sm_isd s;
    xx_buf_append_str(out, "\n; script ");
    put_function_name(out, x, index);
    if (index < x->counts[C_EXTRAS]) {
        const uint8_t *e = x->extras + 36u * index;
        xx_buf_appendf(out, ": line %u column %u, source %u..%u (text %u..%u), %u args, immutable flags 0x%08X", (unsigned)rd32(e + 20), (unsigned)rd32(e + 24),
                       (unsigned)rd32(e + 4), (unsigned)rd32(e + 8), (unsigned)rd32(e + 12), (unsigned)rd32(e + 16), (unsigned)rd16(e + 32), (unsigned)rd32(e));
        if (rd32(e + 28)) xx_buf_appendf(out, ", member initializers 0x%08X", (unsigned)rd32(e + 28));
    }
    xx_buf_appendf(out, "\n;   flags 0x%04X, function flags 0x%04X, %u GC things at %u", (unsigned)flags, (unsigned)fun_flags, (unsigned)gc_length, (unsigned)gc_offset);
    if (flags & 8u) xx_buf_appendf(out, ", lazy enclosing scope 0x%08X", (unsigned)lazy_scope);
    xx_buf_append_char(out, '\n');
    for (i = 0; i < gc_length; ++i) {
        xx_buf_appendf(out, ";     gc %u: ", (unsigned)i);
        put_gcthing(out, x, rd32(x->gcthings + 4u * (gc_offset + i)));
        xx_buf_append_char(out, '\n');
    }
    if (!x->shared[index].isd) {
        xx_buf_append_str(out, ";   no bytecode (lazy)\n");
        return;
    }
    if (!isd_parse(x->shared[index].isd, x->shared[index].size, &s)) {
        xx_buf_appendf(out, ";   bytecode data (%u bytes) does not read\n", (unsigned)x->shared[index].size);
        return;
    }
    xx_buf_appendf(out, ";   %u bytes of bytecode, main 0x%04x, nfixed %u, nslots %u, body scope gc %u, %u IC entries, function length %u", (unsigned)s.code_length,
                   (unsigned)s.main, (unsigned)s.nfixed, (unsigned)s.nslots, (unsigned)s.body_scope, (unsigned)s.ic_entries, (unsigned)s.fun_length);
    if (s.property_estimate) xx_buf_appendf(out, ", %u properties estimated", (unsigned)s.property_estimate);
    if (xxbyte_sm_hash_bytes(x->shared[index].isd, x->shared[index].size) != x->shared[index].hash) xx_buf_append_str(out, ", hash MISMATCH");
    xx_buf_append_char(out, '\n');
    c.x = x;
    c.gc_offset = gc_offset;
    c.gc_length = gc_length;
    list_code(&c, &s, listing_flags, out);
    if (s.note_length) {
        xx_buf_appendf(out, ";   source notes (%u bytes):", (unsigned)s.note_length);
        for (i = 0; i < s.note_length && i < 64; ++i) xx_buf_appendf(out, " %02X", s.notes[i]);
        if (s.note_length > 64) xx_buf_append_str(out, " ..");
        xx_buf_append_char(out, '\n');
    }
    if (s.array_bytes[0]) {
        xx_buf_append_str(out, ";   resume offsets:");
        for (i = 0; i < s.array_bytes[0] / 4u; ++i) xx_buf_appendf(out, " %u:0x%04x", (unsigned)i, (unsigned)rd32(s.arrays[0] + 4u * i));
        xx_buf_append_char(out, '\n');
    }
    for (i = 0; i < s.array_bytes[1] / 16u; ++i) {
        const uint8_t *n = s.arrays[1] + 16u * i;
        uint32_t parent = rd32(n + 12);
        xx_buf_appendf(out, ";   scope note %u: gc %u, 0x%04x..0x%04x", (unsigned)i, (unsigned)rd32(n), (unsigned)rd32(n + 4), (unsigned)(rd32(n + 4) + rd32(n + 8)));
        if (parent != 0xFFFFFFFFu) xx_buf_appendf(out, ", parent %u", (unsigned)parent);
        xx_buf_append_char(out, '\n');
    }
    for (i = 0; i < s.array_bytes[2] / 16u; ++i) {
        const uint8_t *n = s.arrays[2] + 16u * i;
        uint32_t kind = rd32(n);
        xx_buf_appendf(out, ";   try note %u: %s", (unsigned)i, try_kind(kind));
        if (strcmp(try_kind(kind), "kind") == 0) xx_buf_appendf(out, " %u", (unsigned)kind);
        xx_buf_appendf(out, " 0x%04x..0x%04x, stack depth %u\n", (unsigned)rd32(n + 8), (unsigned)(rd32(n + 8) + rd32(n + 12)), (unsigned)rd32(n + 4));
    }
}

static void put_wide(xx_buf_t *out, const uint8_t *p, uint32_t length)
{
    put_string(out, p, length, 1, SM_TEXT_LIMIT);
}

xxbyte_status xxbyte_sm_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    sm_xdr x;
    xxbyte_status st;
    uint32_t i, j;
    if (mode == XXBYTE_MODE_AUTO) mode = XXBYTE_SPIDERMONKEY_MODE_DEFAULT;
    st = sm_parse(&x, mode, data, size);
    if (st != XXBYTE_STATUS_OK) {
        sm_free(&x);
        return st;
    }
    xx_buf_appendf(out, "; SpiderMonkey stencil XDR (read as %s), %llu bytes, build id ", xxbyte_spidermonkey_mode_name(mode), (unsigned long long)size);
    put_string(out, x.build_id, x.build_id_length, 0, 256);
    xx_buf_appendf(out, "\n; content %u bytes, hash 0x%08X (%s)\n", (unsigned)x.content_length, (unsigned)x.content_hash,
                   x.content_hash == x.computed_hash ? "ok" : "MISMATCH");
    xx_buf_append_str(out, "; source");
    if (x.file_name) {
        xx_buf_append_str(out, " file ");
        put_string(out, x.file_name, x.file_name_length, 0, SM_TEXT_LIMIT);
    }
    if (x.display_url) {
        xx_buf_append_str(out, ", display URL ");
        put_wide(out, x.display_url, x.display_url_length);
    }
    if (x.map_url) {
        xx_buf_append_str(out, ", source map ");
        put_wide(out, x.map_url, x.map_url_length);
    }
    xx_buf_appendf(out, ", line %u column %u, ", (unsigned)x.line, (unsigned)x.column);
    if (x.source_type == 7) {
        xx_buf_appendf(out, "%u characters (UTF-16)\n;   ", (unsigned)x.text_length);
        put_wide(out, x.text, x.text_length);
    } else {
        xx_buf_append_str(out, x.source_type == 10 ? "text missing" : "text not stored (retrievable)");
    }
    xx_buf_appendf(out, "\n; %u scripts, %u GC things, %u scopes, %u regexps, %u BigInts, %u object literals, %u atoms; %s, bytecode %s\n",
                   (unsigned)x.counts[C_SCRIPTS], (unsigned)x.counts[C_GCTHINGS], (unsigned)x.counts[C_SCOPES], (unsigned)x.counts[C_REGEXPS],
                   (unsigned)x.counts[C_BIGINTS], (unsigned)x.counts[C_OBJLITS], (unsigned)x.atom_count, x.lazy ? "lazy functions allowed" : "fully parsed",
                   x.shared_kind == 0x8C ? "of the top level only" : x.shared_kind == 0x8D ? "per script" : "per compiled script");
    if (x.function_key) xx_buf_appendf(out, "; function key 0x%08X\n", (unsigned)x.function_key);
    if (x.atom_count) {
        xx_buf_append_str(out, "; atoms:\n");
        for (i = 0; i < x.atom_slots; ++i) {
            if (!x.atoms[i].chars) continue;
            xx_buf_appendf(out, ";   %u: ", (unsigned)i);
            put_string(out, x.atoms[i].chars, x.atoms[i].length, x.atoms[i].two_byte, SM_TEXT_LIMIT);
            xx_buf_append_char(out, '\n');
        }
    }
    if (x.counts[C_SCOPES]) xx_buf_append_str(out, "; scopes:\n");
    for (i = 0; i < x.counts[C_SCOPES]; ++i) {
        const sm_scope *s = &x.scopes[i];
        xx_buf_appendf(out, ";   %u: %s", (unsigned)i, scope_kind_name(s->kind));
        if (s->flags & 1u) xx_buf_appendf(out, ", enclosing %u", (unsigned)s->enclosing);
        if (s->kind == 0) {
            xx_buf_append_str(out, ", function ");
            put_function_name(out, &x, s->function);
        }
        xx_buf_appendf(out, ", flags 0x%02X, slots %u/%u", (unsigned)s->flags, (unsigned)s->frame_slot, (unsigned)s->env_slots);
        if (s->header_count) {
            xx_buf_append_str(out, ", data");
            for (j = 1; j < s->header_count; ++j) xx_buf_appendf(out, " %u", (unsigned)s->header[j]);
            xx_buf_appendf(out, ", %u bindings", (unsigned)s->name_count);
            for (j = 0; j < s->name_count && j < 256; ++j) {
                xx_buf_append_char(out, ' ');
                put_binding(out, &x, rd32(s->names + 4u * j));
            }
            if (s->name_count > 256) xx_buf_append_str(out, " ...");
        }
        xx_buf_append_char(out, '\n');
    }
    if (x.counts[C_REGEXPS]) xx_buf_append_str(out, "; regexps:\n");
    for (i = 0; i < x.counts[C_REGEXPS]; ++i) {
        xx_buf_appendf(out, ";   %u: ", (unsigned)i);
        put_regexp(out, &x, i);
        xx_buf_append_char(out, '\n');
    }
    if (x.counts[C_BIGINTS]) xx_buf_append_str(out, "; BigInts:\n");
    for (i = 0; i < x.counts[C_BIGINTS]; ++i) {
        xx_buf_appendf(out, ";   %u: ", (unsigned)i);
        put_bigint(out, &x, i);
        xx_buf_append_char(out, '\n');
    }
    if (x.counts[C_OBJLITS]) xx_buf_append_str(out, "; object literals:\n");
    for (i = 0; i < x.counts[C_OBJLITS]; ++i) put_objlit(out, &x, i);
    if (x.module_size) xx_buf_appendf(out, "; module metadata: %llu bytes\n", (unsigned long long)x.module_size);
    for (i = 0; i < x.counts[C_SCRIPTS]; ++i) list_script(&x, i, listing_flags, out);
    sm_free(&x);
    return xx_buf_ok(out) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
}

#endif
