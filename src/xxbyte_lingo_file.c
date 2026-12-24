/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Director movies and casts: the RIFX/XFIR container with an mmap, and the
 * Afterburner form (Fver, Fcdr, ABMP, FGEI). The chunk layouts and the way
 * casts, script contexts and scripts are found follow ProjectorRays
 * (MPL-2.0; read for the facts, not copied), so that the listing matches
 * its .lasm output.
 */

#include "xxbyte_lingo_internal.h"

#if XXBYTE_USE_LINGO

#include <xxbyte/xxbyte_xxfc.h>
#include <xxfclib/memory/xx_memory.h>

#include <string.h>

#define FOURCC(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))
#define TAG_RIFX FOURCC('R', 'I', 'F', 'X')
#define TAG_XFIR FOURCC('X', 'F', 'I', 'R')

#define LG_MAX_CHUNKS 1000000u
#define LG_MAX_INFLATE (256u * 1024u * 1024u) /* all decompressed chunks together */
#define LG_MAX_NAMES 65536u
#define LG_MAX_DEPTH 8

typedef struct lg_guid {
    uint32_t d1;
    uint16_t d2, d3;
    uint8_t d4[8];
} lg_guid;

static const lg_guid guid_zlib = {0xAC99E904u, 0x0070u, 0x0B36u, {0x00, 0x00, 0x08, 0x00, 0x07, 0x37, 0x7A, 0x34}};

typedef struct lg_chunk {
    uint32_t tag;
    int32_t id;
    uint32_t len, ulen;
    int64_t offset;
    uint32_t ctype;
    int loaded;
    const uint8_t *data;
    size_t size;
    uint8_t *owned;
} lg_chunk;

typedef struct lg_cur {
    const uint8_t *p;
    size_t n, pos;
    int le, bad;
} lg_cur;

typedef struct lg_names {
    uint32_t count;
    const uint8_t **name;
    uint8_t *len;
} lg_names;

typedef struct lg_handler {
    int16_t name;
    uint32_t len, off;
    uint16_t argc, locc, globc;
    uint32_t argo, loco, globo;
} lg_handler;

typedef struct lg_script lg_script;
struct lg_script {
    int32_t section;
    const uint8_t *d;
    size_t n;
    int ok;
    const char *error;
    uint32_t flags;
    int16_t number, parent, factory_name;
    uint16_t nprops, nglobs, nhandlers, nlits;
    uint32_t props_off, globs_off, lits_off, lits_data_off;
    lg_handler *h;
    const lg_names *names;
    lg_script **children;
    uint32_t nchildren;
    int listed;
};

typedef struct lg_member {
    int32_t id;
    uint32_t type, script_type, script_id;
    const uint8_t *name;
    uint32_t name_len;
} lg_member;

typedef struct lg_ctx {
    int32_t section;
    uint32_t tag;
    uint32_t count;
    int32_t *entries;
    lg_script **scripts; /* per entry, NULL for an empty slot */
    int32_t lnam;
    lg_names names;
    int used;
    const char *error;
} lg_ctx;

typedef struct lg_file {
    const uint8_t *d;
    size_t n;
    int le, ab;
    uint32_t codec;
    lg_chunk *ch;
    size_t count, cap;
    size_t ils_body;
    uint8_t *ils;
    lg_guid *guids;
    uint32_t guid_count;
    size_t inflated;
    uint32_t version, internal_version, min_member;
    uint32_t key_count;
    const uint8_t *key;
    lg_ctx **ctxs; /* each allocated alone: scripts point at their names */
    size_t nctx;
    lg_script **scripts;
    size_t nscripts;
    xx_buf_t *out;
    uint32_t flags;
    size_t lasm; /* characters of .lasm text written (not "; " lines) */
    int indent;
    char error[200];
} lg_file;

/* ---- byte reads ---- */

static int cur_need(lg_cur *c, size_t k)
{
    if (c->bad || c->pos > c->n || c->n - c->pos < k) {
        c->bad = 1;
        return 0;
    }
    return 1;
}

static uint32_t cur_u8(lg_cur *c)
{
    if (!cur_need(c, 1)) return 0;
    return c->p[c->pos++];
}

static uint32_t cur_u16(lg_cur *c)
{
    const uint8_t *p;
    if (!cur_need(c, 2)) return 0;
    p = c->p + c->pos;
    c->pos += 2;
    return c->le ? (uint32_t)p[0] | ((uint32_t)p[1] << 8) : ((uint32_t)p[0] << 8) | p[1];
}

static uint32_t cur_u32(lg_cur *c)
{
    const uint8_t *p;
    if (!cur_need(c, 4)) return 0;
    p = c->p + c->pos;
    c->pos += 4;
    return c->le ? (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24)
                 : ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static uint32_t cur_var(lg_cur *c)
{
    uint32_t v = 0, b;
    do {
        b = cur_u8(c);
        v = (v << 7) | (b & 0x7Fu);
    } while ((b & 0x80u) && !c->bad);
    return v;
}

static void cur_seek(lg_cur *c, size_t pos)
{
    c->pos = pos;
}

static void cur_init(lg_cur *c, const uint8_t *p, size_t n, int le)
{
    c->p = p;
    c->n = n;
    c->pos = 0;
    c->le = le;
    c->bad = 0;
}

static uint32_t be16(const uint8_t *p)
{
    return ((uint32_t)p[0] << 8) | p[1];
}

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static int fail(lg_file *f, const char *text)
{
    if (!f->error[0]) {
        size_t k = strlen(text);
        if (k >= sizeof(f->error)) k = sizeof(f->error) - 1;
        memcpy(f->error, text, k);
        f->error[k] = 0;
    }
    return 0;
}

static void put_tag(xx_buf_t *out, uint32_t tag)
{
    int i;
    for (i = 24; i >= 0; i -= 8) {
        char ch = (char)((tag >> i) & 0xFFu);
        xx_buf_append_char(out, ch >= 0x20 && ch < 0x7F ? ch : '?');
    }
}

/* ---- chunk table ---- */

static int add_chunk(lg_file *f, uint32_t tag, int32_t id, uint32_t len, uint32_t ulen, int64_t offset, uint32_t ctype)
{
    lg_chunk *c;
    if (f->count == f->cap) {
        size_t cap = f->cap ? f->cap * 2 : 64;
        lg_chunk *n;
        if (cap > LG_MAX_CHUNKS) return fail(f, "too many chunks");
        n = (lg_chunk *)xx_mem_alloc(cap * sizeof(*n));
        if (!n) return fail(f, "out of memory");
        if (f->count) memcpy(n, f->ch, f->count * sizeof(*n));
        xx_mem_free(f->ch);
        f->ch = n;
        f->cap = cap;
    }
    c = &f->ch[f->count++];
    memset(c, 0, sizeof(*c));
    c->tag = tag;
    c->id = id;
    c->len = len;
    c->ulen = ulen;
    c->offset = offset;
    c->ctype = ctype;
    return 1;
}

/* the chunk an id names (the last entry for it, as a map would keep) */
static lg_chunk *find_id(lg_file *f, int32_t id)
{
    size_t i = f->count;
    while (i--)
        if (f->ch[i].id == id) return &f->ch[i];
    return NULL;
}

/* the first chunk with a tag */
static lg_chunk *first_tag(lg_file *f, uint32_t tag)
{
    size_t i;
    for (i = 0; i < f->count; ++i) {
        if (f->ch[i].tag == tag) {
            lg_chunk *c = find_id(f, f->ch[i].id);
            return c && c->tag == tag ? c : NULL;
        }
    }
    return NULL;
}

static int guid_eq(const lg_guid *a, const lg_guid *b)
{
    return a->d1 == b->d1 && a->d2 == b->d2 && a->d3 == b->d3 && memcmp(a->d4, b->d4, 8) == 0;
}

/* inflates a zlib stream into a new buffer of capacity cap; *got the size */
static uint8_t *inflate_new(lg_file *f, const uint8_t *in, size_t in_size, size_t cap, size_t *got)
{
    uint8_t *buf;
    xxbyte_status st;
    if (cap > LG_MAX_INFLATE || f->inflated > LG_MAX_INFLATE - cap) {
        fail(f, "decompressed data too large");
        return NULL;
    }
    buf = (uint8_t *)xx_mem_alloc(cap ? cap : 1);
    if (!buf) {
        fail(f, "out of memory");
        return NULL;
    }
    st = xxbyte_inflate(in, in_size, 1, buf, cap, got, NULL);
    if (st != XXBYTE_STATUS_OK) {
        xx_mem_free(buf);
        fail(f, "zlib data does not decompress");
        return NULL;
    }
    f->inflated += cap;
    return buf;
}

/* The data of chunk (tag, id), or NULL (f->error set). */
static lg_chunk *get_chunk(lg_file *f, uint32_t tag, int32_t id)
{
    lg_chunk *c = find_id(f, id);
    if (!c) {
        fail(f, "a referenced chunk does not exist");
        return NULL;
    }
    if (c->tag != tag) {
        fail(f, "a referenced chunk has another type");
        return NULL;
    }
    if (c->loaded) return c;
    if (!f->ab) {
        lg_cur r;
        if (c->offset < 0 || (uint64_t)c->offset > f->n || f->n - (size_t)c->offset < 8) {
            fail(f, "a chunk lies past the end of the file");
            return NULL;
        }
        cur_init(&r, f->d, f->n, f->le);
        cur_seek(&r, (size_t)c->offset);
        if (cur_u32(&r) != c->tag || cur_u32(&r) != c->len) {
            fail(f, "a chunk header does not match the memory map");
            return NULL;
        }
        if (f->n - (size_t)c->offset - 8 < c->len) {
            fail(f, "a chunk runs past the end of the file");
            return NULL;
        }
        c->data = f->d + c->offset + 8;
        c->size = c->len;
    } else {
        int64_t pos = c->offset + (int64_t)f->ils_body;
        if (pos < 0 || (uint64_t)pos > f->n || f->n - (size_t)pos < c->len) {
            fail(f, "a chunk lies past the end of the file");
            return NULL;
        }
        if (c->len == 0 && c->ulen == 0) {
            c->data = f->d + pos;
            c->size = 0;
        } else if (c->ctype < f->guid_count && guid_eq(&f->guids[c->ctype], &guid_zlib)) {
            size_t got = 0;
            c->owned = inflate_new(f, f->d + pos, c->len, c->ulen, &got);
            if (!c->owned) return NULL;
            if (got != c->ulen) {
                fail(f, "a chunk decompresses to another length");
                return NULL;
            }
            c->data = c->owned;
            c->size = got;
        } else {
            /* stored (or compressed in a way scripts never are) */
            c->data = f->d + pos;
            c->size = c->len;
        }
    }
    c->loaded = 1;
    return c;
}

static int chunk_exists(lg_file *f, uint32_t tag, int32_t id)
{
    lg_chunk *c = find_id(f, id);
    return c && c->tag == tag;
}

/* ---- maps ---- */

static int read_mmap(lg_file *f)
{
    lg_cur r;
    uint32_t mmap_off, count, i;
    cur_init(&r, f->d, f->n, f->le);
    cur_seek(&r, 12);
    if (cur_u32(&r) != FOURCC('i', 'm', 'a', 'p')) return fail(f, "no imap chunk");
    cur_u32(&r);
    cur_u32(&r);
    mmap_off = cur_u32(&r);
    if (r.bad) return fail(f, "truncated imap chunk");
    cur_seek(&r, mmap_off);
    if (cur_u32(&r) != FOURCC('m', 'm', 'a', 'p')) return fail(f, "no mmap chunk");
    cur_u32(&r);
    cur_u16(&r);
    cur_u16(&r);
    cur_u32(&r);
    count = cur_u32(&r);
    cur_u32(&r);
    cur_u32(&r);
    cur_u32(&r);
    if (r.bad || (f->n - r.pos) / 20u < count) return fail(f, "truncated mmap chunk");
    for (i = 0; i < count; ++i) {
        uint32_t tag = cur_u32(&r), len = cur_u32(&r), off = cur_u32(&r);
        cur_u32(&r);
        cur_u32(&r);
        if (tag == FOURCC('f', 'r', 'e', 'e') || tag == FOURCC('j', 'u', 'n', 'k')) continue;
        if (!add_chunk(f, tag, (int32_t)i, len, len, off, 0)) return 0;
    }
    return 1;
}

static int read_afterburner(lg_file *f)
{
    lg_cur r, s;
    uint32_t len, start, fver, i, abmp_len, abmp_ulen, res;
    size_t abmp_end, got = 0, fcdr_cap;
    uint8_t *buf;
    lg_chunk *ils;
    cur_init(&r, f->d, f->n, f->le);
    cur_seek(&r, 12);
    if (cur_u32(&r) != FOURCC('F', 'v', 'e', 'r')) return fail(f, "Afterburner: no Fver");
    len = cur_var(&r);
    start = (uint32_t)r.pos;
    fver = cur_var(&r);
    if (fver >= 0x401u) {
        cur_var(&r);
        cur_var(&r);
    }
    if (fver >= 0x501u) {
        uint32_t k = cur_u8(&r);
        if (cur_need(&r, k)) r.pos += k;
    }
    if (r.bad) return fail(f, "Afterburner: truncated Fver");
    if (r.pos - start != len) cur_seek(&r, (size_t)start + len);
    if (cur_u32(&r) != FOURCC('F', 'c', 'd', 'r')) return fail(f, "Afterburner: no Fcdr");
    len = cur_var(&r);
    if (!cur_need(&r, len)) return fail(f, "Afterburner: truncated Fcdr");
    fcdr_cap = (size_t)len * 10u;
    buf = inflate_new(f, f->d + r.pos, len, fcdr_cap, &got);
    if (!buf) return 0;
    r.pos += len;
    cur_init(&s, buf, got, f->le);
    f->guid_count = cur_u16(&s);
    f->guids = (lg_guid *)xx_mem_alloc((f->guid_count ? f->guid_count : 1) * sizeof(lg_guid));
    if (!f->guids) {
        xx_mem_free(buf);
        return fail(f, "out of memory");
    }
    for (i = 0; i < f->guid_count; ++i) {
        uint32_t k;
        f->guids[i].d1 = cur_u32(&s);
        f->guids[i].d2 = (uint16_t)cur_u16(&s);
        f->guids[i].d3 = (uint16_t)cur_u16(&s);
        for (k = 0; k < 8; ++k) f->guids[i].d4[k] = (uint8_t)cur_u8(&s);
    }
    xx_mem_free(buf);
    if (s.bad) return fail(f, "Afterburner: truncated Fcdr");
    if (cur_u32(&r) != FOURCC('A', 'B', 'M', 'P')) return fail(f, "Afterburner: no ABMP");
    abmp_len = cur_var(&r);
    abmp_end = r.pos + abmp_len;
    cur_var(&r);
    abmp_ulen = cur_var(&r);
    if (r.bad || abmp_end > f->n || abmp_end < r.pos) return fail(f, "Afterburner: truncated ABMP");
    buf = inflate_new(f, f->d + r.pos, abmp_end - r.pos, abmp_ulen, &got);
    if (!buf) return 0;
    r.pos = abmp_end;
    cur_init(&s, buf, got, f->le); /* only what was inflated: the rest of buf is uninitialized */
    cur_var(&s);
    cur_var(&s);
    res = cur_var(&s);
    for (i = 0; i < res && !s.bad; ++i) {
        int32_t id = (int32_t)cur_var(&s);
        int32_t off = (int32_t)cur_var(&s);
        uint32_t comp = cur_var(&s), unc = cur_var(&s), ctype = cur_var(&s), tag = cur_u32(&s);
        if (s.bad) break;
        if (ctype >= f->guid_count) {
            xx_mem_free(buf);
            return fail(f, "Afterburner: unknown compression type");
        }
        if (!add_chunk(f, tag, id, comp, unc, off, ctype)) {
            xx_mem_free(buf);
            return 0;
        }
    }
    xx_mem_free(buf);
    if (s.bad) return fail(f, "Afterburner: truncated ABMP");
    ils = find_id(f, 2);
    if (!ils) return fail(f, "Afterburner: the map has no initial load segment");
    if (cur_u32(&r) != FOURCC('F', 'G', 'E', 'I')) return fail(f, "Afterburner: no FGEI");
    cur_var(&r);
    if (r.bad || !cur_need(&r, ils->len)) return fail(f, "Afterburner: truncated initial load segment");
    f->ils_body = r.pos;
    f->ils = inflate_new(f, f->d + r.pos, ils->len, ils->ulen, &got);
    if (!f->ils) return 0;
    if (got != ils->ulen) return fail(f, "Afterburner: the initial load segment decompresses to another length");
    cur_init(&s, f->ils, ils->ulen, f->le);
    while (s.pos < s.n) {
        int32_t id = (int32_t)cur_var(&s);
        lg_chunk *c = find_id(f, id);
        uint32_t k = c ? c->len : 0;
        if (s.bad || !cur_need(&s, k)) return fail(f, "Afterburner: truncated initial load segment");
        if (c) {
            c->data = f->ils + s.pos;
            c->size = k;
            c->loaded = 1;
        }
        s.pos += k;
    }
    return 1;
}

/* ---- names, scripts, contexts ---- */

static void names_free(lg_names *nm)
{
    xx_mem_free((void *)nm->name);
    xx_mem_free(nm->len);
    memset(nm, 0, sizeof(*nm));
}

static int read_lnam(lg_file *f, int32_t id, lg_names *nm)
{
    lg_chunk *c = get_chunk(f, FOURCC('L', 'n', 'a', 'm'), id);
    lg_cur r;
    uint32_t off, count, i;
    if (!c) return 0;
    cur_init(&r, c->data, c->size, 0);
    cur_seek(&r, 16);
    off = cur_u16(&r);
    count = cur_u16(&r);
    if (r.bad) return fail(f, "truncated Lnam chunk");
    nm->name = (const uint8_t **)xx_mem_alloc((count ? count : 1) * sizeof(*nm->name));
    nm->len = (uint8_t *)xx_mem_alloc(count ? count : 1);
    if (!nm->name || !nm->len) return fail(f, "out of memory");
    cur_seek(&r, off);
    for (i = 0; i < count; ++i) {
        uint32_t k = cur_u8(&r), j;
        if (!cur_need(&r, k)) return fail(f, "truncated Lnam chunk");
        nm->name[i] = r.p + r.pos;
        /* names are C strings to ProjectorRays: they end at a NUL */
        for (j = 0; j < k && r.p[r.pos + j]; ++j) {
        }
        nm->len[i] = (uint8_t)j;
        r.pos += k;
    }
    nm->count = count;
    return 1;
}

static void put_name(lg_file *f, const lg_names *nm, int32_t id)
{
    if (nm && id >= 0 && (uint32_t)id < nm->count) xx_buf_append(f->out, nm->name[id], nm->len[id]);
    else xx_buf_appendf(f->out, "UNKNOWN_NAME_%d", (int)id);
}

static int valid_name(const lg_names *nm, int32_t id)
{
    return nm && id >= 0 && (uint32_t)id < nm->count;
}

static void script_free(lg_script *s)
{
    if (!s) return;
    xx_mem_free(s->h);
    xx_mem_free(s->children);
    xx_mem_free(s);
}

/* Reads and checks an Lscr chunk as ProjectorRays does; ok = 0 with the
 * error set when its reader would fail. */
static lg_script *read_lscr(lg_file *f, int32_t id)
{
    lg_chunk *c = get_chunk(f, FOURCC('L', 's', 'c', 'r'), id);
    lg_script *s;
    lg_cur r;
    uint32_t handlers_off, i, rec = f->version >= 850 ? 46u : 42u;
    if (!c) return NULL;
    s = (lg_script *)xx_mem_alloc(sizeof(*s));
    if (!s) {
        fail(f, "out of memory");
        return NULL;
    }
    memset(s, 0, sizeof(*s));
    s->section = id;
    s->d = c->data;
    s->n = c->size;
    cur_init(&r, c->data, c->size, 0);
    cur_seek(&r, 18);
    s->number = (int16_t)cur_u16(&r);
    cur_u16(&r);
    s->parent = (int16_t)cur_u16(&r);
    cur_seek(&r, 38);
    s->flags = cur_u32(&r);
    cur_u16(&r);
    cur_u32(&r);
    s->factory_name = (int16_t)cur_u16(&r);
    cur_u16(&r);
    cur_u32(&r);
    cur_u32(&r);
    s->nprops = (uint16_t)cur_u16(&r);
    s->props_off = cur_u32(&r);
    s->nglobs = (uint16_t)cur_u16(&r);
    s->globs_off = cur_u32(&r);
    s->nhandlers = (uint16_t)cur_u16(&r);
    handlers_off = cur_u32(&r);
    s->nlits = (uint16_t)cur_u16(&r);
    s->lits_off = cur_u32(&r);
    cur_u32(&r);
    s->lits_data_off = cur_u32(&r);
    if (r.bad) {
        s->error = "truncated Lscr header";
        return s;
    }
    cur_seek(&r, s->props_off);
    if (!cur_need(&r, 2u * s->nprops)) {
        s->error = "Lscr property table past the end";
        return s;
    }
    cur_seek(&r, s->globs_off);
    if (!cur_need(&r, 2u * s->nglobs)) {
        s->error = "Lscr global table past the end";
        return s;
    }
    s->h = (lg_handler *)xx_mem_alloc((s->nhandlers ? s->nhandlers : 1) * sizeof(lg_handler));
    if (!s->h) {
        fail(f, "out of memory");
        script_free(s);
        return NULL;
    }
    cur_seek(&r, handlers_off);
    for (i = 0; i < s->nhandlers; ++i) {
        lg_handler *h = &s->h[i];
        h->name = (int16_t)cur_u16(&r);
        cur_u16(&r);
        h->len = cur_u32(&r);
        h->off = cur_u32(&r);
        h->argc = (uint16_t)cur_u16(&r);
        h->argo = cur_u32(&r);
        h->locc = (uint16_t)cur_u16(&r);
        h->loco = cur_u32(&r);
        h->globc = (uint16_t)cur_u16(&r);
        h->globo = cur_u32(&r);
        r.pos += rec - 30u;
        if (!cur_need(&r, 0)) break;
    }
    if (r.bad) {
        s->error = "Lscr handler records past the end";
        return s;
    }
    for (i = 0; i < s->nhandlers; ++i) {
        lg_handler *h = &s->h[i];
        uint32_t end = h->off + h->len, pos = h->off; /* 32-bit, as the reader adds them */
        xxbyte_instruction insn;
        while (pos < end) {
            if (pos >= s->n) {
                s->error = "Lscr bytecode past the end";
                return s;
            }
            memset(&insn, 0, sizeof(insn));
            if (xxbyte_lingo_decode_one(s->d + pos, s->n - pos, 0, &insn) != XXBYTE_STATUS_OK) {
                s->error = "Lscr bytecode past the end";
                return s;
            }
            pos += insn.size;
        }
        cur_seek(&r, h->argo);
        if (!cur_need(&r, 2u * h->argc)) {
            s->error = "Lscr argument table past the end";
            return s;
        }
        cur_seek(&r, h->loco);
        if (!cur_need(&r, 2u * h->locc)) {
            s->error = "Lscr local table past the end";
            return s;
        }
        cur_seek(&r, h->globo);
        if (!cur_need(&r, 2u * h->globc)) {
            s->error = "Lscr global table past the end";
            return s;
        }
    }
    cur_seek(&r, s->lits_off);
    if (!cur_need(&r, (size_t)s->nlits * (f->version >= 500 ? 8u : 6u))) {
        s->error = "Lscr literal records past the end";
        return s;
    }
    for (i = 0; i < s->nlits; ++i) {
        uint32_t type, off, len;
        lg_cur d;
        cur_seek(&r, (size_t)s->lits_off + (size_t)i * (f->version >= 500 ? 8u : 6u));
        type = f->version >= 500 ? cur_u32(&r) : cur_u16(&r);
        off = cur_u32(&r);
        if (type == 4) continue;
        cur_init(&d, s->d, s->n, 0);
        cur_seek(&d, (uint32_t)(s->lits_data_off + off));
        len = cur_u32(&d);
        if (type == 1) cur_need(&d, (uint32_t)(len - 1u));
        else if (type == 9 && len == 8) cur_need(&d, 8);
        else if (type == 9 && len == 10) {
            if (cur_need(&d, 10)) {
                uint32_t e = be16(d.p + d.pos) & 0x7FFFu;
                if (e != 0 && e != 0x7FFF && ((int32_t)e - 0x3FFF < -0x3FE || (int32_t)e - 0x3FFF >= 0x3FF)) {
                    s->error = "Lscr float literal out of the double range";
                    return s;
                }
            }
        }
        if (d.bad) {
            s->error = "Lscr literal data past the end";
            return s;
        }
    }
    s->ok = 1;
    return s;
}

/* the script object of a chunk, shared by every slot that names it */
static lg_script *script_for(lg_file *f, int32_t id)
{
    size_t i;
    lg_script *s, **n;
    for (i = 0; i < f->nscripts; ++i)
        if (f->scripts[i]->section == id) return f->scripts[i];
    s = read_lscr(f, id);
    if (!s) return NULL;
    n = (lg_script **)xx_mem_alloc((f->nscripts + 1) * sizeof(*n));
    if (!n) {
        script_free(s);
        fail(f, "out of memory");
        return NULL;
    }
    if (f->nscripts) memcpy(n, f->scripts, f->nscripts * sizeof(*n));
    xx_mem_free(f->scripts);
    f->scripts = n;
    f->scripts[f->nscripts++] = s;
    return s;
}

static int add_child(lg_script *parent, lg_script *child)
{
    lg_script **n;
    uint32_t i;
    /* once: slots that share an Lscr would otherwise make the listing
     * exponential in the slot count (script_text recurses per child) */
    for (i = 0; i < parent->nchildren; ++i)
        if (parent->children[i] == child) return 1;
    n = (lg_script **)xx_mem_alloc((parent->nchildren + 1) * sizeof(*n));
    if (!n) return 0;
    if (parent->nchildren) memcpy(n, parent->children, parent->nchildren * sizeof(*n));
    xx_mem_free(parent->children);
    parent->children = n;
    parent->children[parent->nchildren++] = child;
    return 1;
}

/* An Lctx/LctX chunk with its names and scripts; NULL when absent. */
static lg_ctx *ctx_for(lg_file *f, uint32_t tag, int32_t id)
{
    size_t i;
    lg_chunk *c;
    lg_cur r;
    lg_ctx *x, **n;
    uint32_t count, off, k;
    for (i = 0; i < f->nctx; ++i)
        if (f->ctxs[i]->section == id && f->ctxs[i]->tag == tag) return f->ctxs[i];
    n = (lg_ctx **)xx_mem_alloc((f->nctx + 1) * sizeof(*n));
    x = (lg_ctx *)xx_mem_alloc(sizeof(*x));
    if (!n || !x) {
        xx_mem_free(n);
        xx_mem_free(x);
        fail(f, "out of memory");
        return NULL;
    }
    if (f->nctx) memcpy(n, f->ctxs, f->nctx * sizeof(*n));
    xx_mem_free(f->ctxs);
    f->ctxs = n;
    f->ctxs[f->nctx++] = x;
    memset(x, 0, sizeof(*x));
    x->section = id;
    x->tag = tag;
    c = get_chunk(f, tag, id);
    if (!c) {
        x->error = "missing script context chunk";
        return x;
    }
    cur_init(&r, c->data, c->size, 0);
    cur_seek(&r, 8);
    count = cur_u32(&r);
    cur_u32(&r);
    off = cur_u16(&r);
    cur_seek(&r, 32);
    x->lnam = (int32_t)cur_u32(&r);
    if (r.bad) {
        x->error = "truncated script context";
        return x;
    }
    cur_seek(&r, off);
    if (!cur_need(&r, (size_t)count * 12u)) {
        x->error = "script context entries past the end";
        return x;
    }
    x->entries = (int32_t *)xx_mem_alloc((count ? count : 1) * sizeof(int32_t));
    x->scripts = (lg_script **)xx_mem_alloc((count ? count : 1) * sizeof(lg_script *));
    if (!x->entries || !x->scripts) {
        fail(f, "out of memory");
        return NULL;
    }
    memset(x->scripts, 0, (count ? count : 1) * sizeof(lg_script *));
    for (k = 0; k < count; ++k) x->entries[k] = (int32_t)be32(c->data + off + 12u * k + 4u);
    x->count = count;
    if (!read_lnam(f, x->lnam, &x->names)) {
        x->error = "missing or broken Lnam chunk";
        f->error[0] = 0;
        return x;
    }
    for (k = 0; k < count; ++k) {
        if (x->entries[k] < 0) continue;
        x->scripts[k] = script_for(f, x->entries[k]);
        if (!x->scripts[k]) {
            if (f->error[0] && !strcmp(f->error, "out of memory")) return NULL;
            x->error = "missing Lscr chunk";
            f->error[0] = 0;
            continue;
        }
        x->scripts[k]->names = &x->names;
    }
    /* factories go into their parent's text (parentNumber + 1 is its slot) */
    for (k = 0; k < count; ++k) {
        lg_script *s = x->scripts[k];
        int32_t p;
        if (!s || !(s->flags & 0x10u)) continue;
        p = (int32_t)s->parent + 1;
        if (p >= 1 && (uint32_t)p <= count && x->scripts[p - 1] && !add_child(x->scripts[p - 1], s)) {
            fail(f, "out of memory");
            return NULL;
        }
    }
    return x;
}

/* ---- text ---- */

static void lasm(lg_file *f, const char *text)
{
    size_t k = strlen(text);
    xx_buf_append(f->out, text, k);
    f->lasm += k;
}

static void lasm_name(lg_file *f, const lg_names *nm, int32_t id)
{
    size_t before = f->out->size;
    put_name(f, nm, id);
    f->lasm += f->out->size - before;
}

static void lasm_indent(lg_file *f)
{
    int i;
    for (i = 0; i < f->indent; ++i) lasm(f, "  ");
}

static void comment_indent(lg_file *f)
{
    int i;
    for (i = 0; i < f->indent; ++i) xx_buf_append_str(f->out, "  ");
    xx_buf_append_str(f->out, "; ");
}

static void name_list(lg_file *f, const char *title, const lg_script *s, uint32_t off, uint32_t count)
{
    uint32_t i;
    if (!count) return;
    comment_indent(f);
    xx_buf_append_str(f->out, title);
    for (i = 0; i < count; ++i) {
        xx_buf_append_str(f->out, i ? ", " : " ");
        put_name(f, s->names, (int16_t)be16(s->d + off + 2u * i));
    }
    xx_buf_append_char(f->out, '\n');
}

static void handler_text(lg_file *f, const lg_script *s, uint32_t index)
{
    const lg_handler *h = &s->h[index];
    int generic = (s->flags & 0x200u) && index == 0;
    int method = (s->flags & 0x10u) != 0;
    uint32_t pos = h->off, end = h->off + h->len, i;
    int exact = (f->flags & XXBYTE_LISTING_EXACT) != 0;
    if (!generic) {
        int first = 1;
        lasm(f, method ? "method " : "on ");
        lasm_name(f, s->names, h->name);
        for (i = 0; i < h->argc; ++i) {
            if (i == 0 && method) continue;
            lasm(f, first ? " " : ", ");
            first = 0;
            lasm_name(f, s->names, (int16_t)be16(s->d + h->argo + 2u * i));
        }
        lasm(f, "\n");
        f->indent = 1;
    }
    name_list(f, "locals:", s, h->loco, h->locc);
    name_list(f, "globals:", s, h->globo, h->globc);
    while (pos < end) {
        xxbyte_instruction insn;
        size_t before;
        memset(&insn, 0, sizeof(insn));
        insn.family = XXBYTE_FAMILY_LINGO;
        insn.address = pos - h->off;
        insn.code = s->d + pos;
        xxbyte_lingo_decode_one(s->d + pos, s->n - pos, pos - h->off, &insn);
        if ((f->flags & XXBYTE_LISTING_NO_ADDRESS) == 0) xx_buf_appendf(f->out, "%08llX  ", (unsigned long long)pos);
        if ((f->flags & XXBYTE_LISTING_NO_BYTES) == 0) {
            uint32_t k;
            for (k = 0; k < 5; ++k) {
                if (k < insn.size) xx_buf_appendf(f->out, k ? " %02X" : "%02X", (unsigned)s->d[pos + k]);
                else xx_buf_append_str(f->out, k ? "   " : "  ");
            }
            xx_buf_append_str(f->out, "  ");
        }
        lasm_indent(f);
        before = f->out->size;
        xx_buf_appendf(f->out, "[%3d] ", (int)(int32_t)(pos - h->off));
        xxbyte_lingo_text(&insn, exact, f->out);
        xx_buf_append_char(f->out, '\n');
        f->lasm += f->out->size - before;
        pos += insn.size;
    }
    if (!generic) {
        f->indent = 0;
        if (!method) lasm(f, "end\n");
    }
}

static void script_text(lg_file *f, lg_script *s, int depth)
{
    size_t orig = f->lasm;
    int factory = (s->flags & 0x10u) != 0;
    uint32_t i, n = 0;
    if (!factory) {
        for (i = 0; i < s->nprops; ++i) {
            int32_t id = (int16_t)be16(s->d + s->props_off + 2u * i);
            if (!valid_name(s->names, id)) continue;
            lasm(f, n++ ? ", " : "property ");
            lasm_name(f, s->names, id);
        }
        if (n) lasm(f, "\n");
    }
    n = 0;
    for (i = 0; i < s->nglobs; ++i) {
        int32_t id = (int16_t)be16(s->d + s->globs_off + 2u * i);
        if (!valid_name(s->names, id)) continue;
        lasm(f, n++ ? ", " : "global ");
        lasm_name(f, s->names, id);
    }
    if (n) lasm(f, "\n");
    if (factory) {
        if (f->lasm != orig) lasm(f, "\n");
        lasm(f, "factory ");
        if (s->factory_name != -1) lasm_name(f, s->names, s->factory_name);
        lasm(f, "\n");
    }
    for (i = 0; i < s->nhandlers; ++i) {
        if ((!factory || i > 0) && f->lasm != orig) lasm(f, "\n");
        handler_text(f, s, i);
    }
    for (i = 0; i < s->nchildren; ++i) {
        if (f->lasm != orig) lasm(f, "\n");
        if (depth >= LG_MAX_DEPTH || !s->children[i]->ok) {
            xx_buf_append_str(f->out, "; (factory not listed: nested too deep or unreadable)\n");
            continue;
        }
        script_text(f, s->children[i], depth + 1);
    }
}

static void put_quoted(xx_buf_t *out, const uint8_t *p, size_t n)
{
    size_t i;
    xx_buf_append_char(out, '"');
    for (i = 0; i < n; ++i) {
        uint8_t ch = p[i];
        if (ch == '"' || ch == '\\') {
            xx_buf_append_char(out, '\\');
            xx_buf_append_char(out, (char)ch);
        } else if (ch < 0x20u || ch == 0x7Fu) xx_buf_appendf(out, "\\x%02X", (unsigned)ch);
        else xx_buf_append_char(out, (char)ch);
    }
    xx_buf_append_char(out, '"');
}

static void literals(lg_file *f, const lg_script *s)
{
    uint32_t i, rec = f->version >= 500 ? 8u : 6u;
    for (i = 0; i < s->nlits; ++i) {
        const uint8_t *p = s->d + s->lits_off + rec * i;
        uint32_t type = rec == 8 ? be32(p) : be16(p), off = be32(p + rec - 4u);
        xx_buf_appendf(f->out, "; literal %u: ", (unsigned)i);
        if (type == 4) {
            xx_buf_appendf(f->out, "int %d\n", (int)(int32_t)off);
            continue;
        }
        p = s->d + (uint32_t)(s->lits_data_off + off);
        if (type == 1) {
            uint32_t len = be32(p) - 1u, k;
            for (k = 0; k < len && p[4 + k]; ++k) {
            }
            xx_buf_append_str(f->out, "string ");
            put_quoted(f->out, p + 4, k);
        } else if (type == 9 && (be32(p) == 8 || be32(p) == 10)) {
            xxbyte_fmt fmt;
            uint64_t bits;
            double v;
            if (be32(p) == 8) {
                bits = ((uint64_t)be32(p + 4) << 32) | be32(p + 8);
            } else {
                /* SANE 80-bit extended to double, rounded to nearest even */
                uint32_t e = be16(p + 4);
                uint64_t frac = (((uint64_t)be32(p + 6) << 32) | be32(p + 10)) & UINT64_C(0x7FFFFFFFFFFFFFFF), f64e = 0, fr = frac >> 11;
                uint64_t sign = (uint64_t)(e & 0x8000u) << 48;
                e &= 0x7FFFu;
                if (e == 0x7FFFu) f64e = 0x7FF;
                else if (e) f64e = (uint64_t)((int32_t)e - 0x3FFF + 0x3FF);
                bits = sign | (f64e << 52) | fr;
                if (e != 0 && e != 0x7FFFu) {
                    uint64_t dropped = frac & 0x7FFu;
                    if (dropped > 0x400u || (dropped == 0x400u && (fr & 1u))) ++bits;
                }
            }
            memcpy(&v, &bits, sizeof(v));
            fmt.out = f->out;
            fmt.flags = 0;
            fmt.resolver = NULL;
            fmt.context = NULL;
            xx_buf_append_str(f->out, "float ");
            xxbyte_fmt_double(&fmt, v);
        } else if (type == 9) {
            xx_buf_append_str(f->out, "float 0");
        } else {
            xx_buf_appendf(f->out, "type %u (void)", (unsigned)type);
        }
        xx_buf_append_char(f->out, '\n');
    }
}

static const char *script_kind(const lg_file *f, const lg_member *m)
{
    if (m->type != 11) return "CastScript";
    switch (m->script_type) {
        case 1: return f->version >= 600 ? "BehaviorScript" : "ScoreScript";
        case 3: return "MovieScript";
        case 7: return "ParentScript";
        default: return "UnknownScript";
    }
}

static void list_ctx(lg_file *f, lg_ctx *x, const lg_member *members, uint32_t nmembers)
{
    uint32_t k, i;
    xx_buf_appendf(f->out, "; script context ");
    put_tag(f->out, x->tag);
    xx_buf_appendf(f->out, " %d: Lnam %d, %u entries\n", (int)x->section, (int)x->lnam, (unsigned)x->count);
    if (x->error) xx_buf_appendf(f->out, "; error: %s\n", x->error);
    for (k = 0; k < x->count; ++k) {
        lg_script *s = x->scripts[k];
        const lg_member *m = NULL;
        if (!s) continue;
        for (i = 0; i < nmembers; ++i)
            if (members[i].script_id == k + 1u) m = &members[i]; /* the last member linked wins */
        xx_buf_appendf(f->out, "; script %u: Lscr %d", (unsigned)k + 1u, (int)s->section);
        if (m) {
            xx_buf_appendf(f->out, ", member %d ", (int)m->id);
            put_quoted(f->out, m->name, m->name_len);
            xx_buf_appendf(f->out, " %s", script_kind(f, m));
        }
        xx_buf_append_char(f->out, '\n');
        if (!s->ok) {
            xx_buf_appendf(f->out, "; error: %s\n", s->error ? s->error : "unreadable");
            continue;
        }
        xx_buf_appendf(f->out, "; number %d, flags 0x%X, %u handlers, %u literals", (int)s->number, (unsigned)s->flags, (unsigned)s->nhandlers,
                       (unsigned)s->nlits);
        if (s->flags & 0x10u) xx_buf_appendf(f->out, ", factory of script %d", (int)s->parent + 1);
        xx_buf_append_char(f->out, '\n');
        literals(f, s);
        f->lasm = 0;
        f->indent = 0;
        script_text(f, s, 0);
        s->listed = 1;
    }
}

static const uint8_t *list_item(const uint8_t *p, size_t n, uint32_t index, uint32_t *size);

/* CastInfo (a list chunk): script id and name */
static void read_cast_info(const uint8_t *p, size_t n, lg_member *m)
{
    const uint8_t *it;
    uint32_t size = 0, k, i;
    if (n < 20) return;
    m->script_id = be32(p + 16);
    it = list_item(p, n, 1, &size);
    if (!it || !size) return;
    k = it[0];
    if (k > size - 1u) return;
    m->name = it + 1;
    m->name_len = k;
    for (i = 0; i < k; ++i) {
        if (!m->name[i]) {
            m->name_len = i;
            break;
        }
    }
}

static int read_member(lg_file *f, int32_t id, lg_member *m)
{
    lg_chunk *c = get_chunk(f, FOURCC('C', 'A', 'S', 't'), id);
    lg_cur r;
    if (!c) return 0;
    memset(m, 0, sizeof(*m));
    cur_init(&r, c->data, c->size, 0);
    if (f->version >= 500) {
        uint32_t info_len, spec_len;
        m->type = cur_u32(&r);
        info_len = cur_u32(&r);
        spec_len = cur_u32(&r);
        if (r.bad || !cur_need(&r, info_len)) return fail(f, "truncated CASt chunk");
        if (info_len) read_cast_info(r.p + r.pos, info_len, m);
        r.pos += info_len;
        if (!cur_need(&r, spec_len)) return fail(f, "truncated CASt chunk");
        if (m->type == 11) {
            if (spec_len < 2) return fail(f, "truncated CASt chunk");
            m->script_type = be16(r.p + r.pos);
        }
    } else {
        uint32_t spec_len = cur_u16(&r), info_len = cur_u32(&r), left;
        m->type = cur_u8(&r);
        left = spec_len - 1u;
        if (left) {
            cur_u8(&r);
            --left;
        }
        if (r.bad || !cur_need(&r, left)) return fail(f, "truncated CASt chunk");
        if (m->type == 11) {
            if (left < 2) return fail(f, "truncated CASt chunk");
            m->script_type = be16(r.p + r.pos);
        }
        r.pos += left;
        if (!cur_need(&r, info_len)) return fail(f, "truncated CASt chunk");
        if (info_len) read_cast_info(r.p + r.pos, info_len, m);
    }
    return 1;
}

/* a list chunk item (MCsL): pointer and size, or NULL */
static const uint8_t *list_item(const uint8_t *p, size_t n, uint32_t index, uint32_t *size)
{
    uint32_t off = be32(p), count, a, b, items_len;
    size_t list;
    if (n < 4 || off > n || n - off < 2) return NULL;
    count = be16(p + off);
    if (index >= count || (n - off - 2) / 4u < count || n - off - 2 - 4u * count < 4) return NULL;
    items_len = be32(p + off + 2 + 4u * count);
    list = off + 2 + 4u * count + 4;
    a = be32(p + off + 2 + 4u * index);
    b = index + 1 < count ? be32(p + off + 2 + 4u * (index + 1)) : items_len;
    if (b < a || a > n - list || b - a > n - list - a) return NULL;
    *size = b - a;
    return p + list + a;
}

typedef struct lg_cast {
    const uint8_t *name;
    uint32_t name_len;
    int32_t id;
    uint32_t min_member;
    int32_t section; /* CAS* */
} lg_cast;

static void list_cast(lg_file *f, const lg_cast *cast)
{
    lg_chunk *c;
    lg_ctx *x = NULL;
    lg_member *members = NULL;
    uint32_t nm = 0, i, slots;
    xx_buf_append_str(f->out, "; cast ");
    put_quoted(f->out, cast->name, cast->name_len);
    xx_buf_appendf(f->out, " (id %d): CAS* %d", (int)cast->id, (int)cast->section);
    for (i = 0; i < f->key_count; ++i) {
        const uint8_t *e = f->key + 12u * i;
        lg_cur r;
        int32_t sec, owner;
        uint32_t tag;
        cur_init(&r, e, 12, f->le);
        sec = (int32_t)cur_u32(&r);
        owner = (int32_t)cur_u32(&r);
        tag = cur_u32(&r);
        if (owner == cast->id && (tag == FOURCC('L', 'c', 't', 'x') || tag == FOURCC('L', 'c', 't', 'X')) && chunk_exists(f, tag, sec)) {
            x = ctx_for(f, tag, sec);
            break;
        }
    }
    c = get_chunk(f, FOURCC('C', 'A', 'S', '*'), cast->section);
    if (!c) {
        xx_buf_appendf(f->out, "\n; error: %s\n", f->error);
        f->error[0] = 0;
        return;
    }
    slots = (uint32_t)(c->size / 4u);
    xx_buf_appendf(f->out, ", %u member slots\n", (unsigned)slots);
    if (c->size % 4u) xx_buf_append_str(f->out, "; error: CAS* chunk length is not a multiple of 4\n");
    else if (slots) {
        members = (lg_member *)xx_mem_alloc(slots * sizeof(lg_member));
        if (!members) {
            fail(f, "out of memory");
            return;
        }
        for (i = 0; i < slots; ++i) {
            int32_t sec = (int32_t)be32(c->data + 4u * i);
            if (sec <= 0) continue;
            if (!read_member(f, sec, &members[nm])) {
                xx_buf_appendf(f->out, "; error: member %u: %s\n", (unsigned)(i + cast->min_member), f->error);
                f->error[0] = 0;
                continue;
            }
            members[nm].id = (int32_t)(i + cast->min_member);
            ++nm;
        }
    }
    if (!x) {
        if (!f->error[0]) xx_buf_append_str(f->out, "; no script context\n");
    } else {
        x->used = 1;
        list_ctx(f, x, members, nm);
    }
    xx_mem_free(members);
}

static xxbyte_status run(lg_file *f, uint32_t mode)
{
    lg_cur r;
    lg_chunk *key, *cfg, *mcsl = NULL;
    uint32_t head, i, listed = 0, ab;
    cur_init(&r, f->d, f->n, 0);
    head = cur_u32(&r);
    if (r.bad || (head != TAG_RIFX && head != TAG_XFIR)) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    f->le = head == TAG_XFIR;
    r.le = f->le;
    cur_u32(&r);
    f->codec = cur_u32(&r);
    if (r.bad) return XXBYTE_STATUS_TRUNCATED;
    ab = f->codec == FOURCC('F', 'G', 'D', 'M') || f->codec == FOURCC('F', 'G', 'D', 'C');
    if (!ab && f->codec != FOURCC('M', 'V', '9', '3') && f->codec != FOURCC('M', 'C', '9', '5')) {
        xx_buf_append_str(f->out, "; Director file with codec ");
        put_tag(f->out, f->codec);
        xx_buf_append_str(f->out, ": not listed\n");
        return XXBYTE_STATUS_UNSUPPORTED_FORMAT;
    }
    f->ab = (int)ab;
    if (!(ab ? read_afterburner(f) : read_mmap(f))) goto broken;
    key = first_tag(f, FOURCC('K', 'E', 'Y', '*'));
    if (!key || !get_chunk(f, key->tag, key->id)) {
        fail(f, "no KEY* chunk");
        goto broken;
    }
    {
        lg_cur k;
        cur_init(&k, key->data, key->size, f->le);
        cur_u16(&k);
        cur_u16(&k);
        f->key_count = cur_u32(&k);
        cur_u32(&k);
        if (k.bad || (key->size - 12u) / 12u < f->key_count) {
            fail(f, "truncated KEY* chunk");
            goto broken;
        }
        f->key = key->data + 12;
    }
    cfg = first_tag(f, FOURCC('D', 'R', 'C', 'F'));
    if (!cfg) cfg = first_tag(f, FOURCC('V', 'W', 'C', 'F'));
    if (!cfg || !get_chunk(f, cfg->tag, cfg->id) || cfg->size < 68 || (uint32_t)(int16_t)be16(cfg->data) < 68u ||
        (uint32_t)(int16_t)be16(cfg->data) > cfg->size) {
        fail(f, "no usable config chunk (DRCF/VWCF)");
        goto broken;
    }
    {
        uint32_t v = (uint32_t)(int32_t)(int16_t)be16(cfg->data + 36);
        f->internal_version = v;
        f->version = v >= 1951u ? 1200u : v >= 1922u ? 1150u : v >= 1921u ? 1100u : v >= 1851u ? 1000u : v >= 1700u ? 850u : v >= 1410u ? 800u
                   : v >= 1224u ? 700u : v >= 1218u ? 600u : v >= 1201u ? 500u : v >= 1117u ? 404u : v >= 1115u ? 400u : v >= 1029u ? 310u
                   : v >= 1028u ? 300u : 200u;
        f->min_member = (uint32_t)(int32_t)(int16_t)be16(cfg->data + 12);
    }
    xx_buf_append_str(f->out, "; Director ");
    xx_buf_append_str(f->out, f->codec == FOURCC('M', 'C', '9', '5') || f->codec == FOURCC('F', 'G', 'D', 'C') ? "cast" : "movie");
    xx_buf_appendf(f->out, ", %s, codec ", f->le ? "XFIR (little-endian)" : "RIFX (big-endian)");
    put_tag(f->out, f->codec);
    xx_buf_appendf(f->out, "%s, version %u (internal %d), %u chunks\n", ab ? " (Afterburner)" : "", (unsigned)f->version, (int)(int32_t)f->internal_version,
                   (unsigned)f->count);
    if (mode != XXBYTE_MODE_AUTO && mode != f->version) {
        f->version = mode;
        xx_buf_appendf(f->out, "; read as version %u\n", (unsigned)mode);
    }
    if (f->version >= 500) mcsl = first_tag(f, FOURCC('M', 'C', 's', 'L'));
    if (mcsl) {
        uint32_t count, per, k;
        int32_t *claimed;
        uint32_t nclaimed = 0;
        if (!get_chunk(f, mcsl->tag, mcsl->id) || mcsl->size < 12) {
            fail(f, "unreadable MCsL chunk");
            goto broken;
        }
        count = be16(mcsl->data + 6);
        per = be16(mcsl->data + 8);
        claimed = (int32_t *)xx_mem_alloc((count ? count : 1) * sizeof(int32_t));
        if (!claimed) return XXBYTE_STATUS_OUT_OF_MEMORY;
        for (k = 0; k < count; ++k) {
            lg_cast cast;
            uint32_t size = 0, j;
            const uint8_t *it;
            memset(&cast, 0, sizeof(cast));
            cast.section = -1;
            if (per >= 1 && (it = list_item(mcsl->data, mcsl->size, k * per + 1, &size)) != NULL && size) {
                cast.name_len = it[0] < size ? it[0] : size - 1u;
                cast.name = it + 1;
                for (j = 0; j < cast.name_len; ++j)
                    if (!cast.name[j]) cast.name_len = j;
            }
            if (per >= 2 && (it = list_item(mcsl->data, mcsl->size, k * per + 2, &size)) != NULL && size && it[0]) continue; /* external */
            if (per >= 4 && (it = list_item(mcsl->data, mcsl->size, k * per + 4, &size)) != NULL && size >= 8) {
                cast.min_member = be16(it);
                cast.id = (int32_t)be32(it + 4);
            }
            for (j = 0; j < f->key_count; ++j) {
                lg_cur e;
                int32_t sec, owner;
                cur_init(&e, f->key + 12u * j, 12, f->le);
                sec = (int32_t)cur_u32(&e);
                owner = (int32_t)cur_u32(&e);
                if (owner == cast.id && cur_u32(&e) == FOURCC('C', 'A', 'S', '*')) {
                    cast.section = sec;
                    break;
                }
            }
            if (cast.section <= 0) continue;
            for (j = 0; j < nclaimed && claimed[j] != cast.section; ++j) {
            }
            if (j < nclaimed) {
                xx_buf_append_str(f->out, "; a cast with the id of an earlier one is skipped\n");
                continue;
            }
            claimed[nclaimed++] = cast.section;
            list_cast(f, &cast);
            ++listed;
            if (f->error[0]) {
                xx_mem_free(claimed);
                goto broken;
            }
        }
        xx_mem_free(claimed);
    } else {
        lg_chunk *cas = first_tag(f, FOURCC('C', 'A', 'S', '*'));
        if (cas) {
            lg_cast cast;
            static const char internal[] = "Internal", external[] = "External";
            cast.name = (const uint8_t *)(f->version >= 500 ? external : internal);
            cast.name_len = 8;
            cast.id = 1024;
            cast.min_member = f->min_member;
            cast.section = cas->id;
            list_cast(f, &cast);
            ++listed;
            if (f->error[0]) goto broken;
        }
    }
    /* script contexts that no cast owns */
    for (i = 0; i < f->count; ++i) {
        lg_chunk *c = &f->ch[i];
        lg_ctx *x;
        size_t k;
        int seen = 0;
        if (c->tag != FOURCC('L', 'c', 't', 'x') && c->tag != FOURCC('L', 'c', 't', 'X')) continue;
        if (find_id(f, c->id) != c) continue;
        for (k = 0; k < f->nctx; ++k)
            if (f->ctxs[k]->section == c->id && f->ctxs[k]->tag == c->tag && f->ctxs[k]->used) seen = 1;
        if (seen) continue;
        xx_buf_append_str(f->out, "; no cast owns this script context\n");
        x = ctx_for(f, c->tag, c->id);
        if (!x) goto broken;
        if (x->used) continue;
        x->used = 1;
        list_ctx(f, x, NULL, 0);
        ++listed;
        f->error[0] = 0;
    }
    if (!listed) xx_buf_append_str(f->out, "; no scripts\n");
    return xx_buf_ok(f->out) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
broken:
    xx_buf_appendf(f->out, "; error: %s\n", f->error[0] ? f->error : "unreadable");
    if (!strcmp(f->error, "out of memory")) return XXBYTE_STATUS_OUT_OF_MEMORY;
    return XXBYTE_STATUS_INVALID_INSTRUCTION;
}

xxbyte_status xxbyte_lingo_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    lg_file f;
    xxbyte_status st;
    size_t i;
    if (mode != XXBYTE_MODE_AUTO && !xxbyte_lingo_mode_valid(mode)) return XXBYTE_STATUS_UNSUPPORTED_MODE;
    memset(&f, 0, sizeof(f));
    f.d = data;
    f.n = size;
    f.out = out;
    f.flags = listing_flags;
    st = run(&f, mode);
    for (i = 0; i < f.count; ++i) xx_mem_free(f.ch[i].owned);
    xx_mem_free(f.ch);
    xx_mem_free(f.ils);
    xx_mem_free(f.guids);
    for (i = 0; i < f.nctx; ++i) {
        names_free(&f.ctxs[i]->names);
        xx_mem_free(f.ctxs[i]->entries);
        xx_mem_free(f.ctxs[i]->scripts);
        xx_mem_free(f.ctxs[i]);
    }
    xx_mem_free(f.ctxs);
    for (i = 0; i < f.nscripts; ++i) script_free(f.scripts[i]);
    xx_mem_free(f.scripts);
    if (st == XXBYTE_STATUS_OK && !xx_buf_ok(out)) st = XXBYTE_STATUS_OUT_OF_MEMORY;
    return st;
}

#endif
