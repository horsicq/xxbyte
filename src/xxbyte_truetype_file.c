/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * TrueType container listing: sfnt fonts, TrueType collections and WOFF
 * 1.0 files; the fpgm and prep programs and every glyph's instructions.
 */

#include "xxbyte_truetype_internal.h"

#include <xxfclib/memory/xx_memory.h>

#include <string.h>

#if XXBYTE_USE_TRUETYPE

#define TT_TAG(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))
#define TT_MAX_TABLES 1024u
#define TT_WOFF_TABLE_LIMIT (256u * 1024u * 1024u)

static uint32_t be16(const uint8_t *p)
{
    return ((uint32_t)p[0] << 8) | p[1];
}

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

typedef struct tt_table {
    uint32_t tag;
    const uint8_t *data; /* NULL when the table lies outside the file */
    size_t size;
    uint8_t *owned;      /* WOFF: the decompressed copy */
} tt_table;

typedef struct tt_font {
    uint32_t count;
    tt_table tables[TT_MAX_TABLES];
} tt_font;

static void font_free(tt_font *f)
{
    uint32_t i;
    for (i = 0; i < f->count; ++i) {
        xx_mem_free(f->tables[i].owned);
    }
    f->count = 0;
}

static const tt_table *font_table(const tt_font *f, uint32_t tag)
{
    uint32_t i;
    for (i = 0; i < f->count; ++i) {
        if (f->tables[i].tag == tag) {
            return &f->tables[i];
        }
    }
    return NULL;
}

static int sfnt_version_ok(uint32_t v)
{
    return v == 0x00010000u || v == TT_TAG('t', 'r', 'u', 'e') || v == TT_TAG('t', 'y', 'p', '1') || v == TT_TAG('O', 'T', 'T', 'O');
}

/* An sfnt table directory at offset. */
static xxbyte_status read_sfnt(const uint8_t *data, size_t size, size_t offset, tt_font *f)
{
    uint32_t n, i;

    f->count = 0;
    if (offset > size || size - offset < 12) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    if (!sfnt_version_ok(be32(data + offset))) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    n = be16(data + offset + 4);
    if (n > TT_MAX_TABLES) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    if ((size - offset - 12) / 16 < n) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    for (i = 0; i < n; ++i) {
        const uint8_t *r = data + offset + 12 + 16 * i;
        uint32_t off = be32(r + 8), len = be32(r + 12);
        tt_table *t = &f->tables[f->count++];
        t->tag = be32(r);
        t->owned = NULL;
        t->size = len;
        t->data = (off <= size && len <= size - off) ? data + off : NULL;
    }
    return XXBYTE_STATUS_OK;
}

/* A WOFF 1.0 file: tables are stored or zlib-compressed. */
static xxbyte_status read_woff(const uint8_t *data, size_t size, tt_font *f)
{
    uint32_t n, i;
    size_t inflated = 0; /* all the tables together stay within TT_WOFF_TABLE_LIMIT */

    f->count = 0;
    if (size < 44) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    n = be16(data + 12);
    if (n > TT_MAX_TABLES) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    if ((size - 44) / 20 < n) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    for (i = 0; i < n; ++i) {
        const uint8_t *r = data + 44 + 20 * i;
        uint32_t off = be32(r + 4), comp = be32(r + 8), orig = be32(r + 12);
        tt_table *t = &f->tables[f->count++];
        t->tag = be32(r);
        t->owned = NULL;
        t->data = NULL;
        t->size = orig;
        if (off > size || comp > size - off) {
            continue;
        }
        if (comp == orig) {
            t->data = data + off;
        } else if (comp < orig && orig <= TT_WOFF_TABLE_LIMIT - inflated) {
            size_t got = 0;
            inflated += orig;
            t->owned = (uint8_t *)xx_mem_alloc(orig ? orig : 1);
            if (t->owned == NULL) {
                font_free(f);
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
            if (xxbyte_inflate(data + off, comp, 1, t->owned, orig, &got, NULL) == XXBYTE_STATUS_OK && got == orig) {
                t->data = t->owned;
            }
        }
    }
    return XXBYTE_STATUS_OK;
}

/* Glyph names of a 'post' table of format 1.0 or 2.0. */
typedef struct tt_names {
    const uint8_t *post;
    size_t size;
    uint32_t version;
    uint32_t count;         /* format 2.0: glyphs with an index */
    uint32_t extra_count;   /* format 2.0: Pascal strings */
    const uint8_t **extra;  /* format 2.0: the Pascal strings */
} tt_names;

static xxbyte_status names_init(tt_names *n, const tt_table *post)
{
    memset(n, 0, sizeof(*n));
    if (post == NULL || post->data == NULL || post->size < 32) {
        return XXBYTE_STATUS_OK;
    }
    n->post = post->data;
    n->size = post->size;
    n->version = be32(post->data);
    if (n->version == 0x00020000u) {
        size_t at, cap = 0;
        if (n->size < 34) {
            n->version = 0;
            return XXBYTE_STATUS_OK;
        }
        n->count = be16(n->post + 32);
        if (n->size < 34 + 2 * (size_t)n->count) {
            n->version = 0;
            return XXBYTE_STATUS_OK;
        }
        at = 34 + 2 * (size_t)n->count;
        while (at < n->size && at + 1 + n->post[at] <= n->size) {
            if (n->extra_count == cap) {
                const uint8_t **grown;
                cap = cap ? cap * 2 : 64;
                grown = (const uint8_t **)xx_mem_alloc(cap * sizeof(*grown));
                if (grown == NULL) {
                    xx_mem_free((void *)n->extra);
                    n->extra = NULL;
                    return XXBYTE_STATUS_OUT_OF_MEMORY;
                }
                if (n->extra_count != 0) {
                    memcpy((void *)grown, (const void *)n->extra, n->extra_count * sizeof(*grown));
                }
                xx_mem_free((void *)n->extra);
                n->extra = grown;
            }
            n->extra[n->extra_count++] = n->post + at;
            at += 1 + (size_t)n->post[at];
        }
    }
    return XXBYTE_STATUS_OK;
}

static void names_free(tt_names *n)
{
    xx_mem_free((void *)n->extra);
    n->extra = NULL;
}

/* Name of glyph gid, or NULL; *len receives the length (Pascal strings
 * are not terminated). */
static const char *post_name(const tt_names *n, uint32_t gid, size_t *len)
{
    uint32_t index;

    if (n->version == 0x00010000u) {
        index = gid;
    } else if (n->version == 0x00020000u) {
        if (gid >= n->count) {
            return NULL;
        }
        index = be16(n->post + 34 + 2 * (size_t)gid);
        if (index >= 258) {
            if (index - 258 >= n->extra_count) {
                return NULL;
            }
            *len = n->extra[index - 258][0];
            return (const char *)n->extra[index - 258] + 1;
        }
    } else {
        return NULL;
    }
    if (index >= 258) {
        return NULL;
    }
    *len = strlen(xxbyte_truetype_mac_names[index]);
    return xxbyte_truetype_mac_names[index];
}

static void put_name(xx_buf_t *out, const char *name, size_t len)
{
    size_t i;
    xx_buf_append_str(out, " \"");
    for (i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)name[i];
        if (c < 0x20 || c >= 0x7F || c == '"' || c == '\\') {
            xx_buf_appendf(out, "\\x%02x", (unsigned)c);
        } else {
            xx_buf_append_char(out, (char)c);
        }
    }
    xx_buf_append_char(out, '"');
}

static xxbyte_status list_program(uint32_t mode, const uint8_t *code, size_t size, uint32_t flags, xx_buf_t *out)
{
    if (size == 0) {
        return XXBYTE_STATUS_OK;
    }
    return xxbyte_disasm_buf(XXBYTE_FAMILY_TRUETYPE, mode, code, size, 0, flags, NULL, NULL, out);
}

/* The instructions of one glyph in code and size, or 0 with why set. */
static int glyph_instructions(const uint8_t *g, size_t n, const uint8_t **code, size_t *size, const char **why)
{
    int32_t contours;
    size_t at;

    *code = NULL;
    *size = 0;
    if (n == 0) {
        return 1;
    }
    if (n < 10) {
        *why = "glyph header truncated";
        return 0;
    }
    contours = (int32_t)(int16_t)be16(g);
    if (contours == 0) {
        return 1;
    }
    if (contours > 0) {
        at = 10 + 2 * (size_t)contours;
        if (at + 2 > n) {
            *why = "contour end points run past the glyph data";
            return 0;
        }
    } else if (contours == -1) {
        uint32_t flags = 0, more = 1, instructions = 0;
        at = 10;
        while (more) {
            if (at + 4 > n) {
                *why = "components run past the glyph data";
                return 0;
            }
            flags = be16(g + at);
            at += 4 + ((flags & 0x0001u) ? 4u : 2u);
            if (flags & 0x0008u) {
                at += 2;
            } else if (flags & 0x0040u) {
                at += 4;
            } else if (flags & 0x0080u) {
                at += 8;
            }
            if (at > n) {
                *why = "components run past the glyph data";
                return 0;
            }
            instructions |= flags & 0x0100u;
            more = flags & 0x0020u;
        }
        if (!instructions) {
            return 1;
        }
        if (at + 2 > n) {
            *why = "instruction length past the glyph data";
            return 0;
        }
    } else {
        *why = "invalid contour count";
        return 0;
    }
    *size = be16(g + at);
    if (at + 2 + *size > n) {
        *size = 0;
        *why = "instructions run past the glyph data";
        return 0;
    }
    *code = g + at + 2;
    return 1;
}

static xxbyte_status list_font(uint32_t mode, const tt_font *f, uint32_t index, uint32_t flags, xx_buf_t *out)
{
    static const uint32_t programs[2] = {TT_TAG('f', 'p', 'g', 'm'), TT_TAG('p', 'r', 'e', 'p')};
    const tt_table *head = font_table(f, TT_TAG('h', 'e', 'a', 'd'));
    const tt_table *maxp = font_table(f, TT_TAG('m', 'a', 'x', 'p'));
    const tt_table *loca = font_table(f, TT_TAG('l', 'o', 'c', 'a'));
    const tt_table *glyf = font_table(f, TT_TAG('g', 'l', 'y', 'f'));
    tt_names names;
    uint32_t glyphs = (maxp != NULL && maxp->data != NULL && maxp->size >= 6) ? be16(maxp->data + 4) : 0;
    uint32_t i, gid;
    xxbyte_status status;

    xx_buf_appendf(out, "; font %u: %u tables, %u glyphs\n", (unsigned)index, (unsigned)f->count, (unsigned)glyphs);
    for (i = 0; i < 2; ++i) {
        const tt_table *t = font_table(f, programs[i]);
        if (t == NULL) {
            continue;
        }
        if (t->data == NULL) {
            xx_buf_appendf(out, "; %s: outside the file\n", i == 0 ? "fpgm" : "prep");
            continue;
        }
        xx_buf_appendf(out, "; %s: %u bytes\n", i == 0 ? "fpgm" : "prep", (unsigned)t->size);
        status = list_program(mode, t->data, t->size, flags, out);
        if (status != XXBYTE_STATUS_OK) {
            return status;
        }
    }
    if (glyf == NULL) {
        return XXBYTE_STATUS_OK;
    }
    if (glyf->data == NULL || loca == NULL || loca->data == NULL || head == NULL || head->data == NULL || head->size < 54 || glyphs == 0) {
        xx_buf_append_str(out, "; glyf: no usable head, maxp or loca table\n");
        return XXBYTE_STATUS_OK;
    }
    status = names_init(&names, font_table(f, TT_TAG('p', 'o', 's', 't')));
    if (status != XXBYTE_STATUS_OK) {
        return status;
    }
    {
        int long_offsets = (int16_t)be16(head->data + 50) != 0;
        size_t entry = long_offsets ? 4 : 2;
        if (loca->size / entry < (size_t)glyphs + 1) {
            xx_buf_append_str(out, "; loca: too short for maxp.numGlyphs\n");
            glyphs = loca->size / entry ? (uint32_t)(loca->size / entry - 1) : 0;
        }
        for (gid = 0; gid < glyphs; ++gid) {
            size_t start = long_offsets ? be32(loca->data + 4 * (size_t)gid) : 2 * (size_t)be16(loca->data + 2 * (size_t)gid);
            size_t end = long_offsets ? be32(loca->data + 4 * (size_t)gid + 4) : 2 * (size_t)be16(loca->data + 2 * (size_t)gid + 2);
            const uint8_t *code;
            size_t size, name_len = 0;
            const char *why = "";
            const char *name;
            if (end < start || end > glyf->size) {
                xx_buf_appendf(out, "; glyph %u: loca offsets %u..%u outside glyf\n", (unsigned)gid, (unsigned)start, (unsigned)end);
                continue;
            }
            if (!glyph_instructions(glyf->data + start, end - start, &code, &size, &why)) {
                xx_buf_appendf(out, "; glyph %u: %s\n", (unsigned)gid, why);
                continue;
            }
            if (size == 0) {
                continue;
            }
            name = post_name(&names, gid, &name_len);
            xx_buf_appendf(out, "; glyph %u", (unsigned)gid);
            if (name != NULL) {
                put_name(out, name, name_len);
            }
            xx_buf_appendf(out, ": %u bytes\n", (unsigned)size);
            status = list_program(mode, code, size, flags, out);
            if (status == XXBYTE_STATUS_OK && !xx_buf_ok(out)) {
                status = XXBYTE_STATUS_OUT_OF_MEMORY;
            }
            if (status != XXBYTE_STATUS_OK) {
                break;
            }
        }
    }
    names_free(&names);
    return status;
}

xxbyte_status xxbyte_truetype_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    tt_font *font;
    xxbyte_status status;
    uint32_t tag;

    if (mode == XXBYTE_MODE_AUTO) {
        mode = XXBYTE_TRUETYPE_MODE_DEFAULT;
    }
    if (size < 4) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    tag = be32(data);
    if (tag == TT_TAG('w', 'O', 'F', '2')) {
        return XXBYTE_STATUS_UNSUPPORTED_FORMAT;
    }
    font = (tt_font *)xx_mem_alloc(sizeof(*font));
    if (font == NULL) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    font->count = 0;
    if (tag == TT_TAG('t', 't', 'c', 'f')) {
        uint32_t n, i;
        if (size < 12) {
            xx_mem_free(font);
            return XXBYTE_STATUS_TRUNCATED;
        }
        n = be32(data + 8);
        if ((size - 12) / 4 < n) {
            xx_mem_free(font);
            return XXBYTE_STATUS_TRUNCATED;
        }
        status = XXBYTE_STATUS_OK;
        for (i = 0; i < n && status == XXBYTE_STATUS_OK; ++i) {
            xxbyte_status s = read_sfnt(data, size, be32(data + 12 + 4 * (size_t)i), font);
            if (s != XXBYTE_STATUS_OK) {
                xx_buf_appendf(out, "; font %u: %s\n", (unsigned)i, xxbyte_status_string(s));
                continue;
            }
            status = list_font(mode, font, i, listing_flags, out);
            font_free(font);
        }
    } else {
        status = tag == TT_TAG('w', 'O', 'F', 'F') ? read_woff(data, size, font) : read_sfnt(data, size, 0, font);
        if (status == XXBYTE_STATUS_OK) {
            status = list_font(mode, font, 0, listing_flags, out);
        }
        font_free(font);
    }
    xx_mem_free(font);
    return status;
}

#else
typedef int xxbyte_truetype_file_disabled;
#endif
