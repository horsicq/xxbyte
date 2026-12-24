/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * OLE compound file reader ([MS-CFB]), shared by the VBA project listing
 * (xxbyte_vba_file.c) and the Excel 4.0 macro listing (xxbyte_xlm_file.c).
 * Included, not compiled on its own: every function is static inline, so
 * an includer that does not use one gets no unused-function warning, and a
 * build with only one of the two families has no extra symbols.
 * The includer provides <string.h>, xx_mem_alloc/xx_mem_free and
 * xxbyte_status.
 */

#define CFB_FREE 0xFFFFFFFFu
#define CFB_END 0xFFFFFFFEu
#define CFB_MAX_STREAM (64u * 1024u * 1024u)
#define CFB_MAX_ENTRIES 65536u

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

static inline uint32_t le16(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8;
}

static inline uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static inline const uint8_t *cfb_sector(const cfb *f, uint32_t sector)
{
    uint64_t off = ((uint64_t)sector + 1) * f->sector_size;

    if (sector >= 0xFFFFFFFAu || off >= f->size) {
        return NULL;
    }
    return f->data + off;
}

/* Copies a FAT chain into a new buffer of exactly size bytes. A sector cut
 * short by the end of the file reads as zeros. */
static inline uint8_t *cfb_read_chain(const cfb *f, uint32_t start, uint64_t size, int mini)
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
static inline uint8_t *cfb_read_full_chain(const cfb *f, uint32_t start, size_t *size)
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

static inline void cfb_free(cfb *f)
{
    xx_mem_free(f->fat);
    xx_mem_free(f->minifat);
    xx_mem_free(f->entries);
    xx_mem_free(f->ministream);
    memset(f, 0, sizeof(*f));
}

static inline xxbyte_status cfb_open(cfb *f, const uint8_t *data, size_t size)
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

static inline uint16_t fold16(uint16_t c)
{
    return c >= 'a' && c <= 'z' ? (uint16_t)(c - 32) : c;
}

static inline int name_is(const cfb_entry *e, const uint16_t *name, size_t len)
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

static inline int name_is_ascii(const cfb_entry *e, const char *name)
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
static inline uint32_t cfb_find_child(const cfb *f, uint32_t storage, const uint16_t *name, size_t len)
{
    size_t i;

    for (i = 1; i < f->entry_count; ++i) {
        if (f->entries[i].parent == storage && f->entries[i].type == 2 && name_is(&f->entries[i], name, len)) {
            return (uint32_t)i;
        }
    }
    return CFB_FREE;
}

static inline uint32_t cfb_find_child_ascii(const cfb *f, uint32_t storage, const char *name)
{
    uint16_t w[32];
    size_t n = strlen(name);
    size_t i;

    for (i = 0; i < n && i < 32; ++i) {
        w[i] = (uint8_t)name[i];
    }
    return cfb_find_child(f, storage, w, n);
}

static inline uint8_t *cfb_read_entry(const cfb *f, uint32_t index, size_t *size)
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
