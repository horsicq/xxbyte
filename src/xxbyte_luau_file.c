/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Luau bytecode chunks (luau-compile --binary): the container layout of
 * Luau's VM/src/lvmload.cpp and the text of BytecodeBuilder::dumpEverything
 * (MIT), read for facts. See include/xxbyte/xxbyte_luau.h.
 */

#include "xxbyte_luau_internal.h"

#include "xxbyte/xxbyte_xxfc.h"

#include <xxfclib/memory/xx_memory.h>

#if XXBYTE_USE_LUAU

enum {
    LK_NIL = 0,
    LK_BOOLEAN,
    LK_NUMBER,
    LK_STRING,
    LK_IMPORT,
    LK_TABLE,
    LK_CLOSURE,
    LK_VECTOR,
    LK_TABLE_WITH_CONSTANTS,
    LK_INTEGER,
    LK_CLASS_SHAPE,
    LK_VECTORD
};

#define LUAU_PF_INLINABLE 8u
#define LUAU_TYPE_OPTIONAL 0x80u
#define LUAU_TYPE_USERDATA_BASE 64u
#define LUAU_TYPE_USERDATA_END 96u

typedef struct luau_rd {
    const uint8_t *d;
    size_t size;
    size_t pos;
    int bad;
} luau_rd;

static uint8_t rd_u8(luau_rd *r)
{
    if (r->pos >= r->size) {
        r->bad = 1;
        return 0;
    }
    return r->d[r->pos++];
}

static uint32_t rd_u32(luau_rd *r)
{
    uint32_t v;
    if (r->size - r->pos < 4 || r->pos > r->size) {
        r->bad = 1;
        r->pos = r->size;
        return 0;
    }
    v = (uint32_t)r->d[r->pos] | ((uint32_t)r->d[r->pos + 1] << 8) | ((uint32_t)r->d[r->pos + 2] << 16) | ((uint32_t)r->d[r->pos + 3] << 24);
    r->pos += 4;
    return v;
}

/* lvmload's readVarInt: up to 5 groups of 7 bits for 32 bits; longer
 * encodings wrap as the VM's shifts do (32-bit unsigned). */
static uint32_t rd_var(luau_rd *r)
{
    uint32_t result = 0, shift = 0;
    uint8_t b;
    do {
        b = rd_u8(r);
        if (shift < 32) result |= (uint32_t)(b & 127u) << shift;
        shift += 7;
        if (shift > 70) {
            r->bad = 1;
            return 0;
        }
    } while ((b & 128u) && !r->bad);
    return result;
}

static uint64_t rd_var64(luau_rd *r)
{
    uint64_t result = 0;
    uint32_t shift = 0;
    uint8_t b;
    do {
        b = rd_u8(r);
        if (shift < 64) result |= (uint64_t)(b & 127u) << shift;
        shift += 7;
        if (shift > 140) {
            r->bad = 1;
            return 0;
        }
    } while ((b & 128u) && !r->bad);
    return result;
}

static void rd_skip(luau_rd *r, size_t n)
{
    if (r->pos > r->size || r->size - r->pos < n) {
        r->bad = 1;
        r->pos = r->size;
        return;
    }
    r->pos += n;
}

typedef struct luau_string {
    const uint8_t *p;
    uint32_t len;
} luau_string;

typedef struct luau_kv {
    uint8_t type;
    size_t pos; /* payload offset */
} luau_kv;

typedef struct luau_proto {
    size_t start, end;
    uint8_t maxstack, numparams, nups, vararg, flags;
    const uint8_t *typeinfo;
    uint32_t typesize;
    const uint8_t *code;
    size_t code_pos;
    uint32_t sizecode;
    luau_kv *k;
    uint32_t sizek;
    size_t children_pos;
    uint32_t sizep;
    uint32_t linedefined, debugname;
    int has_lines;
    uint8_t gaplog2;
    int32_t *lines;
    int has_debug;
    size_t locals_pos;
    uint32_t sizelocals;
    size_t upvals_pos;
    uint32_t sizeupvals;
    size_t fb_pos;
    uint32_t sizefb;
    int has_cost;
    uint64_t cost;
} luau_proto;

typedef struct luau_chunk {
    const uint8_t *d;
    size_t size;
    uint8_t version, typesversion;
    uint32_t mode;
    luau_string *strings;
    uint32_t string_count;
    uint32_t udt_name[32]; /* userdata type index -> string id (0 = none) */
    uint32_t udt_count;    /* highest index + 1 */
    luau_proto *protos;
    uint32_t proto_count;
    uint32_t main_id;
} luau_chunk;

static void luau_chunk_free(luau_chunk *c)
{
    uint32_t i;
    if (c->protos != NULL) {
        for (i = 0; i < c->proto_count; ++i) {
            xx_mem_free(c->protos[i].k);
            xx_mem_free(c->protos[i].lines);
        }
    }
    xx_mem_free(c->protos);
    xx_mem_free(c->strings);
}

/* ---- parsing ---- */

static xxbyte_status luau_constant(luau_rd *r, luau_kv *k)
{
    uint32_t n, i;
    k->type = rd_u8(r);
    k->pos = r->pos;
    switch (k->type) {
        case LK_NIL: break;
        case LK_BOOLEAN: rd_skip(r, 1); break;
        case LK_NUMBER: rd_skip(r, 8); break;
        case LK_STRING: (void)rd_var(r); break;
        case LK_IMPORT: rd_skip(r, 4); break;
        case LK_TABLE:
            n = rd_var(r);
            for (i = 0; i < n && !r->bad; ++i) (void)rd_var(r);
            break;
        case LK_TABLE_WITH_CONSTANTS:
            n = rd_var(r);
            for (i = 0; i < n && !r->bad; ++i) {
                (void)rd_var(r);
                rd_skip(r, 4);
            }
            break;
        case LK_CLOSURE: (void)rd_var(r); break;
        case LK_VECTOR: rd_skip(r, 16); break;
        case LK_VECTORD: rd_skip(r, 32); break;
        case LK_CLASS_SHAPE: {
            uint32_t pf, pm, np, nm;
            (void)rd_var(r);
            pf = rd_u8(r);
            pm = rd_u8(r);
            np = rd_var(r);
            nm = rd_var(r);
            if (pf > np || pm > nm) return XXBYTE_STATUS_INVALID_INSTRUCTION;
            for (i = 0; i < np - pf && !r->bad; ++i) (void)rd_var(r);
            for (i = 0; i < nm - pm && !r->bad; ++i) (void)rd_var(r);
            break;
        }
        case LK_INTEGER:
            /* LBC_CONSTANT_INTEGER (version 8) is no longer loaded by Luau */
            return XXBYTE_STATUS_UNSUPPORTED_FORMAT;
        default: return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    return r->bad ? XXBYTE_STATUS_TRUNCATED : XXBYTE_STATUS_OK;
}

static xxbyte_status luau_proto_parse(luau_chunk *c, luau_rd *r, luau_proto *p)
{
    uint32_t i;
    xxbyte_status st;
    p->maxstack = rd_u8(r);
    p->numparams = rd_u8(r);
    p->nups = rd_u8(r);
    p->vararg = rd_u8(r);
    if (c->version >= 4) {
        p->flags = rd_u8(r);
        p->typesize = rd_var(r);
        if (r->bad) return XXBYTE_STATUS_TRUNCATED;
        p->typeinfo = r->d + r->pos;
        rd_skip(r, p->typesize);
    }
    p->sizecode = rd_var(r);
    if (r->bad) return XXBYTE_STATUS_TRUNCATED;
    if (p->sizecode > (r->size - r->pos) / 4u) return XXBYTE_STATUS_TRUNCATED;
    p->code_pos = r->pos;
    p->code = r->d + r->pos;
    r->pos += (size_t)p->sizecode * 4u;
    p->sizek = rd_var(r);
    if (r->bad) return XXBYTE_STATUS_TRUNCATED;
    if (p->sizek > r->size - r->pos) return XXBYTE_STATUS_TRUNCATED;
    if (p->sizek != 0) {
        p->k = (luau_kv *)xx_mem_calloc(p->sizek, sizeof(luau_kv));
        if (p->k == NULL) return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    for (i = 0; i < p->sizek; ++i) {
        st = luau_constant(r, &p->k[i]);
        if (st != XXBYTE_STATUS_OK) return st;
    }
    p->sizep = rd_var(r);
    p->children_pos = r->pos;
    for (i = 0; i < p->sizep && !r->bad; ++i) (void)rd_var(r);
    p->linedefined = rd_var(r);
    p->debugname = rd_var(r);
    p->has_lines = rd_u8(r) != 0;
    if (r->bad) return XXBYTE_STATUS_TRUNCATED;
    if (p->has_lines) {
        uint32_t intervals;
        uint8_t last = 0;
        int32_t line = 0;
        int32_t *abs;
        p->gaplog2 = rd_u8(r);
        if (p->gaplog2 > 31) return XXBYTE_STATUS_INVALID_INSTRUCTION;
        intervals = p->sizecode == 0 ? 0 : ((p->sizecode - 1u) >> p->gaplog2) + 1u;
        if (p->sizecode > r->size - r->pos || intervals > (r->size - r->pos - p->sizecode) / 4u) return XXBYTE_STATUS_TRUNCATED;
        p->lines = (int32_t *)xx_mem_calloc((size_t)p->sizecode + intervals + 1u, sizeof(int32_t));
        if (p->lines == NULL) return XXBYTE_STATUS_OUT_OF_MEMORY;
        abs = p->lines + p->sizecode;
        for (i = 0; i < p->sizecode; ++i) {
            last = (uint8_t)(last + rd_u8(r));
            p->lines[i] = last;
        }
        for (i = 0; i < intervals; ++i) {
            line = (int32_t)((uint32_t)line + rd_u32(r));
            abs[i] = line;
        }
        for (i = 0; i < p->sizecode; ++i) p->lines[i] = (int32_t)((uint32_t)p->lines[i] + (uint32_t)abs[i >> p->gaplog2]);
    }
    p->has_debug = rd_u8(r) != 0;
    if (p->has_debug) {
        p->sizelocals = rd_var(r);
        p->locals_pos = r->pos;
        for (i = 0; i < p->sizelocals && !r->bad; ++i) {
            (void)rd_var(r);
            (void)rd_var(r);
            (void)rd_var(r);
            (void)rd_u8(r);
        }
        p->sizeupvals = rd_var(r);
        p->upvals_pos = r->pos;
        for (i = 0; i < p->sizeupvals && !r->bad; ++i) (void)rd_var(r);
    }
    if (c->version >= 11) {
        p->sizefb = rd_var(r);
        p->fb_pos = r->pos;
        for (i = 0; i < p->sizefb && !r->bad; ++i) {
            uint8_t kind = rd_u8(r);
            if (kind > 1) return XXBYTE_STATUS_INVALID_INSTRUCTION;
            (void)rd_var(r);
        }
    }
    if (c->version >= 12 && (p->flags & LUAU_PF_INLINABLE) != 0) {
        p->has_cost = 1;
        p->cost = rd_var64(r);
    }
    return r->bad ? XXBYTE_STATUS_TRUNCATED : XXBYTE_STATUS_OK;
}

static xxbyte_status luau_chunk_parse(luau_chunk *c, const uint8_t *data, size_t size)
{
    luau_rd r;
    uint32_t i;
    xxbyte_status st;
    memset(c, 0, sizeof(*c));
    c->d = data;
    c->size = size;
    r.d = data;
    r.size = size;
    r.pos = 0;
    r.bad = 0;
    c->version = rd_u8(&r);
    if (r.bad) return XXBYTE_STATUS_TRUNCATED;
    if (c->version == 0) return XXBYTE_STATUS_OK; /* a compile error message */
    if ((c->version < XXBYTE_LUAU_MODE_MIN || c->version > XXBYTE_LUAU_MODE_MAX) && c->version != XXBYTE_LUAU_MODE_CLASSES) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    if (c->version >= 4) {
        c->typesversion = rd_u8(&r);
        if (r.bad) return XXBYTE_STATUS_TRUNCATED;
        if (c->typesversion < 1 || c->typesversion > 3) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    c->string_count = rd_var(&r);
    if (r.bad) return XXBYTE_STATUS_TRUNCATED;
    if (c->string_count > size - r.pos) return XXBYTE_STATUS_TRUNCATED;
    if (c->string_count != 0) {
        c->strings = (luau_string *)xx_mem_calloc(c->string_count, sizeof(luau_string));
        if (c->strings == NULL) return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    for (i = 0; i < c->string_count; ++i) {
        uint32_t len = rd_var(&r);
        if (r.bad) return XXBYTE_STATUS_TRUNCATED;
        c->strings[i].p = data + r.pos;
        c->strings[i].len = len;
        rd_skip(&r, len);
        if (r.bad) return XXBYTE_STATUS_TRUNCATED;
    }
    if (c->typesversion == 3) {
        uint8_t index = rd_u8(&r);
        while (index != 0 && !r.bad) {
            uint32_t name = rd_var(&r);
            if (index - 1u < 32u) {
                c->udt_name[index - 1u] = name;
                if (index > c->udt_count) c->udt_count = index;
            }
            index = rd_u8(&r);
        }
        if (r.bad) return XXBYTE_STATUS_TRUNCATED;
    }
    c->proto_count = rd_var(&r);
    if (r.bad) return XXBYTE_STATUS_TRUNCATED;
    if (c->proto_count > (size - r.pos) / 4u + 1u) return XXBYTE_STATUS_TRUNCATED;
    if (c->proto_count != 0) {
        c->protos = (luau_proto *)xx_mem_calloc(c->proto_count, sizeof(luau_proto));
        if (c->protos == NULL) return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    for (i = 0; i < c->proto_count; ++i) {
        luau_proto *p = &c->protos[i];
        uint32_t psize = 0;
        if (c->version >= 12) {
            psize = rd_var(&r);
            if (r.bad) return XXBYTE_STATUS_TRUNCATED;
            if (psize > size - r.pos) return XXBYTE_STATUS_TRUNCATED;
        }
        p->start = r.pos;
        if (c->version >= 12) {
            /* the size prefix bounds the proto; unknown data at its end is skipped */
            luau_rd sub = r;
            sub.size = r.pos + psize;
            st = luau_proto_parse(c, &sub, p);
            if (st != XXBYTE_STATUS_OK) return st;
            r.pos = r.pos + psize;
        } else {
            st = luau_proto_parse(c, &r, p);
            if (st != XXBYTE_STATUS_OK) return st;
        }
        p->end = r.pos;
    }
    c->main_id = rd_var(&r);
    if (r.bad) return XXBYTE_STATUS_TRUNCATED;
    return XXBYTE_STATUS_OK;
}

/* ---- text helpers ---- */

static const luau_string *luau_str(const luau_chunk *c, uint32_t id)
{
    return id >= 1 && id <= c->string_count ? &c->strings[id - 1] : NULL;
}

static void put_g(xx_buf_t *out, uint64_t bits, uint32_t precision)
{
    char text[LUAU_G_SIZE];
    xxbyte_luau_format_g(bits, precision, 1, text);
    xx_buf_append_str(out, text);
}

static uint32_t kv_u32(const luau_chunk *c, size_t pos)
{
    const uint8_t *p = c->d + pos;
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t kv_u64(const luau_chunk *c, size_t pos)
{
    return (uint64_t)kv_u32(c, pos) | ((uint64_t)kv_u32(c, pos + 4) << 32);
}

static luau_rd kv_reader(const luau_chunk *c, size_t pos)
{
    luau_rd r;
    r.d = c->d;
    r.size = c->size;
    r.pos = pos;
    r.bad = 0;
    return r;
}

/* The string text of dumpConstant. */
static void put_luau_string(xx_buf_t *out, const luau_string *s)
{
    uint32_t i;
    int printable = 1;
    for (i = 0; i < s->len; ++i) {
        if (s->p[i] < 0x20u) {
            printable = 0;
            break;
        }
    }
    if (printable) {
        xx_buf_append_char(out, '\'');
        xx_buf_append(out, s->p, s->len < 32 ? s->len : 32);
        xx_buf_append_str(out, s->len < 32 ? "'" : "'...");
        return;
    }
    xx_buf_append_char(out, '\'');
    for (i = 0; i < s->len && i < 32; ++i) {
        if (s->p[i] < 0x20u) xx_buf_appendf(out, "\\x%02X", (unsigned)s->p[i]);
        else xx_buf_append_char(out, (char)s->p[i]);
    }
    xx_buf_append_str(out, s->len >= 32 ? "'..." : "'");
}

static const luau_string *luau_kstring(const luau_chunk *c, const luau_proto *p, uint32_t k)
{
    luau_rd r;
    if (k >= p->sizek || p->k[k].type != LK_STRING) return NULL;
    r = kv_reader(c, p->k[k].pos);
    return luau_str(c, rd_var(&r));
}

static void put_proto_name(xx_buf_t *out, const luau_chunk *c, uint32_t fid)
{
    const luau_string *s;
    if (fid >= c->proto_count) return;
    s = luau_str(c, c->protos[fid].debugname);
    if (s != NULL) xx_buf_append(out, s->p, s->len);
}

static int proto_has_name(const luau_chunk *c, uint32_t fid)
{
    const luau_string *s;
    if (fid >= c->proto_count) return 0;
    s = luau_str(c, c->protos[fid].debugname);
    return s != NULL && s->len != 0;
}

static int ceillog2(uint32_t v)
{
    int r = 0;
    if (v <= 1) return 0;
    v -= 1;
    while (v >= (2u << r) && r < 31) ++r;
    return r + 1;
}

static void put_constant(xx_buf_t *out, const luau_chunk *c, const luau_proto *p, uint32_t k, int detailed, int depth);

static void put_table(xx_buf_t *out, const luau_chunk *c, const luau_proto *p, const luau_kv *kv, int detailed, int depth)
{
    luau_rd r;
    uint32_t n, i, sizenode, mask;
    uint32_t *slots = NULL, *owner = NULL;
    int with = kv->type == LK_TABLE_WITH_CONSTANTS;
    if (!detailed) {
        xx_buf_append_str(out, "{...}");
        return;
    }
    r = kv_reader(c, kv->pos);
    n = rd_var(&r);
    sizenode = n > 0 && n <= 0x40000000u ? (1u << ceillog2(n)) : 0;
    mask = sizenode > 0 ? sizenode - 1u : 0;
    if (n != 0) {
        slots = (uint32_t *)xx_mem_calloc(n, sizeof(uint32_t));
        owner = (uint32_t *)xx_mem_calloc(sizenode ? sizenode : 1u, sizeof(uint32_t));
        if (slots == NULL || owner == NULL) {
            xx_mem_free(slots);
            xx_mem_free(owner);
            out->failed = 1;
            return;
        }
        for (i = 0; i < (sizenode ? sizenode : 1u); ++i) owner[i] = UINT32_MAX;
        {
            luau_rd q = r;
            for (i = 0; i < n; ++i) {
                uint32_t key = rd_var(&q);
                const luau_string *s = luau_kstring(c, p, key);
                slots[i] = s != NULL ? xxbyte_luau_string_hash(s->p, s->len) & mask : 0;
                if (with) (void)rd_u32(&q);
                if (owner[slots[i]] == UINT32_MAX) owner[slots[i]] = i;
            }
        }
    }
    xx_buf_append_char(out, '{');
    for (i = 0; i < n; ++i) {
        uint32_t key = rd_var(&r);
        int32_t value = with ? (int32_t)rd_u32(&r) : -1;
        if (i > 0) xx_buf_append_str(out, ", ");
        xx_buf_append_char(out, '[');
        put_constant(out, c, p, key, 0, depth + 1);
        xx_buf_append_char(out, ']');
        if (with && value != -1) {
            xx_buf_append_str(out, " = ");
            put_constant(out, c, p, (uint32_t)value, 0, depth + 1);
        }
        xx_buf_appendf(out, " #%u", (unsigned)slots[i]);
        if (owner[slots[i]] != i) xx_buf_append_str(out, " (conflict)");
    }
    xx_buf_appendf(out, "} sizenode=%u", (unsigned)sizenode);
    xx_mem_free(slots);
    xx_mem_free(owner);
}

static void put_class(xx_buf_t *out, const luau_chunk *c, const luau_proto *p, const luau_kv *kv, int detailed, int depth)
{
    luau_rd r = kv_reader(c, kv->pos);
    uint32_t name = rd_var(&r), pf = rd_u8(&r), pm = rd_u8(&r), np = rd_var(&r), nm = rd_var(&r), i;
    const luau_string *s = luau_kstring(c, p, name);
    xx_buf_append_str(out, "class ");
    if (s != NULL) xx_buf_append(out, s->p, s->len);
    xx_buf_appendf(out, " (public fields: %u, public methods: %u, private fields: %u, private methods: %u)", (unsigned)(np - pf), (unsigned)(nm - pm), (unsigned)pf,
                   (unsigned)pm);
    if (!detailed) return;
    if (np - pf != 0) {
        xx_buf_append_str(out, "\n  props:");
        for (i = 0; i < np - pf; ++i) {
            uint32_t k = rd_var(&r);
            xx_buf_appendf(out, "\n    K%d [", (int)k);
            put_constant(out, c, p, k, 0, depth + 1);
            xx_buf_append_char(out, ']');
        }
    } else {
        for (i = 0; i < np - pf; ++i) (void)rd_var(&r);
    }
    if (nm - pm != 0) {
        xx_buf_append_str(out, "\n  methods:");
        for (i = 0; i < nm - pm; ++i) {
            uint32_t k = rd_var(&r);
            xx_buf_appendf(out, "\n    K%d [", (int)k);
            put_constant(out, c, p, k, 0, depth + 1);
            xx_buf_append_char(out, ']');
        }
    }
}

/* BytecodeBuilder::dumpConstant */
static void put_constant(xx_buf_t *out, const luau_chunk *c, const luau_proto *p, uint32_t k, int detailed, int depth)
{
    const luau_kv *kv;
    luau_rd r;
    if (k >= p->sizek || depth > 4) return;
    kv = &p->k[k];
    r = kv_reader(c, kv->pos);
    switch (kv->type) {
        case LK_NIL: xx_buf_append_str(out, "nil"); break;
        case LK_BOOLEAN: xx_buf_append_str(out, c->d[kv->pos] ? "true" : "false"); break;
        case LK_NUMBER: put_g(out, kv_u64(c, kv->pos), 17); break;
        case LK_VECTOR: {
            uint32_t i, n = (kv_u32(c, kv->pos + 12) & 0x7FFFFFFFu) == 0 ? 3u : 4u;
            for (i = 0; i < n; ++i) {
                if (i) xx_buf_append_str(out, ", ");
                put_g(out, xxbyte_luau_float_bits(kv_u32(c, kv->pos + 4u * i)), 9);
            }
            break;
        }
        case LK_VECTORD: {
            uint32_t i, n = (kv_u64(c, kv->pos + 24) & ~(UINT64_C(1) << 63)) == 0 ? 3u : 4u;
            for (i = 0; i < n; ++i) {
                if (i) xx_buf_append_str(out, ", ");
                put_g(out, kv_u64(c, kv->pos + 8u * i), 17);
            }
            break;
        }
        case LK_STRING: {
            const luau_string *s = luau_str(c, rd_var(&r));
            if (s != NULL) put_luau_string(out, s);
            break;
        }
        case LK_IMPORT: {
            uint32_t id = kv_u32(c, kv->pos), count = id >> 30, i;
            for (i = 0; i < count; ++i) {
                uint32_t kid = (id >> (20u - 10u * i)) & 1023u;
                const luau_string *s = luau_kstring(c, p, kid);
                if (i) xx_buf_append_char(out, '.');
                if (s != NULL) xx_buf_append(out, s->p, s->len);
            }
            break;
        }
        case LK_TABLE:
        case LK_TABLE_WITH_CONSTANTS: put_table(out, c, p, kv, detailed, depth); break;
        case LK_CLOSURE: {
            uint32_t fid = rd_var(&r);
            if (detailed) {
                xx_buf_append_str(out, "function");
                if (proto_has_name(c, fid)) {
                    xx_buf_append_char(out, ' ');
                    put_proto_name(out, c, fid);
                }
            } else if (proto_has_name(c, fid)) {
                xx_buf_append_char(out, '\'');
                put_proto_name(out, c, fid);
                xx_buf_append_char(out, '\'');
            }
            break;
        }
        case LK_CLASS_SHAPE: put_class(out, c, p, kv, detailed, depth); break;
        default: break;
    }
}

static const char *luau_base_type(uint8_t t)
{
    switch (t & 0x7Fu) {
        case 0: return "nil";
        case 1: return "boolean";
        case 2: return "number";
        case 3: return "string";
        case 4: return "table";
        case 5: return "function";
        case 6: return "thread";
        case 7: return "userdata";
        case 8: return "vector";
        case 9: return "buffer";
        case 15: return "any";
        default: return NULL;
    }
}

static void put_type(xx_buf_t *out, const luau_chunk *c, uint8_t t)
{
    uint32_t index = (uint32_t)(t & 0x7Fu) - LUAU_TYPE_USERDATA_BASE;
    const char *base;
    if ((t & 0x7Fu) >= LUAU_TYPE_USERDATA_BASE && index < c->udt_count) {
        const luau_string *s = luau_str(c, c->udt_name[index]);
        if (s != NULL) xx_buf_append(out, s->p, s->len);
    } else {
        base = luau_base_type(t);
        if (base != NULL) xx_buf_append_str(out, base);
        else xx_buf_appendf(out, "(type %u)", (unsigned)(t & 0x7Fu));
    }
    if (t & LUAU_TYPE_OPTIONAL) xx_buf_append_char(out, '?');
}

static int32_t proto_line(const luau_proto *p, uint32_t pc)
{
    return p->lines != NULL && pc < p->sizecode ? p->lines[pc] : 0;
}

/* ---- per-instruction hooks ---- */

typedef struct luau_list_ctx {
    const luau_chunk *c;
    const luau_proto *p;
    const int32_t *labels; /* per pc, -1 = none */
} luau_list_ctx;

static int list_annotation(void *context, const xxbyte_instruction *insn, uint32_t index, xx_buf_t *out)
{
    const luau_list_ctx *x = (const luau_list_ctx *)context;
    int64_t k = insn->operands[index].value;
    if (insn->opcode == XXBYTE_LUAU_OP_GETIMPORT) k = insn->operands[1].value;
    if (k < 0 || (uint64_t)k >= x->p->sizek) return 0;
    put_constant(out, x->c, x->p, (uint32_t)k, 0, 0);
    return 1;
}

static int list_label(void *context, const xxbyte_instruction *insn, uint32_t index, xx_buf_t *out)
{
    const luau_list_ctx *x = (const luau_list_ctx *)context;
    int64_t t = insn->operands[index].value;
    if (t < 0 || (t & 3) != 0 || (uint64_t)(t / 4) >= x->p->sizecode || x->labels[t / 4] < 0) return 0;
    return xx_buf_appendf(out, "L%d", (int)x->labels[t / 4]);
}

static int list_slot(void *context, const xxbyte_instruction *insn)
{
    const luau_list_ctx *x = (const luau_list_ctx *)context;
    uint32_t i;
    for (i = 0; i < insn->operand_count; ++i) {
        const xxbyte_operand *o = &insn->operands[i];
        if (o->type == XXBYTE_OPERAND_INDEX && o->kind == XXBYTE_INDEX_CONSTANT) {
            const luau_string *s = o->value >= 0 ? luau_kstring(x->c, x->p, (uint32_t)o->value) : NULL;
            return s != NULL ? (int)(xxbyte_luau_string_hash(s->p, s->len) & 0xFFu) : 0;
        }
    }
    return 0;
}

/* pc of the target as getJumpTarget gives it, or -1 */
static int64_t luau_target_pc(const xxbyte_instruction *insn)
{
    uint32_t i;
    for (i = 0; i < insn->operand_count; ++i) {
        if (insn->operands[i].type == XXBYTE_OPERAND_BRANCH) return insn->operands[i].value / 4;
    }
    return -1;
}

static void put_prefix(xx_buf_t *out, uint32_t flags, uint64_t address, const uint8_t *bytes, size_t n)
{
    size_t i, width = 0;
    if ((flags & XXBYTE_LISTING_NO_ADDRESS) == 0) xx_buf_appendf(out, "%08llX  ", (unsigned long long)address);
    if ((flags & XXBYTE_LISTING_NO_BYTES) != 0) return;
    for (i = 0; i < n && i < 8; ++i) {
        xx_buf_appendf(out, i == 0 ? "%02X" : " %02X", bytes[i]);
        width += i == 0 ? 2 : 3;
    }
    while (width < 25) {
        xx_buf_append_char(out, ' ');
        ++width;
    }
}

static void put_escaped(xx_buf_t *out, const uint8_t *p, uint32_t n)
{
    uint32_t i;
    xx_buf_append_char(out, '"');
    for (i = 0; i < n; ++i) {
        uint8_t ch = p[i];
        if (ch == '"' || ch == '\\') {
            xx_buf_append_char(out, '\\');
            xx_buf_append_char(out, (char)ch);
        } else if (ch < 0x20u || ch >= 0x7Fu) {
            xx_buf_appendf(out, "\\x%02X", (unsigned)ch);
        } else {
            xx_buf_append_char(out, (char)ch);
        }
    }
    xx_buf_append_char(out, '"');
}

static xxbyte_status list_function(const luau_chunk *c, uint32_t fid, uint32_t mode, uint32_t flags, xx_buf_t *out)
{
    const luau_proto *p = &c->protos[fid];
    uint32_t i, pc, next_label = 0;
    int32_t *labels = NULL;
    luau_list_ctx x;
    luau_text_hooks hooks;
    luau_rd r;

    xx_buf_append_str(out, "Function ");
    xx_buf_appendf(out, "%u (", (unsigned)fid);
    if (proto_has_name(c, fid)) put_proto_name(out, c, fid);
    else xx_buf_append_str(out, "??");
    xx_buf_append_str(out, "):\n");
    xx_buf_appendf(out, "; maxstacksize %u, numparams %u, nups %u, is_vararg %u", (unsigned)p->maxstack, (unsigned)p->numparams, (unsigned)p->nups, (unsigned)p->vararg);
    if (c->version >= 4) xx_buf_appendf(out, ", flags 0x%X", (unsigned)p->flags);
    xx_buf_appendf(out, ", linedefined %u\n", (unsigned)p->linedefined);
    xx_buf_appendf(out, "; proto at file offset 0x%llX, code at 0x%llX: %u words, %u constants\n", (unsigned long long)p->start, (unsigned long long)p->code_pos,
                   (unsigned)p->sizecode, (unsigned)p->sizek);
    if (p->sizep) {
        r = kv_reader(c, p->children_pos);
        xx_buf_append_str(out, "; child protos:");
        for (i = 0; i < p->sizep; ++i) xx_buf_appendf(out, " P%u=%u", (unsigned)i, (unsigned)rd_var(&r));
        xx_buf_append_char(out, '\n');
    }
    if (p->has_debug && p->sizeupvals) {
        r = kv_reader(c, p->upvals_pos);
        for (i = 0; i < p->sizeupvals; ++i) {
            const luau_string *s = luau_str(c, rd_var(&r));
            xx_buf_appendf(out, "; upvalue U%u: ", (unsigned)i);
            if (s != NULL) xx_buf_append(out, s->p, s->len);
            xx_buf_append_char(out, '\n');
        }
    }
    if (p->has_cost) xx_buf_appendf(out, "; cost %llu\n", (unsigned long long)p->cost);
    if (!p->has_lines) xx_buf_append_str(out, "; no line info\n");

    /* locals (Dump_Locals) */
    if (p->has_debug) {
        r = kv_reader(c, p->locals_pos);
        for (i = 0; i < p->sizelocals; ++i) {
            const luau_string *s = luau_str(c, rd_var(&r));
            uint32_t startpc = rd_var(&r), endpc = rd_var(&r);
            uint8_t reg = rd_u8(&r);
            xx_buf_appendf(out, "local %u (", (unsigned)i);
            if (s != NULL) xx_buf_append(out, s->p, s->len);
            xx_buf_appendf(out, "): reg %u, start pc %d line %d, ", (unsigned)reg, (int)startpc, (int)proto_line(p, startpc));
            if (startpc == endpc) xx_buf_append_str(out, "no live range\n");
            else xx_buf_appendf(out, "end pc %d line %d\n", (int)endpc - 1, (int)proto_line(p, endpc - 1u));
        }
    }
    /* types (Dump_Types) */
    if (p->typesize != 0) {
        luau_rd t;
        t.d = p->typeinfo;
        t.size = p->typesize;
        t.pos = 0;
        t.bad = 0;
        if (c->typesversion == 1) {
            for (i = 2; i < p->typesize && i < 256; ++i) {
                xx_buf_appendf(out, "R%u: ", (unsigned)(i - 2));
                put_type(out, c, p->typeinfo[i]);
                xx_buf_append_str(out, " [argument]\n");
            }
        } else {
            uint32_t fsize = rd_var(&t), nup = rd_var(&t), nloc = rd_var(&t);
            size_t fpos = t.pos;
            rd_skip(&t, fsize);
            for (i = 2; i < fsize && i < 256 && !t.bad; ++i) {
                xx_buf_appendf(out, "R%u: ", (unsigned)(i - 2));
                put_type(out, c, p->typeinfo[fpos + i]);
                xx_buf_append_str(out, " [argument]\n");
            }
            for (i = 0; i < nup && !t.bad; ++i) {
                uint8_t ty = rd_u8(&t);
                if (t.bad) break;
                xx_buf_appendf(out, "U%u: ", (unsigned)i);
                put_type(out, c, ty);
                xx_buf_append_char(out, '\n');
            }
            for (i = 0; i < nloc && !t.bad; ++i) {
                uint8_t ty = rd_u8(&t), reg = rd_u8(&t);
                uint32_t start = rd_var(&t), length = rd_var(&t);
                if (t.bad) break;
                xx_buf_appendf(out, "R%u: ", (unsigned)reg);
                put_type(out, c, ty);
                xx_buf_appendf(out, " from %d to %d\n", (int)start, (int)(start + length));
            }
            if (t.bad) xx_buf_append_str(out, "; type information is damaged\n");
        }
    }
    /* constants and feedback slots (Dump_Constants) */
    for (i = 0; i < p->sizek; ++i) {
        xx_buf_appendf(out, "K%u: ", (unsigned)i);
        put_constant(out, c, p, i, 1, 0);
        xx_buf_append_char(out, '\n');
    }
    if (p->sizefb) {
        r = kv_reader(c, p->fb_pos);
        for (i = 0; i < p->sizefb; ++i) {
            uint8_t kind = rd_u8(&r);
            uint32_t v = rd_var(&r);
            if (kind == 0) xx_buf_appendf(out, "slot %u: call target at pc %u\n", (unsigned)i, (unsigned)v);
            else xx_buf_appendf(out, "slot %u: shape K%u\n", (unsigned)i, (unsigned)v);
        }
    }
    /* code (Dump_Code) */
    if (p->sizecode != 0) {
        labels = (int32_t *)xx_mem_alloc((size_t)p->sizecode * sizeof(int32_t));
        if (labels == NULL) return XXBYTE_STATUS_OUT_OF_MEMORY;
        for (pc = 0; pc < p->sizecode; ++pc) labels[pc] = -1;
        for (pc = 0; pc < p->sizecode;) {
            xxbyte_instruction insn;
            if (xxbyte_decode(XXBYTE_FAMILY_LUAU, mode, p->code + 4u * pc, 4u * (size_t)(p->sizecode - pc), 4u * (uint64_t)pc, &insn) != XXBYTE_STATUS_OK) {
                ++pc;
                continue;
            }
            {
                int64_t t = luau_target_pc(&insn);
                if (t >= 0 && (uint64_t)t < p->sizecode) labels[t] = 0;
            }
            pc += insn.size / 4u;
        }
        for (pc = 0; pc < p->sizecode; ++pc) {
            if (labels[pc] == 0) labels[pc] = (int32_t)next_label++;
        }
    }
    x.c = c;
    x.p = p;
    x.labels = labels;
    hooks.annotation = list_annotation;
    hooks.label = list_label;
    hooks.slot = list_slot;
    hooks.context = &x;
    for (pc = 0; pc < p->sizecode;) {
        xxbyte_instruction insn;
        const uint8_t *at = p->code + 4u * pc;
        xxbyte_status st = xxbyte_decode(XXBYTE_FAMILY_LUAU, mode, at, 4u * (size_t)(p->sizecode - pc), 4u * (uint64_t)pc, &insn);
        if (st != XXBYTE_STATUS_OK) {
            put_prefix(out, flags, 4u * (uint64_t)pc, at, 4);
            if (labels[pc] >= 0) xx_buf_appendf(out, "L%d: ", (int)labels[pc]);
            xx_buf_appendf(out, "db 0x%02X, 0x%02X, 0x%02X, 0x%02X\n", at[0], at[1], at[2], at[3]);
            ++pc;
            continue;
        }
        put_prefix(out, flags, 4u * (uint64_t)pc, at, insn.size);
        if (labels[pc] >= 0) xx_buf_appendf(out, "L%d: ", (int)labels[pc]);
        xx_buf_append_str(out, insn.mnemonic);
        xxbyte_luau_format_text(&insn, out, &hooks);
        xx_buf_append_char(out, '\n');
        pc += insn.size / 4u;
    }
    xx_buf_append_char(out, '\n');
    xx_mem_free(labels);
    return xx_buf_ok(out) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
}

xxbyte_status xxbyte_luau_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    luau_chunk c;
    xxbyte_status st;
    uint32_t i;
    if (mode != XXBYTE_MODE_AUTO && xxbyte_check_mode(XXBYTE_FAMILY_LUAU, mode) != XXBYTE_STATUS_OK) return XXBYTE_STATUS_UNSUPPORTED_MODE;
    st = luau_chunk_parse(&c, data, size);
    if (st == XXBYTE_STATUS_OK && c.version == 0) {
        xx_buf_append_str(out, "; compile error: ");
        put_escaped(out, data + 1, (uint32_t)(size - 1u > 0xFFFFFFu ? 0xFFFFFFu : size - 1u));
        xx_buf_append_char(out, '\n');
        luau_chunk_free(&c);
        return xx_buf_ok(out) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    if (st != XXBYTE_STATUS_OK) {
        luau_chunk_free(&c);
        return st;
    }
    if (mode == XXBYTE_MODE_AUTO) mode = c.version;
    xx_buf_appendf(out, "; Luau bytecode version %u", (unsigned)c.version);
    if (c.version >= 4) xx_buf_appendf(out, ", type information version %u", (unsigned)c.typesversion);
    xx_buf_appendf(out, "\n; %u strings, %u functions, main function %u\n", (unsigned)c.string_count, (unsigned)c.proto_count, (unsigned)c.main_id);
    for (i = 0; i < c.string_count; ++i) {
        xx_buf_appendf(out, "; S%u = ", (unsigned)i + 1u);
        put_escaped(out, c.strings[i].p, c.strings[i].len);
        xx_buf_append_char(out, '\n');
    }
    for (i = 0; i < c.udt_count; ++i) {
        const luau_string *s = luau_str(&c, c.udt_name[i]);
        if (s == NULL) continue;
        xx_buf_appendf(out, "; userdata type %u = ", (unsigned)i + 1u);
        put_escaped(out, s->p, s->len);
        xx_buf_append_char(out, '\n');
    }
    if (c.main_id >= c.proto_count) xx_buf_append_str(out, "; the main function index is out of range\n");
    for (i = 0; i < c.proto_count && st == XXBYTE_STATUS_OK; ++i) st = list_function(&c, i, mode, listing_flags, out);
    luau_chunk_free(&c);
    if (st == XXBYTE_STATUS_OK && !xx_buf_ok(out)) st = XXBYTE_STATUS_OUT_OF_MEMORY;
    return st;
}

#endif
