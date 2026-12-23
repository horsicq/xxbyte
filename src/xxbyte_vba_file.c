/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * VBA project listing: an OLE compound file reader ([MS-CFB]), the dir
 * stream ([MS-OVBA] 2.3.4.2, compressed as in 2.4.1), the identifier table
 * of the _VBA_PROJECT stream and the p-code line tables of the module
 * streams. The layout of the _VBA_PROJECT performance cache and of the
 * module p-code area is undocumented; the offsets used here were worked
 * out against pcodedmp's output on real projects.
 */

#include "xxbyte_vba_internal.h"

#include "xxbyte/xxbyte_xxfc.h"

#include <xxfclib/codepages/xx_codepage.h>
#include <xxfclib/memory/xx_memory.h>

#if XXBYTE_USE_VBA

#define CFB_FREE 0xFFFFFFFFu
#define CFB_END 0xFFFFFFFEu
#define CFB_MAX_STREAM (64u * 1024u * 1024u)
#define CFB_MAX_ENTRIES 65536u
#define VBA_MAX_IDENTIFIERS 65536u

typedef struct cfb_entry {
    uint16_t name[32];
    uint32_t name_len; /* UTF-16 units, without the terminator */
    uint8_t type;      /* 1 storage, 2 stream, 5 root */
    uint32_t left, right, child;
    uint32_t start;
    uint64_t size;
    uint32_t parent;
} cfb_entry;

typedef struct cfb {
    const uint8_t *data;
    size_t size;
    uint32_t sector_size;
    uint32_t mini_cutoff;
    uint32_t *fat;
    size_t fat_count;
    uint32_t *minifat;
    size_t minifat_count;
    cfb_entry *entries;
    size_t entry_count;
    uint8_t *ministream;
    size_t ministream_size;
} cfb;

static uint32_t le16(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8;
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static const uint8_t *cfb_sector(const cfb *f, uint32_t sector)
{
    uint64_t off = ((uint64_t)sector + 1) * f->sector_size;

    if (sector >= 0xFFFFFFFAu || off >= f->size) {
        return NULL;
    }
    return f->data + off;
}

/* Copies a FAT chain into a new buffer of exactly size bytes. A sector cut
 * short by the end of the file reads as zeros. */
static uint8_t *cfb_read_chain(const cfb *f, uint32_t start, uint64_t size, int mini)
{
    uint8_t *out;
    uint64_t done = 0;
    uint32_t sector = start;
    uint32_t unit = mini ? 64u : f->sector_size;
    size_t steps = 0;
    size_t limit = mini ? f->minifat_count : f->fat_count;

    if (size > CFB_MAX_STREAM) {
        return NULL;
    }
    out = (uint8_t *)xx_mem_alloc(size ? (size_t)size : 1);
    if (out == NULL) {
        return NULL;
    }
    memset(out, 0, size ? (size_t)size : 1);
    while (done < size) {
        uint64_t n = size - done < unit ? size - done : unit;

        if (sector >= limit || ++steps > limit) {
            xx_mem_free(out);
            return NULL;
        }
        if (mini) {
            uint64_t off = (uint64_t)sector * 64u;

            if (off < f->ministream_size) {
                uint64_t avail = f->ministream_size - off;

                memcpy(out + done, f->ministream + off, (size_t)(avail < n ? avail : n));
            }
            sector = f->minifat[sector];
        } else {
            uint64_t off = ((uint64_t)sector + 1) * f->sector_size;

            if (off < f->size) {
                uint64_t avail = f->size - off;

                memcpy(out + done, f->data + off, (size_t)(avail < n ? avail : n));
            }
            sector = f->fat[sector];
        }
        done += n;
    }
    return out;
}

/* Reads a whole FAT chain without a known size (FAT and directory). */
static uint8_t *cfb_read_full_chain(const cfb *f, uint32_t start, size_t *size)
{
    size_t count = 0;
    uint32_t sector = start;

    while (sector < f->fat_count && count <= f->fat_count) {
        ++count;
        sector = f->fat[sector];
    }
    if (count == 0 || count > f->fat_count) {
        return NULL;
    }
    *size = count * f->sector_size;
    return cfb_read_chain(f, start, *size, 0);
}

static void cfb_free(cfb *f)
{
    xx_mem_free(f->fat);
    xx_mem_free(f->minifat);
    xx_mem_free(f->entries);
    xx_mem_free(f->ministream);
    memset(f, 0, sizeof(*f));
}

static xxbyte_status cfb_open(cfb *f, const uint8_t *data, size_t size)
{
    static const uint8_t magic[8] = {0xD0, 0xCF, 0x11, 0xE0, 0xA1, 0xB1, 0x1A, 0xE1};
    uint32_t shift;
    uint32_t fat_sectors;
    uint32_t difat_sector;
    uint32_t difat_count;
    uint32_t per_sector;
    uint32_t *difat = NULL;
    size_t difat_used = 0;
    size_t difat_cap;
    size_t i;
    uint8_t *dir;
    size_t dir_size;

    memset(f, 0, sizeof(*f));
    f->data = data;
    f->size = size;
    if (size < 512 || memcmp(data, magic, 8) != 0) {
        return XXBYTE_STATUS_UNSUPPORTED_FORMAT;
    }
    shift = le16(data + 0x1E);
    if (shift != 9 && shift != 12) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    f->sector_size = 1u << shift;
    f->mini_cutoff = le32(data + 0x38);
    fat_sectors = le32(data + 0x2C);
    difat_sector = le32(data + 0x44);
    difat_count = le32(data + 0x48);
    per_sector = f->sector_size / 4;
    if (fat_sectors > (size / f->sector_size) + 1) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    difat_cap = 109 + (size_t)difat_count * (per_sector - 1);
    if (difat_count > size / f->sector_size + 1) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    difat = (uint32_t *)xx_mem_alloc(difat_cap * sizeof(uint32_t));
    if (difat == NULL) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    for (i = 0; i < 109; ++i) {
        difat[difat_used++] = le32(data + 0x4C + 4 * i);
    }
    for (i = 0; i < difat_count && difat_sector < 0xFFFFFFFAu; ++i) {
        const uint8_t *s = cfb_sector(f, difat_sector);
        uint32_t k;

        if (s == NULL || (size_t)(s - data) + f->sector_size > size) {
            break;
        }
        for (k = 0; k + 1 < per_sector; ++k) {
            difat[difat_used++] = le32(s + 4 * k);
        }
        difat_sector = le32(s + 4 * (per_sector - 1));
    }
    if (fat_sectors > difat_used) {
        fat_sectors = (uint32_t)difat_used;
    }
    f->fat_count = (size_t)fat_sectors * per_sector;
    f->fat = (uint32_t *)xx_mem_alloc((f->fat_count ? f->fat_count : 1) * sizeof(uint32_t));
    if (f->fat == NULL) {
        xx_mem_free(difat);
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    for (i = 0; i < f->fat_count; ++i) {
        const uint8_t *s = cfb_sector(f, difat[i / per_sector]);
        size_t at = (i % per_sector) * 4;

        f->fat[i] = s != NULL && (size_t)(s - data) + at + 4 <= size ? le32(s + at) : CFB_FREE;
    }
    xx_mem_free(difat);

    dir = cfb_read_full_chain(f, le32(data + 0x30), &dir_size);
    if (dir == NULL) {
        cfb_free(f);
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    f->entry_count = dir_size / 128;
    if (f->entry_count > CFB_MAX_ENTRIES) {
        f->entry_count = CFB_MAX_ENTRIES;
    }
    f->entries = (cfb_entry *)xx_mem_alloc((f->entry_count ? f->entry_count : 1) * sizeof(cfb_entry));
    if (f->entries == NULL) {
        xx_mem_free(dir);
        cfb_free(f);
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    for (i = 0; i < f->entry_count; ++i) {
        const uint8_t *e = dir + 128 * i;
        cfb_entry *d = &f->entries[i];
        uint32_t len = le16(e + 64);
        uint32_t k;

        memset(d, 0, sizeof(*d));
        d->name_len = len >= 2 && len <= 64 ? len / 2 - 1 : 0;
        for (k = 0; k < d->name_len; ++k) {
            d->name[k] = (uint16_t)le16(e + 2 * k);
        }
        d->type = e[66];
        d->left = le32(e + 68);
        d->right = le32(e + 72);
        d->child = le32(e + 76);
        d->start = le32(e + 116);
        d->size = shift == 9 ? le32(e + 120) : (uint64_t)le32(e + 120) | (uint64_t)le32(e + 124) << 32;
        d->parent = CFB_FREE;
    }
    xx_mem_free(dir);
    if (f->entry_count == 0 || f->entries[0].type != 5) {
        cfb_free(f);
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }

    /* MiniFAT and the mini stream (the root entry's data). */
    {
        uint32_t minifat_start = le32(data + 0x3C);
        size_t minifat_bytes = 0;
        uint8_t *mf = minifat_start < 0xFFFFFFFAu ? cfb_read_full_chain(f, minifat_start, &minifat_bytes) : NULL;

        if (mf != NULL) {
            f->minifat_count = minifat_bytes / 4;
            f->minifat = (uint32_t *)xx_mem_alloc((f->minifat_count ? f->minifat_count : 1) * sizeof(uint32_t));
            if (f->minifat == NULL) {
                xx_mem_free(mf);
                cfb_free(f);
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
            for (i = 0; i < f->minifat_count; ++i) {
                f->minifat[i] = le32(mf + 4 * i);
            }
            xx_mem_free(mf);
        }
        if (f->entries[0].size > 0 && f->entries[0].size <= CFB_MAX_STREAM) {
            f->ministream = cfb_read_chain(f, f->entries[0].start, f->entries[0].size, 0);
            f->ministream_size = f->ministream ? (size_t)f->entries[0].size : 0;
        }
    }

    /* Parents: walk every storage's child tree. */
    {
        uint32_t *stack = (uint32_t *)xx_mem_alloc(f->entry_count * sizeof(uint32_t) + sizeof(uint32_t));
        uint8_t *seen = (uint8_t *)xx_mem_alloc(f->entry_count + 1);
        size_t s;

        if (stack == NULL || seen == NULL) {
            xx_mem_free(stack);
            xx_mem_free(seen);
            cfb_free(f);
            return XXBYTE_STATUS_OUT_OF_MEMORY;
        }
        for (s = 0; s < f->entry_count; ++s) {
            size_t top = 0;

            if (f->entries[s].type != 1 && f->entries[s].type != 5) {
                continue;
            }
            memset(seen, 0, f->entry_count);
            if (f->entries[s].child < f->entry_count) {
                stack[top++] = f->entries[s].child;
            }
            while (top > 0) {
                uint32_t n = stack[--top];

                if (n >= f->entry_count || seen[n] || n == 0) {
                    continue;
                }
                seen[n] = 1;
                if (f->entries[n].parent == CFB_FREE) {
                    f->entries[n].parent = (uint32_t)s;
                }
                if (f->entries[n].left < f->entry_count && top < f->entry_count) {
                    stack[top++] = f->entries[n].left;
                }
                if (f->entries[n].right < f->entry_count && top < f->entry_count) {
                    stack[top++] = f->entries[n].right;
                }
            }
        }
        xx_mem_free(stack);
        xx_mem_free(seen);
    }
    return XXBYTE_STATUS_OK;
}

static uint16_t fold16(uint16_t c)
{
    return c >= 'a' && c <= 'z' ? (uint16_t)(c - 32) : c;
}

static int name_is(const cfb_entry *e, const uint16_t *name, size_t len)
{
    size_t i;

    if (e->name_len != len) {
        return 0;
    }
    for (i = 0; i < len; ++i) {
        if (fold16(e->name[i]) != fold16(name[i])) {
            return 0;
        }
    }
    return 1;
}

static int name_is_ascii(const cfb_entry *e, const char *name)
{
    uint16_t w[32];
    size_t n = strlen(name);
    size_t i;

    if (n > 32) {
        return 0;
    }
    for (i = 0; i < n; ++i) {
        w[i] = (uint8_t)name[i];
    }
    return name_is(e, w, n);
}

/* Child of storage named name (UTF-16), or CFB_FREE. */
static uint32_t cfb_find_child(const cfb *f, uint32_t storage, const uint16_t *name, size_t len)
{
    size_t i;

    for (i = 1; i < f->entry_count; ++i) {
        if (f->entries[i].parent == storage && f->entries[i].type == 2 && name_is(&f->entries[i], name, len)) {
            return (uint32_t)i;
        }
    }
    return CFB_FREE;
}

static uint32_t cfb_find_child_ascii(const cfb *f, uint32_t storage, const char *name)
{
    uint16_t w[32];
    size_t n = strlen(name);
    size_t i;

    for (i = 0; i < n && i < 32; ++i) {
        w[i] = (uint8_t)name[i];
    }
    return cfb_find_child(f, storage, w, n);
}

static uint8_t *cfb_read_entry(const cfb *f, uint32_t index, size_t *size)
{
    const cfb_entry *e = &f->entries[index];
    uint8_t *out;

    if (e->size > CFB_MAX_STREAM) {
        return NULL;
    }
    out = cfb_read_chain(f, e->start, e->size, e->size < f->mini_cutoff);
    if (out != NULL) {
        *size = (size_t)e->size;
    }
    return out;
}

/* ---- MS-OVBA 2.4.1 decompression ---- */

static uint8_t *ovba_decompress(const uint8_t *in, size_t in_size, size_t *out_size)
{
    xx_buf_t out;
    size_t pos = 1;

    if (in_size < 1 || in[0] != 0x01) {
        return NULL;
    }
    xx_buf_init(&out);
    while (pos + 2 <= in_size) {
        uint32_t header = le16(in + pos);
        size_t chunk_end = pos + 2 + (header & 0x0FFFu) + 1;
        size_t chunk_start = out.size;

        pos += 2;
        if (chunk_end > in_size) {
            chunk_end = in_size;
        }
        if ((header & 0x8000u) == 0) { /* raw chunk of 4096 bytes */
            if (!xx_buf_append(&out, in + pos, chunk_end - pos)) {
                break;
            }
            pos = chunk_end;
            continue;
        }
        while (pos < chunk_end) {
            uint8_t flags = in[pos++];
            int bit;

            for (bit = 0; bit < 8 && pos < chunk_end; ++bit) {
                if ((flags & (1u << bit)) == 0) {
                    xx_buf_append_char(&out, (char)in[pos++]);
                } else {
                    uint32_t token;
                    size_t d = out.size - chunk_start;
                    uint32_t bits = 4;
                    uint32_t length_mask;
                    uint32_t offset;
                    uint32_t length;
                    uint32_t k;

                    if (pos + 2 > chunk_end) {
                        pos = chunk_end;
                        break;
                    }
                    token = le16(in + pos);
                    pos += 2;
                    while (bits < 12 && ((size_t)1 << bits) < d) {
                        ++bits;
                    }
                    length_mask = 0xFFFFu >> bits;
                    offset = (token >> (16 - bits)) + 1;
                    length = (token & length_mask) + 3;
                    if (offset > d) {
                        xx_buf_free(&out);
                        return NULL;
                    }
                    for (k = 0; k < length; ++k) {
                        const uint8_t *b = (const uint8_t *)out.data;
                        size_t at = out.size - offset;

                        if (!xx_buf_append_char(&out, (char)b[at])) {
                            break;
                        }
                    }
                }
            }
        }
        if (out.size > CFB_MAX_STREAM) {
            break;
        }
    }
    if (!xx_buf_ok(&out)) {
        xx_buf_free(&out);
        return NULL;
    }
    *out_size = out.size;
    {
        uint8_t *r = (uint8_t *)xx_mem_alloc(*out_size ? *out_size : 1);

        if (r != NULL && *out_size) {
            memcpy(r, out.data, *out_size);
        }
        xx_buf_free(&out);
        return r;
    }
}

/* ---- project ---- */

typedef struct vba_text {
    const uint8_t *p;
    uint32_t n;
} vba_text;

typedef struct vba_project {
    uint32_t mode;
    const xx_codepage *codepage;
    uint32_t version;
    int big_endian;
    int is64;
    vba_text *ids;
    size_t id_count;
    /* current module */
    const uint8_t *object_table;
    size_t object_size;
    const uint8_t *indirect_table;
    size_t indirect_size;
    const uint8_t *declaration_table;
    size_t declaration_size;
} vba_project;

typedef struct vba_reader {
    const uint8_t *p;
    size_t size;
    size_t pos;
    int be;
    int bad;
} vba_reader;

static uint32_t rd_u16(vba_reader *r)
{
    uint32_t v;

    if (r->pos + 2 > r->size) {
        r->bad = 1;
        r->pos = r->size;
        return 0;
    }
    v = r->be ? (uint32_t)r->p[r->pos] << 8 | r->p[r->pos + 1] : le16(r->p + r->pos);
    r->pos += 2;
    return v;
}

static uint32_t rd_u32(vba_reader *r)
{
    uint32_t v;

    if (r->pos + 4 > r->size) {
        r->bad = 1;
        r->pos = r->size;
        return 0;
    }
    v = r->be ? (uint32_t)r->p[r->pos] << 24 | (uint32_t)r->p[r->pos + 1] << 16 | (uint32_t)r->p[r->pos + 2] << 8 | r->p[r->pos + 3] : le32(r->p + r->pos);
    r->pos += 4;
    return v;
}

static void skip(vba_reader *r, size_t n)
{
    if (r->pos + n > r->size || r->pos + n < r->pos) {
        r->bad = 1;
        r->pos = r->size;
    } else {
        r->pos += n;
    }
}

/* A count (16- or 32-bit) followed by count * element bytes; a count of
 * FFFF(FFFF) with minus_one means no data. */
static void skip_structure(vba_reader *r, int dword, size_t element, int minus_one)
{
    uint32_t n = dword ? rd_u32(r) : rd_u16(r);

    if (minus_one && n == (dword ? 0xFFFFFFFFu : 0xFFFFu)) {
        return;
    }
    if (element != 0 && n > r->size / element) {
        r->bad = 1;
        r->pos = r->size;
        return;
    }
    skip(r, (size_t)n * element);
}

static uint32_t peek_u16_at(const uint8_t *p, size_t size, size_t at, int be)
{
    if (at + 2 > size || at + 2 < at) {
        return 0;
    }
    return be ? (uint32_t)p[at] << 8 | p[at + 1] : le16(p + at);
}

static uint32_t peek_u32_at(const uint8_t *p, size_t size, size_t at, int be)
{
    if (at + 4 > size || at + 4 < at) {
        return 0;
    }
    return be ? (uint32_t)p[at] << 24 | (uint32_t)p[at + 1] << 16 | (uint32_t)p[at + 2] << 8 | p[at + 3] : le32(p + at);
}

/* The identifier table of the _VBA_PROJECT stream. Returns the count. */
static void read_identifiers(vba_project *pr, const uint8_t *data, size_t size)
{
    vba_reader r;
    uint32_t version;
    int unicode_ref, unicode_name, non_unicode_name;
    uint32_t refs, k, w0, num_ids, w1, junk;
    size_t cap;

    if (size < 0x20 || le16(data) != 0x61CC) {
        return;
    }
    version = le16(data + 2);
    unicode_ref = (version >= 0x5B && version != 0x60 && version != 0x62 && version != 0x63) || version == 0x4E;
    unicode_name = (version >= 0x59 && version != 0x60 && version != 0x62 && version != 0x63) || version == 0x4E;
    non_unicode_name = version <= 0x59 && version != 0x4E;
    r.p = data;
    r.size = size;
    r.be = le16(data + 5) == 0x000E;
    r.bad = 0;
    r.pos = 0x1E;
    refs = rd_u16(&r);
    skip(&r, 2);
    for (k = 0; k < refs && !r.bad; ++k) {
        uint32_t len = rd_u16(&r);

        if (len == 0) {
            skip(&r, 6);
        } else if ((unicode_ref && len < 5) || (!unicode_ref && len < 3)) {
            skip(&r, len);
        } else {
            size_t at = r.pos + (unicode_ref ? 4 : 2);
            uint8_t c = at < size ? data[at] : 0;

            skip(&r, len);
            if (c == 'C' || c == 'D') {
                skip_structure(&r, 0, 1, 0);
            }
        }
        skip(&r, 10);
        if (rd_u16(&r) != 0) {
            uint32_t wl;

            skip_structure(&r, 0, 1, 0);
            wl = rd_u16(&r);
            if (wl) {
                skip(&r, 2);
            }
            skip(&r, (size_t)wl + 30);
        }
    }
    skip_structure(&r, 0, 2, 0); /* class / user form table */
    skip_structure(&r, 0, 4, 0); /* compile-time identifier-value pairs */
    skip(&r, 2);
    skip_structure(&r, 0, 1, 1); /* typeinfo type id */
    skip_structure(&r, 0, 1, 1); /* project description */
    skip_structure(&r, 0, 1, 1); /* help file */
    skip(&r, 0x64);
    {
        uint32_t modules = rd_u16(&r);

        for (k = 0; k < modules && !r.bad; ++k) {
            uint32_t len = rd_u16(&r);

            if (unicode_name) {
                skip(&r, len);
            }
            if (non_unicode_name) {
                if (len) {
                    len = rd_u16(&r);
                }
                skip(&r, len);
            }
            skip_structure(&r, 0, 1, 0);
            skip_structure(&r, 0, 1, 1);
            rd_u16(&r);
            if (version >= 0x6B) {
                skip_structure(&r, 0, 1, 1);
            }
            skip_structure(&r, 0, 1, 1);
            skip(&r, 2);
            if (version != 0x51) {
                skip(&r, 4);
            }
            skip_structure(&r, 0, 8, 0);
            skip(&r, 11);
        }
    }
    skip(&r, 6);
    skip_structure(&r, 1, 1, 0);
    skip(&r, 6);
    w0 = rd_u16(&r);
    num_ids = rd_u16(&r);
    w1 = rd_u16(&r);
    skip(&r, 4);
    if (r.bad) {
        return;
    }
    {
        int32_t j = (int32_t)num_ids + (int32_t)w1 - (int32_t)w0;
        int32_t n = (int32_t)w0 - (int32_t)w1;

        if (n <= 0 || (uint32_t)n > VBA_MAX_IDENTIFIERS || j > (int32_t)VBA_MAX_IDENTIFIERS) {
            return;
        }
        junk = j > 0 ? (uint32_t)j : 0; /* a negative count skips nothing */
        num_ids = (uint32_t)n;
    }
    for (k = 0; k < junk && !r.bad; ++k) {
        uint32_t type, len;

        skip(&r, 4);
        if (r.pos + 2 > size) {
            r.bad = 1;
            break;
        }
        type = r.be ? data[r.pos] : data[r.pos + 1];
        len = r.be ? data[r.pos + 1] : data[r.pos];
        skip(&r, 2);
        if (type > 0x7F) {
            skip(&r, 6);
        }
        skip(&r, len);
    }
    cap = num_ids;
    pr->ids = (vba_text *)xx_mem_alloc(cap * sizeof(vba_text));
    if (pr->ids == NULL) {
        return;
    }
    for (k = 0; k < num_ids && !r.bad; ++k) {
        int keyword = 0;
        uint32_t type, len;

        if (r.pos + 2 > size) {
            break;
        }
        type = r.be ? data[r.pos] : data[r.pos + 1];
        len = r.be ? data[r.pos + 1] : data[r.pos];
        skip(&r, 2);
        if (len == 0 && type == 0) {
            skip(&r, 2);
            if (r.pos + 2 > size) {
                break;
            }
            type = r.be ? data[r.pos] : data[r.pos + 1];
            len = r.be ? data[r.pos + 1] : data[r.pos];
            skip(&r, 2);
            keyword = 1;
        }
        if (type & 0x80) {
            skip(&r, 6);
        }
        if (len) {
            if (r.pos + len > size) {
                break;
            }
            pr->ids[pr->id_count].p = data + r.pos;
            pr->ids[pr->id_count].n = len;
            ++pr->id_count;
            skip(&r, len);
        }
        if (!keyword) {
            skip(&r, 4);
        }
    }
}

static size_t put_utf8(char *buffer, size_t buffer_size, size_t at, uint32_t c)
{
    char tmp[4];
    size_t n, i;

    if (c < 0x80) {
        tmp[0] = (char)c;
        n = 1;
    } else if (c < 0x800) {
        tmp[0] = (char)(0xC0 | (c >> 6));
        tmp[1] = (char)(0x80 | (c & 0x3F));
        n = 2;
    } else if (c < 0x10000) {
        tmp[0] = (char)(0xE0 | (c >> 12));
        tmp[1] = (char)(0x80 | ((c >> 6) & 0x3F));
        tmp[2] = (char)(0x80 | (c & 0x3F));
        n = 3;
    } else {
        tmp[0] = (char)(0xF0 | (c >> 18));
        tmp[1] = (char)(0x80 | ((c >> 12) & 0x3F));
        tmp[2] = (char)(0x80 | ((c >> 6) & 0x3F));
        tmp[3] = (char)(0x80 | (c & 0x3F));
        n = 4;
    }
    for (i = 0; i < n; ++i, ++at) {
        if (at + 1 < buffer_size) {
            buffer[at] = tmp[i];
        }
    }
    return at;
}

/* Text in the project's code page as UTF-8; control characters as \xNN
 * when escape is set, otherwise '?'. Bytes the code page cannot decode
 * print as \xNN. */
static size_t put_cp(const vba_project *pr, char *buffer, size_t buffer_size, size_t at, const uint8_t *p, size_t n, int escape)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t i = 0;

    while (i < n) {
        uint32_t c = p[i];
        size_t used = 1;

        if (c >= 0x80) {
            if (pr->codepage == NULL) {
                /* Latin-1 */
            } else if (xx_codepage_decode(pr->codepage, p + i, n - i, &used, &c) != XX_CODEPAGE_OK || used == 0) {
                at = put_utf8(buffer, buffer_size, at, '\\');
                at = put_utf8(buffer, buffer_size, at, 'x');
                at = put_utf8(buffer, buffer_size, at, (uint8_t)hex[p[i] >> 4]);
                at = put_utf8(buffer, buffer_size, at, (uint8_t)hex[p[i] & 15]);
                ++i;
                continue;
            }
        }
        if (c < 0x20 || c == 0x7F) {
            if (escape) {
                at = put_utf8(buffer, buffer_size, at, '\\');
                at = put_utf8(buffer, buffer_size, at, 'x');
                at = put_utf8(buffer, buffer_size, at, (uint8_t)hex[c >> 4]);
                at = put_utf8(buffer, buffer_size, at, (uint8_t)hex[c & 15]);
            } else {
                at = put_utf8(buffer, buffer_size, at, '?');
            }
        } else {
            at = put_utf8(buffer, buffer_size, at, c);
        }
        i += used;
    }
    return at;
}

/* Latin-1 bytes as UTF-8. */
static size_t put_text(char *buffer, size_t buffer_size, size_t at, const uint8_t *p, size_t n)
{
    size_t i;

    for (i = 0; i < n; ++i) {
        uint8_t c = p[i];

        if (c < 0x80) {
            if (at + 1 < buffer_size) {
                buffer[at] = (char)(c < 0x20 ? '?' : c);
            }
            ++at;
        } else {
            if (at + 2 < buffer_size) {
                buffer[at] = (char)(0xC0 | (c >> 6));
                buffer[at + 1] = (char)(0x80 | (c & 0x3F));
            }
            at += 2;
        }
    }
    return at;
}

static size_t put_str(char *buffer, size_t buffer_size, size_t at, const char *s)
{
    return put_text(buffer, buffer_size, at, (const uint8_t *)s, strlen(s));
}

static size_t finish(char *buffer, size_t buffer_size, size_t at)
{
    if (buffer_size > 0) {
        buffer[at < buffer_size ? at : buffer_size - 1] = '\0';
    }
    return at;
}

/* Name of identifier code: a project identifier, a built-in name or
 * id_XXXX. */
static size_t put_id(const vba_project *pr, char *buffer, size_t buffer_size, size_t at, uint32_t code)
{
    int32_t index = xxbyte_vba_identifier_index(pr->mode, code);
    const char *builtin;
    char tmp[16];

    if (index >= 0) {
        if ((size_t)index < pr->id_count) {
            return put_cp(pr, buffer, buffer_size, at, pr->ids[index].p, pr->ids[index].n, 0);
        }
    } else {
        builtin = xxbyte_vba_builtin_name(pr->mode, code);
        if (builtin != NULL) {
            return put_str(buffer, buffer_size, at, builtin);
        }
    }
    tmp[0] = 'i';
    tmp[1] = 'd';
    tmp[2] = '_';
    {
        static const char hex[] = "0123456789ABCDEF";
        tmp[3] = hex[(code >> 12) & 15];
        tmp[4] = hex[(code >> 8) & 15];
        tmp[5] = hex[(code >> 4) & 15];
        tmp[6] = hex[code & 15];
        tmp[7] = '\0';
    }
    return put_str(buffer, buffer_size, at, tmp);
}

static const char *const dim_types[18] = {"",       "Null",  "Integer", "Long", "Single", "Double", "Currency", "Date", "String",
                                          "Object", "Error", "Boolean", "Variant", "",    "Decimal", "",        "",     "Byte"};

static size_t put_type_name(char *buffer, size_t buffer_size, size_t at, uint32_t type_id)
{
    uint32_t flags = type_id & 0xE0u;

    type_id &= ~0xE0u & 0xFFu;
    if (type_id < 18) {
        at = put_str(buffer, buffer_size, at, dim_types[type_id]);
    }
    if (flags & 0x80u) {
        at = put_str(buffer, buffer_size, at, "Ptr");
    }
    return at;
}

#define IND16(off) peek_u16_at(pr->indirect_table, pr->indirect_size, (off), pr->big_endian)
#define IND32(off) peek_u32_at(pr->indirect_table, pr->indirect_size, (off), pr->big_endian)
#define IND8(off) ((size_t)(off) < pr->indirect_size ? pr->indirect_table[(off)] : 0u)

static size_t put_object_type(const vba_project *pr, char *buffer, size_t buffer_size, size_t at, size_t offset)
{
    uint32_t desc;
    uint32_t flags;

    if (pr->is64) {
        return at;
    }
    desc = IND32(offset);
    flags = IND16(desc);
    if (flags & 0x02u) {
        uint32_t id = IND8((size_t)desc + 6);

        if (id < 18) {
            return put_str(buffer, buffer_size, at, dim_types[id]);
        }
        {
            char tmp[24];
            static const char hex[] = "0123456789ABCDEF";
            int i;

            memcpy(tmp, "type_", 5);
            for (i = 0; i < 8; ++i) {
                tmp[5 + i] = hex[(desc >> (28 - 4 * i)) & 15];
            }
            tmp[13] = '\0';
            return put_str(buffer, buffer_size, at, tmp);
        }
    } else {
        uint32_t word = IND16((size_t)desc + 2);
        size_t offs;

        if (word == 0) {
            return at;
        }
        offs = (size_t)(word >> 2) * 10;
        if (offs + 4 > pr->object_size) {
            return at;
        }
        return put_id(pr, buffer, buffer_size, at, peek_u16_at(pr->object_table, pr->object_size, offs + 6, pr->big_endian));
    }
}

static size_t put_var(const vba_project *pr, char *buffer, size_t buffer_size, size_t at, uint32_t dword)
{
    uint32_t flag1 = IND8(dword);
    uint32_t flag2 = IND8((size_t)dword + 1);
    int has_as = (flag1 & 0x20u) != 0;
    int has_new = (flag2 & 0x20u) != 0;
    char tmp[512];
    size_t n = 0;

    at = put_id(pr, buffer, buffer_size, at, IND16((size_t)dword + 2));
    if (has_new || has_as) {
        if (has_new) {
            n = put_str(tmp, sizeof(tmp), n, has_as ? "New " : "New");
        }
        if (has_as) {
            size_t offs = pr->is64 ? 16 : 12;
            char type[256];
            size_t t = 0;

            if (IND16((size_t)dword + offs + 2) == 0xFFFFu) {
                t = put_type_name(type, sizeof(type), 0, IND8((size_t)dword + offs));
            } else {
                t = put_object_type(pr, type, sizeof(type), 0, (size_t)dword + offs);
            }
            finish(type, sizeof(type), t);
            if (t > 0) {
                n = put_str(tmp, sizeof(tmp), n, "As ");
                n = put_str(tmp, sizeof(tmp), n, type);
            }
        }
        finish(tmp, sizeof(tmp), n);
        if (n > 0) {
            at = put_str(buffer, buffer_size, at, " (");
            at = put_str(buffer, buffer_size, at, tmp);
            at = put_str(buffer, buffer_size, at, ")");
        }
    }
    return at;
}

static size_t put_arg(const vba_project *pr, char *buffer, size_t buffer_size, size_t at, uint32_t arg)
{
    uint32_t flags = IND16(arg);
    size_t offs = pr->is64 ? 4 : 0;
    uint32_t type = IND32((size_t)arg + offs + 12);
    uint32_t opts = IND16((size_t)arg + offs + 24);

    if (opts & 0x0200u) {
        at = put_str(buffer, buffer_size, at, "Optional ");
    }
    if (opts & 0x0002u) {
        at = put_str(buffer, buffer_size, at, "ByRef ");
    }
    if (opts & 0x0004u) {
        at = put_str(buffer, buffer_size, at, "ByVal ");
    }
    at = put_id(pr, buffer, buffer_size, at, IND16((size_t)arg + 2));
    if (flags & 0x0020u) {
        at = put_str(buffer, buffer_size, at, " As ");
        if (type & 0xFFFF0000u) {
            at = put_type_name(buffer, buffer_size, at, type & 0xFFu);
        }
    }
    return at;
}

static size_t put_func(const vba_project *pr, char *buffer, size_t buffer_size, size_t at, uint32_t dword, uint32_t op_type)
{
    uint32_t flags = IND16(dword);
    size_t offs2 = ((pr->mode & 0xFFu) > 5 ? 4 : 0) + (pr->is64 ? 16 : 0);
    uint32_t arg = IND32((size_t)dword + offs2 + 36);
    uint32_t ret = IND32((size_t)dword + offs2 + 40);
    uint32_t decl = IND16((size_t)dword + offs2 + 44);
    uint32_t copts = IND8((size_t)dword + offs2 + 54);
    uint32_t new_flags = IND8((size_t)dword + offs2 + 57);
    int has_declare = 0;
    size_t count = 0;

    at = put_str(buffer, buffer_size, at, "(");
    if ((pr->mode & 0xFFu) > 5) {
        if ((new_flags & 0x02u) == 0 && !pr->is64) {
            at = put_str(buffer, buffer_size, at, "Private ");
        }
        if (new_flags & 0x04u) {
            at = put_str(buffer, buffer_size, at, "Friend ");
        }
    } else if ((flags & 0x0008u) == 0) {
        at = put_str(buffer, buffer_size, at, "Private ");
    }
    if (op_type & 0x04u) {
        at = put_str(buffer, buffer_size, at, "Public ");
    }
    if (flags & 0x0080u) {
        at = put_str(buffer, buffer_size, at, "Static ");
    }
    if ((copts & 0x90u) == 0 && decl != 0xFFFFu && !pr->is64) {
        has_declare = 1;
        at = put_str(buffer, buffer_size, at, "Declare ");
    }
    if ((pr->mode & 0xFFu) > 5 && (new_flags & 0x20u)) {
        at = put_str(buffer, buffer_size, at, "PtrSafe ");
    }
    if (flags & 0x1000u) {
        at = put_str(buffer, buffer_size, at, op_type == 2 || op_type == 6 ? "Function " : "Sub ");
    } else if (flags & 0x2000u) {
        at = put_str(buffer, buffer_size, at, "Property Get ");
    } else if (flags & 0x4000u) {
        at = put_str(buffer, buffer_size, at, "Property Let ");
    } else if (flags & 0x8000u) {
        at = put_str(buffer, buffer_size, at, "Property Set ");
    }
    at = put_id(pr, buffer, buffer_size, at, IND16((size_t)dword + 2));
    if (has_declare) {
        at = put_str(buffer, buffer_size, at, " Lib \"");
        at = put_id(pr, buffer, buffer_size, at, peek_u16_at(pr->declaration_table, pr->declaration_size, (size_t)decl + 2, pr->big_endian));
        at = put_str(buffer, buffer_size, at, "\" ");
    }
    at = put_str(buffer, buffer_size, at, "(");
    while (arg != 0xFFFFFFFFu && arg != 0 && (size_t)arg + 26 < pr->indirect_size && count < 256) {
        if (count++) {
            at = put_str(buffer, buffer_size, at, ", ");
        }
        at = put_arg(pr, buffer, buffer_size, at, arg);
        arg = IND32((size_t)arg + 20);
    }
    at = put_str(buffer, buffer_size, at, ")");
    if (flags & 0x0020u) {
        at = put_str(buffer, buffer_size, at, " As ");
        if ((ret & 0xFFFF0000u) == 0xFFFF0000u) {
            at = put_type_name(buffer, buffer_size, at, ret & 0xFFu);
        } else {
            at = put_id(pr, buffer, buffer_size, at, IND16((size_t)ret + 6));
        }
    }
    return put_str(buffer, buffer_size, at, ")");
}

static size_t vba_resolver(void *context, const xxbyte_instruction *insn, uint32_t index, char *buffer, size_t buffer_size)
{
    const vba_project *pr = (const vba_project *)context;
    const xxbyte_operand *op = &insn->operands[index];
    uint32_t value = (uint32_t)op->value;
    size_t at = 0;

    if (op->type == XXBYTE_OPERAND_BYTES && op->kind == XXBYTE_VBA_KIND_STRING) {
        if (pr->codepage == NULL || insn->code == NULL) {
            return 0;
        }
        at = put_utf8(buffer, buffer_size, 0, '"');
        at = put_cp(pr, buffer, buffer_size, at, insn->code + op->value, op->size, 1);
        at = put_utf8(buffer, buffer_size, at, '"');
        return finish(buffer, buffer_size, at);
    }
    if (op->type != XXBYTE_OPERAND_INDEX) {
        return 0;
    }
    switch (op->kind) {
        case XXBYTE_VBA_INDEX_IDENTIFIER: {
            int32_t i = xxbyte_vba_identifier_index(pr->mode, value);

            if (i < 0 || (size_t)i >= pr->id_count) {
                return 0;
            }
            at = put_cp(pr, buffer, buffer_size, 0, pr->ids[i].p, pr->ids[i].n, 0);
            break;
        }
        case XXBYTE_VBA_INDEX_OBJECT:
            if (insn->id == XXBYTE_VBA_ID_OPEN || (size_t)value + 8 > pr->object_size) {
                return 0;
            }
            at = put_id(pr, buffer, buffer_size, 0, peek_u16_at(pr->object_table, pr->object_size, (size_t)value + 6, pr->big_endian));
            break;
        case XXBYTE_VBA_INDEX_RECORD:
            if ((size_t)value + 20 > pr->indirect_size) {
                return 0;
            }
            if ((IND16((size_t)value + 18) & 1u) == 0) {
                at = put_str(buffer, buffer_size, at, "(Private) ");
            }
            at = put_id(pr, buffer, buffer_size, at, IND16((size_t)value + 2));
            break;
        case XXBYTE_VBA_INDEX_TYPE: {
            uint32_t id;

            if ((size_t)value + 7 > pr->indirect_size) {
                return 0;
            }
            id = IND8((size_t)value + 6);
            at = put_str(buffer, buffer_size, at, "(As ");
            if (id < 18) {
                at = put_str(buffer, buffer_size, at, dim_types[id]);
            } else {
                return 0;
            }
            at = put_str(buffer, buffer_size, at, ")");
            break;
        }
        case XXBYTE_VBA_INDEX_VARIABLE:
            if ((size_t)value + 16 > pr->indirect_size) {
                return 0;
            }
            at = put_var(pr, buffer, buffer_size, 0, value);
            break;
        case XXBYTE_VBA_INDEX_FUNCTION:
            if ((size_t)value + 61 > pr->indirect_size) {
                return 0;
            }
            at = put_func(pr, buffer, buffer_size, 0, value, insn->opcode >> 10);
            break;
        default: return 0;
    }
    if (at == 0) {
        /* an empty name; keep something visible */
        return 0;
    }
    return finish(buffer, buffer_size, at);
}

/* ---- dir stream ---- */

typedef struct vba_module {
    uint16_t stream[32];
    size_t stream_len;
} vba_module;

static void append_utf16(xx_buf_t *out, const uint16_t *s, size_t n)
{
    size_t i;

    for (i = 0; i < n; ++i) {
        uint32_t c = s[i];

        if (c < 0x80) {
            xx_buf_append_char(out, (char)(c < 0x20 ? '?' : c));
        } else if (c < 0x800) {
            xx_buf_append_char(out, (char)(0xC0 | (c >> 6)));
            xx_buf_append_char(out, (char)(0x80 | (c & 0x3F)));
        } else {
            xx_buf_append_char(out, (char)(0xE0 | (c >> 12)));
            xx_buf_append_char(out, (char)(0x80 | ((c >> 6) & 0x3F)));
            xx_buf_append_char(out, (char)(0x80 | (c & 0x3F)));
        }
    }
}

static void append_path(xx_buf_t *out, const cfb *f, uint32_t entry)
{
    uint32_t chain[32];
    size_t depth = 0;
    size_t i;

    while (entry != CFB_FREE && entry != 0 && entry < f->entry_count && depth < 32) {
        chain[depth++] = entry;
        entry = f->entries[entry].parent;
    }
    for (i = depth; i > 0; --i) {
        append_utf16(out, f->entries[chain[i - 1]].name, f->entries[chain[i - 1]].name_len);
        if (i > 1) {
            xx_buf_append_char(out, '/');
        }
    }
}

static xxbyte_status list_module(vba_project *pr, const uint8_t *m, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    vba_reader r;
    size_t offset;
    uint32_t magic, lines, line;
    size_t pcode_start;
    int be;
    uint32_t version;
    uint32_t vba_version;

    if (size < 0x50) {
        xx_buf_append_str(out, "; module stream too short\n");
        return XXBYTE_STATUS_OK;
    }
    be = le16(m + 2) > 0xFF;
    pr->big_endian = be;
    r.p = m;
    r.size = size;
    r.be = be;
    r.bad = 0;
    version = pr->version;
    vba_version = pr->mode & 0xFFu;
    pr->object_table = pr->indirect_table = pr->declaration_table = NULL;
    pr->object_size = pr->indirect_size = pr->declaration_size = 0;
    if (vba_version >= 6) {
        size_t table_start;
        uint32_t n;

        if (pr->is64) {
            n = peek_u32_at(m, size, 0x43, be);
            pr->declaration_table = m + 0x47;
            pr->declaration_size = n <= size - 0x47 ? n : 0;
            table_start = (size_t)peek_u32_at(m, size, 0x11, be) + 12;
        } else {
            n = peek_u32_at(m, size, 0x3F, be);
            pr->declaration_table = m + 0x43;
            pr->declaration_size = n <= size - 0x43 ? n : 0;
            table_start = (size_t)peek_u32_at(m, size, 0x11, be) + 10;
        }
        n = peek_u32_at(m, size, table_start, be);
        table_start += 4;
        if (table_start <= size && n <= size - table_start) {
            pr->indirect_table = m + table_start;
            pr->indirect_size = n;
        }
        table_start = (size_t)peek_u32_at(m, size, 0x05, be) + 0x8A;
        n = peek_u32_at(m, size, table_start, be);
        table_start += 4;
        if (table_start <= size && n <= size - table_start) {
            pr->object_table = m + table_start;
            pr->object_size = n;
        }
        offset = 0x19;
    } else {
        size_t offs;
        uint32_t n;

        r.pos = 11;
        n = peek_u32_at(m, size, 11, be);
        if (n <= size - 15) {
            pr->declaration_table = m + 15;
            pr->declaration_size = n;
        }
        skip_structure(&r, 1, 1, 0);
        skip(&r, 64);
        skip_structure(&r, 0, 16, 0);
        skip_structure(&r, 1, 1, 0);
        skip(&r, 6);
        skip_structure(&r, 1, 1, 0);
        offs = r.pos + 8;
        n = peek_u32_at(m, size, offs, be);
        {
            size_t ts = (size_t)n + 14;
            uint32_t len = peek_u32_at(m, size, (size_t)n + 10, be);

            if (ts <= size && len <= size - ts) {
                pr->indirect_table = m + ts;
                pr->indirect_size = len;
            }
        }
        n = peek_u32_at(m, size, r.pos, be);
        offs = (size_t)n + 0x8A;
        n = peek_u32_at(m, size, offs, be);
        offs += 4;
        if (offs <= size && n <= size - offs) {
            pr->object_table = m + offs;
            pr->object_size = n;
        }
        offset = r.pos + 77;
        if (r.bad) {
            xx_buf_append_str(out, "; module header truncated\n");
            return XXBYTE_STATUS_OK;
        }
    }
    (void)version;
    r.pos = (size_t)peek_u32_at(m, size, offset, be) + 0x3C;
    r.bad = 0;
    magic = rd_u16(&r);
    if (r.bad || magic != 0xCAFE) {
        xx_buf_append_str(out, "; no p-code (performance cache missing or not recognized)\n");
        return XXBYTE_STATUS_OK;
    }
    skip(&r, 2);
    lines = rd_u16(&r);
    pcode_start = r.pos + (size_t)lines * 12 + 10;
    xx_buf_appendf(out, "; %u lines\n", (unsigned)lines);
    for (line = 0; line < lines && !r.bad; ++line) {
        uint32_t length, line_offset;
        size_t start;
        xxbyte_status st;

        skip(&r, 4);
        length = rd_u16(&r);
        skip(&r, 2);
        line_offset = rd_u32(&r);
        if (r.bad) {
            break;
        }
        xx_buf_appendf(out, "; line %u\n", (unsigned)line);
        if (length == 0) {
            continue;
        }
        start = pcode_start + line_offset;
        if (start > size || length > size - start) {
            xx_buf_append_str(out, "; line runs past the end of the stream\n");
            continue;
        }
        st = xxbyte_disasm_buf(XXBYTE_FAMILY_VBA, pr->mode | (be ? XXBYTE_VBA_MODE_BIG_ENDIAN : 0u), m + start, length, start, listing_flags,
                               (listing_flags & XXBYTE_LISTING_EXACT) ? NULL : vba_resolver, pr, out);
        if (st != XXBYTE_STATUS_OK) {
            return st;
        }
    }
    return XXBYTE_STATUS_OK;
}

static xxbyte_status list_project(const cfb *f, uint32_t vba, uint32_t mode, uint32_t listing_flags, xx_buf_t *out)
{
    uint32_t dir_entry = cfb_find_child_ascii(f, vba, "dir");
    uint32_t project_entry = cfb_find_child_ascii(f, vba, "_VBA_PROJECT");
    uint8_t *dir_packed = NULL;
    uint8_t *dir = NULL;
    uint8_t *project = NULL;
    size_t packed_size = 0, dir_size = 0, project_size = 0;
    vba_module *modules = NULL;
    size_t module_count = 0, module_cap = 0;
    vba_project pr;
    size_t pos = 0;
    uint32_t syskind = 1;
    uint32_t codepage = 1252;
    size_t i;
    xxbyte_status status = XXBYTE_STATUS_OK;

    memset(&pr, 0, sizeof(pr));
    xx_buf_append_str(out, "; VBA project ");
    append_path(out, f, vba);
    xx_buf_append_char(out, '\n');
    if (dir_entry == CFB_FREE || project_entry == CFB_FREE) {
        xx_buf_append_str(out, "; dir or _VBA_PROJECT stream missing\n");
        return XXBYTE_STATUS_OK;
    }
    dir_packed = cfb_read_entry(f, dir_entry, &packed_size);
    project = cfb_read_entry(f, project_entry, &project_size);
    if (dir_packed != NULL) {
        dir = ovba_decompress(dir_packed, packed_size, &dir_size);
    }
    if (dir == NULL || project == NULL || project_size < 8) {
        xx_buf_append_str(out, "; dir or _VBA_PROJECT stream unreadable\n");
        goto done;
    }
    /* dir records: always little-endian */
    while (pos + 6 <= dir_size) {
        uint32_t tag = le16(dir + pos);
        uint32_t len = le32(dir + pos + 2);

        if (tag == 9) {
            len = 6; /* PROJECTVERSION: the size field covers only Reserved */
        }
        pos += 6;
        if (len > dir_size - pos) {
            break;
        }
        if (tag == 1 && len >= 4) {
            syskind = le32(dir + pos);
        } else if (tag == 3 && len >= 2) {
            codepage = le16(dir + pos);
        } else if (tag == 0x32 && len >= 2) {
            if (module_count == module_cap) {
                size_t cap = module_cap ? module_cap * 2 : 16;
                vba_module *grown = (vba_module *)xx_mem_alloc(cap * sizeof(vba_module));

                if (grown == NULL) {
                    status = XXBYTE_STATUS_OUT_OF_MEMORY;
                    goto done;
                }
                if (module_count) {
                    memcpy(grown, modules, module_count * sizeof(vba_module));
                }
                xx_mem_free(modules);
                modules = grown;
                module_cap = cap;
            }
            modules[module_count].stream_len = len / 2 > 31 ? 31 : len / 2;
            for (i = 0; i < modules[module_count].stream_len; ++i) {
                modules[module_count].stream[i] = (uint16_t)le16(dir + pos + 2 * i);
            }
            ++module_count;
        }
        pos += len;
    }
    pr.version = le16(project + 2);
    pr.is64 = syskind == 3;
    if (mode != XXBYTE_MODE_AUTO) {
        pr.mode = mode & ~(uint32_t)XXBYTE_VBA_MODE_BIG_ENDIAN;
        pr.is64 = (mode & XXBYTE_VBA_MODE_64BIT) != 0;
    } else {
        uint32_t v;
        int be = le16(project + 5) == 0x000E;

        v = be ? (uint32_t)project[2] << 8 | project[3] : pr.version;
        if (v >= 0x6B) {
            pr.mode = v >= 0x97 ? XXBYTE_VBA_MODE_VBA7 : XXBYTE_VBA_MODE_VBA6;
        } else {
            pr.mode = XXBYTE_VBA_MODE_VBA5;
        }
        if (pr.is64) {
            pr.mode = XXBYTE_VBA_MODE_VBA7_64;
        }
        pr.version = v;
    }
    if (pr.is64 && (pr.mode & 0xFFu) != 7) {
        pr.mode = XXBYTE_VBA_MODE_VBA7_64;
    }
    pr.codepage = xx_codepage_by_number(codepage);
    read_identifiers(&pr, project, project_size);
    xx_buf_appendf(out, "; _VBA_PROJECT version 0x%04X, %s, code page %u, %u modules, %u identifiers\n", (unsigned)pr.version, xxbyte_vba_mode_name(pr.mode), (unsigned)codepage,
                   (unsigned)module_count, (unsigned)pr.id_count);
    for (i = 0; i < module_count && status == XXBYTE_STATUS_OK; ++i) {
        uint32_t e = cfb_find_child(f, vba, modules[i].stream, modules[i].stream_len);
        uint8_t *m;
        size_t m_size = 0;

        xx_buf_append_str(out, "\n; module ");
        append_utf16(out, modules[i].stream, modules[i].stream_len);
        if (e == CFB_FREE) {
            xx_buf_append_str(out, ": stream missing\n");
            continue;
        }
        m = cfb_read_entry(f, e, &m_size);
        if (m == NULL) {
            xx_buf_append_str(out, ": stream unreadable\n");
            continue;
        }
        xx_buf_appendf(out, ", %u bytes\n", (unsigned)m_size);
        status = list_module(&pr, m, m_size, listing_flags, out);
        xx_mem_free(m);
    }
done:
    xx_mem_free(modules);
    xx_mem_free(pr.ids);
    xx_mem_free(dir);
    xx_mem_free(dir_packed);
    xx_mem_free(project);
    return status;
}

/* ---- OOXML: the zip entry .../vbaProject.bin ---- */

static int ends_with_ci(const uint8_t *name, size_t n, const char *suffix)
{
    size_t k = strlen(suffix);
    size_t i;

    if (n < k) {
        return 0;
    }
    for (i = 0; i < k; ++i) {
        uint8_t a = name[n - k + i];
        uint8_t b = (uint8_t)suffix[i];

        if (a >= 'A' && a <= 'Z') {
            a = (uint8_t)(a + 32);
        }
        if (b >= 'A' && b <= 'Z') {
            b = (uint8_t)(b + 32);
        }
        if (a != b) {
            return 0;
        }
    }
    return n == k || name[n - k - 1] == '/';
}

/* Extracts the first vbaProject.bin of a zip file. Returns NULL when the
 * file is no zip or has none; *status tells why. */
static uint8_t *zip_vba_project(const uint8_t *data, size_t size, size_t *out_size, xxbyte_status *status)
{
    size_t eocd;
    size_t scan_floor = size > 65557 ? size - 65557 : 0;
    uint32_t entries, cd_offset, k;
    size_t pos;

    *status = XXBYTE_STATUS_UNSUPPORTED_FORMAT;
    if (size < 22 || le32(data) != 0x04034B50u) {
        return NULL;
    }
    for (eocd = size - 22;; --eocd) {
        if (le32(data + eocd) == 0x06054B50u) {
            break;
        }
        if (eocd == scan_floor) {
            return NULL;
        }
    }
    entries = le16(data + eocd + 10);
    cd_offset = le32(data + eocd + 16);
    pos = cd_offset;
    for (k = 0; k < entries; ++k) {
        uint32_t method, csize, usize, nlen, elen, clen, local;
        size_t lpos, start;
        uint8_t *buf;
        size_t got = 0;

        if (pos + 46 > size || le32(data + pos) != 0x02014B50u) {
            *status = XXBYTE_STATUS_INVALID_INSTRUCTION;
            return NULL;
        }
        method = le16(data + pos + 10);
        csize = le32(data + pos + 20);
        usize = le32(data + pos + 24);
        nlen = le16(data + pos + 28);
        elen = le16(data + pos + 30);
        clen = le16(data + pos + 32);
        local = le32(data + pos + 42);
        if (pos + 46 + nlen > size) {
            *status = XXBYTE_STATUS_INVALID_INSTRUCTION;
            return NULL;
        }
        if (!ends_with_ci(data + pos + 46, nlen, "vbaProject.bin") && !ends_with_ci(data + pos + 46, nlen, "vbaProject.otm")) {
            pos += 46 + (size_t)nlen + elen + clen;
            continue;
        }
        lpos = local;
        if (lpos + 30 > size || le32(data + lpos) != 0x04034B50u) {
            *status = XXBYTE_STATUS_INVALID_INSTRUCTION;
            return NULL;
        }
        start = lpos + 30 + le16(data + lpos + 26) + le16(data + lpos + 28);
        if (start > size || csize > size - start || usize > CFB_MAX_STREAM) {
            *status = XXBYTE_STATUS_TRUNCATED;
            return NULL;
        }
        buf = (uint8_t *)xx_mem_alloc(usize ? usize : 1);
        if (buf == NULL) {
            *status = XXBYTE_STATUS_OUT_OF_MEMORY;
            return NULL;
        }
        if (method == 0 && csize == usize) {
            memcpy(buf, data + start, usize);
            got = usize;
        } else if (method != 8 || xxbyte_inflate(data + start, csize, 0, buf, usize, &got, NULL) != XXBYTE_STATUS_OK || got != usize) {
            xx_mem_free(buf);
            *status = XXBYTE_STATUS_UNSUPPORTED_FORMAT;
            return NULL;
        }
        *out_size = got;
        *status = XXBYTE_STATUS_OK;
        return buf;
    }
    return NULL;
}

xxbyte_status xxbyte_vba_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    cfb f;
    xxbyte_status status;
    size_t i;
    size_t projects = 0;
    uint8_t *inner = NULL;
    size_t inner_size = 0;

    if (size >= 4 && le32(data) == 0x04034B50u) {
        inner = zip_vba_project(data, size, &inner_size, &status);
        if (inner == NULL) {
            return status;
        }
        data = inner;
        size = inner_size;
    }
    status = cfb_open(&f, data, size);
    if (status != XXBYTE_STATUS_OK) {
        xx_mem_free(inner);
        return status;
    }
    if (mode != XXBYTE_MODE_AUTO && mode == XXBYTE_VBA_MODE_DEFAULT) {
        mode = XXBYTE_MODE_AUTO;
    }
    for (i = 1; i < f.entry_count && status == XXBYTE_STATUS_OK; ++i) {
        if (f.entries[i].type == 1 && name_is_ascii(&f.entries[i], "VBA") && cfb_find_child_ascii(&f, (uint32_t)i, "dir") != CFB_FREE) {
            if (projects++) {
                xx_buf_append_char(out, '\n');
            }
            status = list_project(&f, (uint32_t)i, mode, listing_flags, out);
        }
    }
    cfb_free(&f);
    xx_mem_free(inner);
    if (status == XXBYTE_STATUS_OK && projects == 0) {
        return XXBYTE_STATUS_UNSUPPORTED_FORMAT;
    }
    return status;
}

#endif
