/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * AngelScript saved-bytecode streams (asIScriptModule::SaveByteCode, the
 * format of AngelScript 2.39.0). The layout follows asCReader::ReadInner
 * and the functions it calls in the SDK's as_restore.cpp (zlib licence,
 * Andreas Jonsson), read for facts; no SDK code is used.
 *
 * The stream is read twice: the first pass collects the tables at its end
 * (used types, type ids, functions, global properties, string constants,
 * object properties) and the second prints the listing, naming what the
 * instruction arguments refer to.
 */

#include "xxbyte_angelscript_internal.h"
#include "xxbyte/xxbyte_xxfc.h"

#include <xxfclib/memory/xx_memory.h>

#if XXBYTE_USE_ANGELSCRIPT

#define AS_SANITY 1000000u
#define AS_MAX_DEPTH 32
#define AS_STR_SHOWN 48u
/* Rendered type names and signatures are clipped to these lengths: types
 * are cached and referenced by index, so without a limit a template whose
 * arguments refer to the previous cached type grows exponentially. */
#define AS_MAX_TYPE_TEXT 512u
#define AS_MAX_SIG_TEXT 4096u

#define AS_FUNC_SYSTEM 0
#define AS_FUNC_SCRIPT 1
#define AS_FUNC_INTERFACE 2
#define AS_FUNC_VIRTUAL 3
#define AS_FUNC_FUNCDEF 4

#define AS_OBJ_REF (1u << 0)
#define AS_OBJ_VALUE (1u << 1)
#define AS_OBJ_SCRIPT_OBJECT (1u << 21)
#define AS_OBJ_SHARED (1u << 22)
#define AS_OBJ_FUNCDEF (1u << 24)
#define AS_OBJ_ENUM (1u << 26)
#define AS_OBJ_TYPEDEF (1u << 28)

#define AS_TT_IDENTIFIER 5u

/* A growable array of pool offsets. */
typedef struct as_vec {
    size_t *v;
    size_t n, cap;
} as_vec;

typedef struct as_class {
    size_t name; /* rendered "ns::name" */
    uint64_t flags;
    uint32_t size;
    int external;
} as_class;

typedef struct as_ctx {
    const uint8_t *d;
    size_t n, at;
    xxbyte_status st;
    int output;
    int depth;
    int stripped;
    xx_buf_t *out;
    uint32_t lflags;
    xx_buf_t pool;
    as_vec strings, string_len; /* saved strings: pool offset and length */
    as_vec dtypes;              /* saved data types, rendered */
    as_vec funcs;               /* saved functions, rendered signature */
    as_vec externals;           /* external shared types, rendered */
    as_class *classes;
    size_t class_count;
    /* the tables at the end of the stream */
    as_vec used_types, used_typeids, used_funcs, used_globals, used_strings, used_string_len, used_props, binds;
    const struct as_ctx *tables; /* pass 1, for the comments of pass 2 */
    uint32_t script_functions;
} as_ctx;

/* ---- helpers ---- */

static int vec_push(as_ctx *c, as_vec *v, size_t value)
{
    if (v->n == v->cap) {
        size_t cap = v->cap ? v->cap * 2 : 16;
        size_t *p = (size_t *)xx_mem_realloc(v->v, cap * sizeof(size_t));
        if (p == NULL) {
            c->st = XXBYTE_STATUS_OUT_OF_MEMORY;
            return 0;
        }
        v->v = p;
        v->cap = cap;
    }
    v->v[v->n++] = value;
    return 1;
}

static void vec_free(as_vec *v)
{
    xx_mem_free(v->v);
    v->v = NULL;
    v->n = v->cap = 0;
}

/* Stores bytes in the pool (NUL-terminated); returns the offset. */
static size_t pool_add(as_ctx *c, const void *data, size_t size)
{
    size_t off = c->pool.size;
    if (!xx_buf_append(&c->pool, data, size) || !xx_buf_append_char(&c->pool, 0)) {
        c->st = XXBYTE_STATUS_OUT_OF_MEMORY;
        return 0;
    }
    return off;
}

static const char *pool_str(const as_ctx *c, size_t off)
{
    return c->pool.data ? c->pool.data + off : "";
}

static int ok(const as_ctx *c)
{
    return c->st == XXBYTE_STATUS_OK;
}

static int fail(as_ctx *c, xxbyte_status st)
{
    if (c->st == XXBYTE_STATUS_OK) {
        c->st = st;
    }
    return 0;
}

static int rd_u8(as_ctx *c, uint32_t *v)
{
    if (!ok(c)) {
        return 0;
    }
    if (c->at >= c->n) {
        return fail(c, XXBYTE_STATUS_TRUNCATED);
    }
    *v = c->d[c->at++];
    return 1;
}

/* asCReader::ReadEncodedUInt64 (any form is accepted) */
static int rd_enc64(as_ctx *c, int64_t *v)
{
    uint32_t n;
    xxbyte_status st;

    if (!ok(c)) {
        return 0;
    }
    st = xxbyte_angelscript_read_encoded(c->d + c->at, c->n - c->at, 0, v, &n);
    if (st != XXBYTE_STATUS_OK) {
        return fail(c, st);
    }
    c->at += n;
    return 1;
}

/* asCReader::ReadEncodedUInt: the high half must be 0 or all ones */
static int rd_uint(as_ctx *c, uint32_t *v)
{
    int64_t q;
    uint32_t hi;

    if (!rd_enc64(c, &q)) {
        return 0;
    }
    hi = (uint32_t)((uint64_t)q >> 32);
    if (hi != 0 && hi != 0xFFFFFFFFu) {
        return fail(c, XXBYTE_STATUS_INVALID_INSTRUCTION);
    }
    *v = (uint32_t)(uint64_t)q;
    return 1;
}

static int rd_count(as_ctx *c, uint32_t *v)
{
    if (!rd_uint(c, v)) {
        return 0;
    }
    if (*v > AS_SANITY) {
        return fail(c, XXBYTE_STATUS_INVALID_INSTRUCTION);
    }
    return 1;
}

/* asCReader::ReadString: even = new string of len / 2 bytes, odd = reference */
static int rd_string(as_ctx *c, size_t *off, size_t *len)
{
    uint32_t v;

    if (!rd_count(c, &v)) {
        return 0;
    }
    if (v & 1u) {
        if (v / 2 >= c->strings.n) {
            return fail(c, XXBYTE_STATUS_INVALID_INSTRUCTION);
        }
        *off = c->strings.v[v / 2];
        *len = c->string_len.v[v / 2];
        return 1;
    }
    v /= 2;
    if (v > c->n - c->at) {
        return fail(c, XXBYTE_STATUS_TRUNCATED);
    }
    *off = pool_add(c, c->d + c->at, v);
    *len = v;
    c->at += v;
    if (!ok(c)) {
        return 0;
    }
    if (v > 0 && (!vec_push(c, &c->strings, *off) || !vec_push(c, &c->string_len, v))) {
        return 0;
    }
    return 1;
}

static int rd_name(as_ctx *c, xx_buf_t *b)
{
    size_t off, len;
    if (!rd_string(c, &off, &len)) {
        return 0;
    }
    return xx_buf_append(b, pool_str(c, off), len);
}

/* Shortens b to at most limit bytes, ending in "..." */
static void clip_text(xx_buf_t *b, size_t limit)
{
    if (b->size > limit && b->data != NULL) {
        b->size = limit - 3u;
        memcpy(b->data + b->size, "...", 3);
        b->size += 3u;
        b->data[b->size] = 0;
    }
}

static void put_escaped(xx_buf_t *b, const char *s, size_t len, size_t limit)
{
    size_t i;

    xx_buf_append_char(b, '"');
    for (i = 0; i < len && i < limit; ++i) {
        unsigned char ch = (unsigned char)s[i];
        if (ch == '"' || ch == '\\') {
            xx_buf_append_char(b, '\\');
            xx_buf_append_char(b, (char)ch);
        } else if (ch == '\n') {
            xx_buf_append_str(b, "\\n");
        } else if (ch == '\t') {
            xx_buf_append_str(b, "\\t");
        } else if (ch < 0x20 || ch >= 0x7F) {
            xx_buf_appendf(b, "\\x%02X", ch);
        } else {
            xx_buf_append_char(b, (char)ch);
        }
    }
    xx_buf_append_char(b, '"');
    if (len > limit) {
        xx_buf_append_str(b, "...");
    }
}

static const char *token_name(uint32_t t)
{
    switch (t) {
        case 0: return "null";
        case 60: return "?";
        case 67: return "bool";
        case 70: return "int";
        case 71: return "int8";
        case 72: return "int16";
        case 73: return "int64";
        case 77: return "uint";
        case 78: return "uint8";
        case 79: return "uint16";
        case 80: return "uint64";
        case 81: return "float";
        case 82: return "void";
        case 94: return "double";
        case 110: return "auto";
        default: return NULL;
    }
}

static void put_token(xx_buf_t *b, uint32_t t)
{
    const char *name = token_name(t);
    if (name) {
        xx_buf_append_str(b, name);
    } else {
        xx_buf_appendf(b, "token_%u", t);
    }
}

static int rd_datatype(as_ctx *c, xx_buf_t *b);

/* asCReader::ReadTypeInfo; renders the type name, "" for none */
static int rd_typeinfo(as_ctx *c, xx_buf_t *b)
{
    uint32_t ch;
    xx_buf_t ns;
    int r = 1;

    if (!rd_u8(c, &ch)) {
        return 0;
    }
    if (++c->depth > AS_MAX_DEPTH) {
        --c->depth;
        return fail(c, XXBYTE_STATUS_INVALID_INSTRUCTION);
    }
    xx_buf_init(&ns);
    if (ch == 'a') {
        uint32_t count, i;
        xx_buf_t name;
        xx_buf_init(&name);
        r = rd_name(c, &name) && rd_name(c, &ns) && rd_count(c, &count);
        if (r && count > 100) {
            r = fail(c, XXBYTE_STATUS_INVALID_INSTRUCTION);
        }
        if (r) {
            if (ns.size) {
                xx_buf_append(b, ns.data, ns.size);
                xx_buf_append_str(b, "::");
            }
            xx_buf_append(b, name.data, name.size);
            xx_buf_append_char(b, '<');
            for (i = 0; r && i < count; ++i) {
                uint32_t k;
                if (i) {
                    xx_buf_append_str(b, ", ");
                }
                r = rd_u8(c, &k);
                if (r && k == 's') {
                    r = rd_datatype(c, b);
                } else if (r) {
                    uint32_t t = 0;
                    r = rd_uint(c, &t);
                    put_token(b, t);
                }
            }
            xx_buf_append_char(b, '>');
        }
        xx_buf_free(&name);
    } else if (ch == 'l') {
        xx_buf_append_str(b, "$list<");
        r = rd_typeinfo(c, b);
        xx_buf_append_char(b, '>');
    } else if (ch == 's') {
        r = rd_name(c, b);
    } else if (ch == 'o') {
        xx_buf_t name;
        xx_buf_init(&name);
        r = rd_name(c, &name) && rd_name(c, &ns);
        if (r) {
            if (ns.size) {
                xx_buf_append(b, ns.data, ns.size);
                xx_buf_append_str(b, "::");
            }
            xx_buf_append(b, name.data, name.size);
        }
        xx_buf_free(&name);
    } else if (ch == 'c') {
        xx_buf_t name;
        xx_buf_init(&name);
        r = rd_name(c, &name) && rd_typeinfo(c, b);
        if (r) {
            xx_buf_append_str(b, "::");
            xx_buf_append(b, name.data, name.size);
        }
        xx_buf_free(&name);
    } else if (ch != 0) {
        r = fail(c, XXBYTE_STATUS_INVALID_INSTRUCTION);
    }
    xx_buf_free(&ns);
    --c->depth;
    clip_text(b, AS_MAX_TYPE_TEXT);
    if (!xx_buf_ok(b)) {
        return fail(c, XXBYTE_STATUS_OUT_OF_MEMORY);
    }
    return r && ok(c);
}

/* asCReader::ReadDataType: a cache index + 1, or 0 and a new type */
static int rd_datatype(as_ctx *c, xx_buf_t *b)
{
    uint32_t idx, token, bits;
    size_t slot;
    xx_buf_t t;
    int r;

    if (!rd_uint(c, &idx)) {
        return 0;
    }
    if (idx != 0) {
        if (idx - 1u >= c->dtypes.n) {
            return fail(c, XXBYTE_STATUS_INVALID_INSTRUCTION);
        }
        return xx_buf_append_str(b, pool_str(c, c->dtypes.v[idx - 1u])) ? 1 : fail(c, XXBYTE_STATUS_OUT_OF_MEMORY);
    }
    if (!rd_uint(c, &token)) {
        return 0;
    }
    /* the slot is taken before the type info is read, as the engine does */
    slot = c->dtypes.n;
    if (!vec_push(c, &c->dtypes, pool_add(c, "?", 1))) {
        return 0;
    }
    xx_buf_init(&t);
    r = 1;
    if (token == AS_TT_IDENTIFIER) {
        xx_buf_t name;
        xx_buf_init(&name);
        r = rd_typeinfo(c, &name);
        if (r && rd_u8(c, &bits)) {
            int handle = bits & 1, to_const = bits & 2, ref = bits & 4, ro = bits & 8;
            if (handle ? to_const : ro) {
                xx_buf_append_str(&t, "const ");
            }
            xx_buf_append(&t, name.data, name.size);
            if (handle) {
                xx_buf_append_char(&t, '@');
                if (ro) {
                    xx_buf_append_str(&t, "const");
                }
            }
            if (ref) {
                xx_buf_append_char(&t, '&');
            }
        }
        xx_buf_free(&name);
    } else if (rd_u8(c, &bits)) {
        if ((bits & 8) && !(bits & 1)) {
            xx_buf_append_str(&t, "const ");
        }
        put_token(&t, token);
        if (bits & 1) {
            xx_buf_append_char(&t, '@');
        }
        if (bits & 4) {
            xx_buf_append_char(&t, '&');
        }
    }
    if (r && ok(c)) {
        if (!xx_buf_ok(&t)) {
            fail(c, XXBYTE_STATUS_OUT_OF_MEMORY);
        } else {
            clip_text(&t, AS_MAX_TYPE_TEXT);
            c->dtypes.v[slot] = pool_add(c, t.data ? t.data : "", t.size);
            xx_buf_append(b, t.data ? t.data : "", t.size);
        }
    }
    xx_buf_free(&t);
    return ok(c);
}

/* ---- output ---- */

static void put(as_ctx *c, const char *text)
{
    if (c->output) {
        xx_buf_append_str(c->out, text);
    }
}

#define PUTF(c, ...)                              \
    do {                                          \
        if ((c)->output) {                        \
            xx_buf_appendf((c)->out, __VA_ARGS__); \
        }                                         \
    } while (0)

static int prefix(as_ctx *c, size_t offset, const uint8_t *bytes, size_t size)
{
    size_t i, shown = size < 8 ? size : 8, width = 0;
    xx_buf_t *out = c->out;

    if ((c->lflags & XXBYTE_LISTING_NO_ADDRESS) == 0) {
        xx_buf_appendf(out, "%08llX  ", (unsigned long long)offset);
    }
    if ((c->lflags & XXBYTE_LISTING_NO_BYTES) != 0) {
        return 1;
    }
    for (i = 0; i < shown; ++i) {
        if (i + 1 == 8 && size > 8) {
            xx_buf_append_str(out, "..");
            width += 2;
            break;
        }
        xx_buf_appendf(out, i == 0 ? "%02X" : " %02X", bytes[i]);
        width += i == 0 ? 2 : 3;
    }
    while (width < 25) {
        xx_buf_append_char(out, ' ');
        ++width;
    }
    return 1;
}

static const char *table_entry(const as_ctx *c, const as_vec *v, int64_t index)
{
    const as_ctx *t = c->tables;
    if (t == NULL || index < 0 || (uint64_t)index >= v->n) {
        return NULL;
    }
    return pool_str(t, v->v[index]);
}

/* ---- functions ---- */

typedef struct as_sig {
    xx_buf_t text;
    xx_buf_t object;
    uint32_t func_type;
    uint32_t params;
} as_sig;

static const char *func_type_name(uint32_t t)
{
    static const char *const names[8] = {"system", "script", "interface", "virtual", "funcdef", "imported", "delegate", "template"};
    return t < 8 ? names[t] : "unknown";
}

/* asCReader::ReadFunctionSignature */
static int rd_signature(as_ctx *c, as_sig *s)
{
    xx_buf_t name, ret, ns, parent;
    xx_buf_t *params = NULL;
    size_t *defaults = NULL, *default_len = NULL;
    uint32_t count = 0, i, n, val, traits, b;
    uint32_t inout[256];
    int template_func;
    int r = 0;

    xx_buf_init(&name);
    xx_buf_init(&ret);
    xx_buf_init(&ns);
    xx_buf_init(&parent);
    memset(inout, 0, sizeof(inout));
    s->func_type = AS_FUNC_SYSTEM;
    s->params = 0;
    if (!rd_name(c, &name)) {
        goto done;
    }
    if (name.size == 6 && memcmp(name.data, "$dlgte", 6) == 0) {
        /* the delegate factory: nothing else is stored */
        xx_buf_append_str(&s->text, "delegate factory $dlgte");
        r = 1;
        goto done;
    }
    if (!rd_datatype(c, &ret) || !rd_count(c, &count)) {
        goto done;
    }
    if (count > 256) {
        fail(c, XXBYTE_STATUS_INVALID_INSTRUCTION);
        goto done;
    }
    s->params = count;
    if (count) {
        params = (xx_buf_t *)xx_mem_calloc(count, sizeof(xx_buf_t));
        defaults = (size_t *)xx_mem_calloc(count, sizeof(size_t));
        default_len = (size_t *)xx_mem_calloc(count, sizeof(size_t));
        if (params == NULL || defaults == NULL || default_len == NULL) {
            fail(c, XXBYTE_STATUS_OUT_OF_MEMORY);
            goto done;
        }
        for (i = 0; i < count; ++i) {
            xx_buf_init(&params[i]);
            defaults[i] = (size_t)-1;
        }
    }
    for (i = 0; i < count; ++i) {
        if (!rd_datatype(c, &params[i])) {
            goto done;
        }
    }
    if (count > 0) {
        if (!rd_uint(c, &n)) {
            goto done;
        }
        if (n > count) {
            fail(c, XXBYTE_STATUS_INVALID_INSTRUCTION);
            goto done;
        }
        for (i = 0; i < n; ++i) {
            if (!rd_uint(c, &inout[i])) {
                goto done;
            }
        }
    }
    if (!rd_uint(c, &val)) {
        goto done;
    }
    template_func = (val & 128u) != 0;
    s->func_type = val & ~128u;
    if (count > 0) {
        if (!rd_uint(c, &n)) {
            goto done;
        }
        if (n > count) {
            fail(c, XXBYTE_STATUS_INVALID_INSTRUCTION);
            goto done;
        }
        for (i = 0; i < n; ++i) {
            if (!rd_string(c, &defaults[count - 1 - i], &default_len[count - 1 - i])) {
                goto done;
            }
        }
    }
    if (!rd_typeinfo(c, &s->object) || !rd_u8(c, &traits)) {
        goto done;
    }
    if (s->object.size == 0) {
        if (s->func_type == AS_FUNC_FUNCDEF) {
            if (!rd_u8(c, &b)) {
                goto done;
            }
            if (b == 'n') {
                if (!rd_name(c, &ns)) {
                    goto done;
                }
            } else if (b == 'o') {
                if (!rd_typeinfo(c, &parent)) {
                    goto done;
                }
            } else {
                fail(c, XXBYTE_STATUS_INVALID_INSTRUCTION);
                goto done;
            }
        } else if (!rd_name(c, &ns)) {
            goto done;
        }
    }
    /* render */
    {
        xx_buf_t *t = &s->text;
        if (traits & 2) {
            xx_buf_append_str(t, "private ");
        }
        if (traits & 4) {
            xx_buf_append_str(t, "protected ");
        }
        xx_buf_append(t, ret.data ? ret.data : "", ret.size);
        xx_buf_append_char(t, ' ');
        if (s->object.size) {
            xx_buf_append(t, s->object.data, s->object.size);
            xx_buf_append_str(t, "::");
        } else if (parent.size) {
            xx_buf_append(t, parent.data, parent.size);
            xx_buf_append_str(t, "::");
        } else if (ns.size) {
            xx_buf_append(t, ns.data, ns.size);
            xx_buf_append_str(t, "::");
        }
        xx_buf_append(t, name.data, name.size);
        if (template_func) {
            uint32_t k;
            if (!rd_count(c, &n)) {
                goto done;
            }
            xx_buf_append_char(t, '<');
            for (k = 0; k < n; ++k) {
                xx_buf_t sub;
                int got;
                xx_buf_init(&sub);
                got = rd_datatype(c, &sub);
                if (got && t->size <= AS_MAX_SIG_TEXT) { /* the rest is clipped anyway */
                    if (k) {
                        xx_buf_append_str(t, ", ");
                    }
                    xx_buf_append(t, sub.data ? sub.data : "", sub.size);
                }
                xx_buf_free(&sub);
                if (!got) {
                    goto done;
                }
            }
            xx_buf_append_char(t, '>');
        }
        xx_buf_append_char(t, '(');
        for (i = 0; i < count; ++i) {
            if (i) {
                xx_buf_append_str(t, ", ");
            }
            xx_buf_append(t, params[i].data ? params[i].data : "", params[i].size);
            if (i < 256) {
                uint32_t f = inout[i] & 3u;
                if (f == 1) {
                    xx_buf_append_str(t, "in");
                } else if (f == 2) {
                    xx_buf_append_str(t, "out");
                } else if (f == 3) {
                    xx_buf_append_str(t, "inout");
                }
            }
            if (defaults[i] != (size_t)-1) {
                xx_buf_append_str(t, " = ");
                xx_buf_append(t, pool_str(c, defaults[i]), default_len[i]);
            }
        }
        if (traits & 128) {
            xx_buf_append_str(t, count ? ", ..." : "...");
        }
        xx_buf_append_char(t, ')');
        if (traits & 1) {
            xx_buf_append_str(t, " const");
        }
        if (traits & 8) {
            xx_buf_append_str(t, " final");
        }
        if (traits & 16) {
            xx_buf_append_str(t, " override");
        }
        if (traits & 32) {
            xx_buf_append_str(t, " explicit");
        }
        if (traits & 64) {
            xx_buf_append_str(t, " property");
        }
    }
    r = 1;
done:
    if (params) {
        for (i = 0; i < count; ++i) {
            xx_buf_free(&params[i]);
        }
    }
    xx_mem_free(params);
    xx_mem_free(defaults);
    xx_mem_free(default_len);
    xx_buf_free(&name);
    xx_buf_free(&ret);
    xx_buf_free(&ns);
    xx_buf_free(&parent);
    clip_text(&s->text, AS_MAX_SIG_TEXT);
    if (!xx_buf_ok(&s->text) || !xx_buf_ok(&s->object)) {
        return fail(c, XXBYTE_STATUS_OUT_OF_MEMORY);
    }
    return r && ok(c);
}

static int is_external(const as_ctx *c, const xx_buf_t *object)
{
    size_t i;
    if (object->size == 0) {
        return 0;
    }
    for (i = 0; i < c->externals.n; ++i) {
        const char *e = pool_str(c, c->externals.v[i]);
        if (strlen(e) == object->size && memcmp(e, object->data, object->size) == 0) {
            return 1;
        }
    }
    return 0;
}

/* One instruction as the engine's reader reads it (any encoded-integer
 * form). Returns its size, 0 on failure. */
static size_t skip_instruction(as_ctx *c)
{
    size_t start = c->at;
    uint32_t op, i;

    if (!rd_u8(c, &op)) {
        return 0;
    }
    if (op >= XXBYTE_ANGELSCRIPT_OPCODE_COUNT) {
        return (size_t)fail(c, XXBYTE_STATUS_INVALID_INSTRUCTION);
    }
    for (i = 0; i < xxbyte_as_ops[op].count; ++i) {
        uint32_t w = xxbyte_as_ops[op].width[i];
        if (w == 2) {
            uint32_t v;
            if (!rd_uint(c, &v)) {
                return 0;
            }
            if ((v >> 16) != 0 && (v >> 16) != 0xFFFFu) {
                return (size_t)fail(c, XXBYTE_STATUS_INVALID_INSTRUCTION);
            }
        } else if (w == 4) {
            uint32_t v;
            if (!rd_uint(c, &v)) {
                return 0;
            }
        } else {
            int64_t v;
            if (!rd_enc64(c, &v)) {
                return 0;
            }
        }
    }
    return c->at - start;
}

static void instruction_comment(as_ctx *c, const xxbyte_instruction *insn, uint32_t index, uint32_t count, xx_buf_t *cm)
{
    const xxbyte_as_op *op = &xxbyte_as_ops[insn->opcode];
    uint32_t i;
    const char *typeid_text = NULL;

    for (i = 0; i < op->count && i < insn->operand_count; ++i) {
        if (op->role[i] == XXBYTE_ANGELSCRIPT_ROLE_TYPEID) {
            typeid_text = table_entry(c, &c->tables->used_typeids, insn->operands[i].value);
        }
    }
    for (i = 0; i < op->count && i < insn->operand_count; ++i) {
        const xxbyte_operand *o = &insn->operands[i];
        const char *text = NULL;
        size_t mark = cm->size;
        if (cm->size) {
            xx_buf_append_str(cm, ", ");
        }
        switch (op->role[i]) {
            case XXBYTE_ANGELSCRIPT_ROLE_BRANCH: {
                int64_t target = (int64_t)index + 1 + o->value;
                if (target >= 0 && target <= (int64_t)count) {
                    xx_buf_appendf(cm, "-> %lld", (long long)target);
                } else {
                    xx_buf_appendf(cm, "-> %lld (outside)", (long long)target);
                }
                continue;
            }
            case XXBYTE_ANGELSCRIPT_ROLE_FUNCTION:
                if (insn->opcode == 64) {
                    if (o->value == 0) {
                        xx_buf_append_str(cm, "no constructor");
                        continue;
                    }
                    text = table_entry(c, &c->tables->used_funcs, o->value - 1);
                } else {
                    text = table_entry(c, &c->tables->used_funcs, o->value);
                }
                break;
            case XXBYTE_ANGELSCRIPT_ROLE_FUNCPTR: text = table_entry(c, &c->tables->used_funcs, o->value); break;
            case XXBYTE_ANGELSCRIPT_ROLE_IMPORT: text = table_entry(c, &c->tables->binds, o->value); break;
            case XXBYTE_ANGELSCRIPT_ROLE_TYPE: text = table_entry(c, &c->tables->used_types, o->value); break;
            case XXBYTE_ANGELSCRIPT_ROLE_TYPEID: text = typeid_text; break;
            case XXBYTE_ANGELSCRIPT_ROLE_PROPERTY:
                /* list patterns adjust the offset instead (SListAdjuster) */
                if (typeid_text == NULL || strncmp(typeid_text, "$list<", 6) != 0) {
                    text = table_entry(c, &c->tables->used_props, o->value);
                }
                break;
            case XXBYTE_ANGELSCRIPT_ROLE_GLOBAL:
                if (o->kind == XXBYTE_INDEX_STRING) {
                    const char *s = table_entry(c, &c->tables->used_strings, o->value);
                    if (s) {
                        put_escaped(cm, s, c->tables->used_string_len.v[o->value], AS_STR_SHOWN);
                        continue;
                    }
                } else {
                    text = table_entry(c, &c->tables->used_globals, o->value);
                }
                break;
            default: break;
        }
        if (text) {
            xx_buf_append_str(cm, text);
        } else {
            cm->size = mark; /* nothing to say */
            if (cm->data) {
                cm->data[mark] = 0;
            }
        }
    }
    if (insn->opcode == XXBYTE_AS_OP_JMPP) {
        if (cm->size) {
            xx_buf_append_str(cm, ", ");
        }
        xx_buf_appendf(cm, "switch, %u entries", (unsigned)insn->table_count);
    }
}

/* Lists count instructions at c->d[start..]. */
static void list_bytecode(as_ctx *c, size_t start, uint32_t count, const uint32_t *lines, uint32_t line_count)
{
    size_t at = start;
    uint32_t i, li = 0;
    uint32_t fmt_flags = (c->lflags & XXBYTE_LISTING_UPPERCASE) ? XXBYTE_FORMAT_UPPERCASE : 0;
    xx_buf_t cm;

    xx_buf_init(&cm);
    for (i = 0; i < count; ++i) {
        xxbyte_instruction insn;
        size_t size;
        as_ctx probe = *c;
        xxbyte_status st;

        while (li + 1 < line_count && lines[li] <= i) {
            if (lines[li] == i) {
                PUTF(c, "                ; line %u, column %u\n", (unsigned)(lines[li + 1] & 0xFFFFFu), (unsigned)(lines[li + 1] >> 20));
            }
            li += 2;
        }
        probe.at = at;
        probe.output = 0;
        probe.st = XXBYTE_STATUS_OK; /* c may already have failed (the partial listing of a damaged function) */
        size = skip_instruction(&probe);
        if (size == 0) {
            break;
        }
        st = xxbyte_decode(XXBYTE_FAMILY_ANGELSCRIPT, XXBYTE_ANGELSCRIPT_MODE_STREAM, c->d + at, c->n - at, at, &insn);
        prefix(c, at, c->d + at, size);
        xx_buf_appendf(c->out, "%5u  ", (unsigned)i);
        if (st == XXBYTE_STATUS_OK && insn.size == size) {
            xx_buf_clear(&cm);
            xxbyte_format_buf(&insn, fmt_flags, NULL, NULL, c->out);
            instruction_comment(c, &insn, i, count, &cm);
            if (cm.size) {
                xx_buf_append_str(c->out, "  ; ");
                xx_buf_append(c->out, cm.data, cm.size);
            }
        } else {
            size_t k;
            xx_buf_append_str(c->out, "db");
            for (k = 0; k < size; ++k) {
                xx_buf_appendf(c->out, k == 0 ? " 0x%02X" : ", 0x%02X", c->d[at + k]);
            }
            xx_buf_appendf(c->out, "  ; %s with a non-canonical argument encoding", xxbyte_as_ops[c->d[at]].name);
        }
        xx_buf_append_char(c->out, '\n');
        at += size;
    }
    xx_buf_free(&cm);
}

static int rd_function(as_ctx *c, const char *role);

/* The rest of a script function after its signature (ReadFunction). */
static int rd_script_body(as_ctx *c, as_sig *s, size_t index, const char *role)
{
    uint32_t bits, count, i, var_space, n;
    size_t code_start;
    uint32_t *lines = NULL;
    uint32_t line_count = 0;
    int r = 0;

    if (!rd_u8(c, &bits)) {
        return 0;
    }
    PUTF(c, "\nfunction %u: %s%s%s%s  ; %s\n", (unsigned)index, (bits & 1) ? "shared " : "", (bits & 4) ? "external " : "", s->text.data ? s->text.data : "",
         (bits & 32) ? " explicit" : "", role);
    if (bits & 4) {
        return 1;
    }
    ++c->script_functions;
    if (!rd_count(c, &count)) {
        return 0;
    }
    code_start = c->at;
    for (i = 0; i < count; ++i) {
        if (!skip_instruction(c)) {
            PUTF(c, "    ; bytecode instruction %u of %u does not read\n", (unsigned)i, (unsigned)count);
            if (c->output) {
                list_bytecode(c, code_start, i, NULL, 0);
            }
            return 0;
        }
    }
    if (!rd_count(c, &var_space)) {
        return 0;
    }
    PUTF(c, "    ; %u instructions, %llu bytes, variable space %u\n", (unsigned)count, (unsigned long long)(c->at - code_start), (unsigned)var_space);
    if (bits & 8) {
        if (!rd_count(c, &n)) {
            return 0;
        }
        for (i = 0; i < n; ++i) {
            uint32_t pos, off, opt;
            static const char *const options[5] = {"uninit", "init", "block begin", "block end", "declared"};
            if (!rd_count(c, &pos) || !rd_uint(c, &off) || !rd_uint(c, &opt)) {
                return 0;
            }
            if ((int32_t)off > 10000 || (int32_t)off < -10000 || opt > 4) {
                return fail(c, XXBYTE_STATUS_INVALID_INSTRUCTION);
            }
            PUTF(c, "    ; object variable at %u: v%d %s\n", (unsigned)pos, (int)(int32_t)off, options[opt]);
        }
    }
    if (bits & 16) {
        if (!rd_count(c, &n)) {
            return 0;
        }
        for (i = 0; i < n; ++i) {
            uint32_t tp, cp, ss;
            if (!rd_count(c, &tp) || !rd_count(c, &cp) || !rd_uint(c, &ss)) {
                return 0;
            }
            if (ss > 100000u) {
                return fail(c, XXBYTE_STATUS_INVALID_INSTRUCTION);
            }
            PUTF(c, "    ; try at %u, catch at %u, stack %u\n", (unsigned)tp, (unsigned)cp, (unsigned)ss);
        }
    }
    if (!c->stripped) {
        if (!rd_count(c, &n)) {
            return 0;
        }
        if (n) {
            lines = (uint32_t *)xx_mem_alloc(n * sizeof(uint32_t));
            if (lines == NULL) {
                return fail(c, XXBYTE_STATUS_OUT_OF_MEMORY);
            }
        }
        line_count = n;
        for (i = 0; i < n; ++i) {
            if (!rd_uint(c, &lines[i])) {
                goto done;
            }
        }
        if (!rd_count(c, &n)) {
            goto done;
        }
        for (i = 0; i < n; ++i) {
            if ((i & 1u) == 0) {
                uint32_t pos;
                if (!rd_uint(c, &pos)) {
                    goto done;
                }
                PUTF(c, "    ; script section at %u: ", (unsigned)pos);
            } else {
                size_t off, len;
                if (!rd_string(c, &off, &len)) {
                    goto done;
                }
                if (c->output) {
                    put_escaped(c->out, pool_str(c, off), len, 256);
                }
                put(c, "\n");
            }
        }
    }
    if (!rd_count(c, &n)) {
        goto done;
    }
    for (i = 0; i < n; ++i) {
        uint32_t pos = 0, data;
        size_t off = 0, len = 0;
        xx_buf_t type;
        if (!c->stripped && (!rd_uint(c, &pos) || !rd_string(c, &off, &len))) {
            goto done;
        }
        if (!rd_uint(c, &data)) {
            goto done;
        }
        if ((int32_t)data > 10000 || (int32_t)data < -10000) {
            fail(c, XXBYTE_STATUS_INVALID_INSTRUCTION);
            goto done;
        }
        xx_buf_init(&type);
        if (!rd_datatype(c, &type)) {
            xx_buf_free(&type);
            goto done;
        }
        if (c->output) {
            xx_buf_appendf(c->out, "    ; variable v%d%s: %s", (int)((int32_t)data >> 1), (data & 1u) ? " (heap)" : "", type.data ? type.data : "");
            if (!c->stripped) {
                xx_buf_append_char(c->out, ' ');
                xx_buf_append(c->out, len ? pool_str(c, off) : "(temporary)", len ? len : 11);
                xx_buf_appendf(c->out, ", declared at %u", (unsigned)pos);
            }
            xx_buf_append_char(c->out, '\n');
        }
        xx_buf_free(&type);
    }
    if (!c->stripped) {
        size_t off, len;
        uint32_t declared;
        int64_t pc;
        if (!rd_string(c, &off, &len) || !rd_uint(c, &declared)) {
            goto done;
        }
        if (c->output) {
            xx_buf_append_str(c->out, "    ; section ");
            put_escaped(c->out, pool_str(c, off), len, 256);
            xx_buf_appendf(c->out, ", declared at line %u, column %u\n", (unsigned)(declared & 0xFFFFFu), (unsigned)(declared >> 20));
        }
        if (!rd_enc64(c, &pc)) {
            goto done;
        }
        if ((uint64_t)pc > s->params) {
            fail(c, XXBYTE_STATUS_INVALID_INSTRUCTION);
            goto done;
        }
        for (i = 0; i < (uint32_t)pc; ++i) {
            if (!rd_string(c, &off, &len)) {
                goto done;
            }
            if (c->output) {
                xx_buf_appendf(c->out, "    ; parameter %u: ", (unsigned)i);
                xx_buf_append(c->out, len ? pool_str(c, off) : "(unnamed)", len ? len : 9);
                xx_buf_append_char(c->out, '\n');
            }
        }
    }
    if (c->output) {
        list_bytecode(c, code_start, count, lines, line_count);
    }
    r = 1;
done:
    xx_mem_free(lines);
    return r && ok(c);
}

/* asCReader::ReadFunction */
static int rd_function(as_ctx *c, const char *role)
{
    uint32_t ch;
    size_t index;
    as_sig s;
    int r = 0;

    if (!rd_u8(c, &ch)) {
        return 0;
    }
    if (ch == 0) {
        return 1;
    }
    if (ch == 'r') {
        uint32_t idx;
        if (!rd_uint(c, &idx)) {
            return 0;
        }
        if (idx >= c->funcs.n) {
            return fail(c, XXBYTE_STATUS_INVALID_INSTRUCTION);
        }
        PUTF(c, "; %s: function %u, %s\n", role, (unsigned)idx, pool_str(c, c->funcs.v[idx]));
        return 1;
    }
    if (ch != 'f') {
        return fail(c, XXBYTE_STATUS_INVALID_INSTRUCTION);
    }
    index = c->funcs.n;
    if (!vec_push(c, &c->funcs, pool_add(c, "?", 1))) {
        return 0;
    }
    xx_buf_init(&s.text);
    xx_buf_init(&s.object);
    if (!rd_signature(c, &s)) {
        goto done;
    }
    {
        xx_buf_t full;
        xx_buf_init(&full);
        xx_buf_appendf(&full, "%s %s", func_type_name(s.func_type), s.text.data ? s.text.data : "");
        if (!xx_buf_ok(&full)) {
            fail(c, XXBYTE_STATUS_OUT_OF_MEMORY);
            goto done;
        }
        c->funcs.v[index] = pool_add(c, full.data, full.size);
        xx_buf_free(&full);
    }
    if (s.func_type == AS_FUNC_SCRIPT) {
        if (is_external(c, &s.object)) {
            PUTF(c, "\nfunction %u: %s  ; %s, of an external shared type\n", (unsigned)index, s.text.data ? s.text.data : "", role);
            r = 1;
        } else {
            r = rd_script_body(c, &s, index, role);
        }
    } else if (s.func_type == AS_FUNC_VIRTUAL || s.func_type == AS_FUNC_INTERFACE) {
        uint32_t vft = 0;
        r = rd_uint(c, &vft);
        PUTF(c, "; %s: function %u, %s %s, vftable %u\n", role, (unsigned)index, func_type_name(s.func_type), s.text.data ? s.text.data : "", (unsigned)vft);
    } else if (s.func_type == AS_FUNC_FUNCDEF) {
        uint32_t bits = 0;
        r = rd_u8(c, &bits);
        PUTF(c, "; %s: function %u, funcdef %s%s%s\n", role, (unsigned)index, (bits & 1) ? "shared " : "", (bits & 2) ? "external " : "",
             s.text.data ? s.text.data : "");
    } else {
        PUTF(c, "; %s: function %u, %s %s\n", role, (unsigned)index, func_type_name(s.func_type), s.text.data ? s.text.data : "");
        r = 1;
    }
done:
    xx_buf_free(&s.text);
    xx_buf_free(&s.object);
    return r && ok(c);
}

/* ---- type declarations ---- */

static int rd_u64be(as_ctx *c, uint32_t size, uint64_t *v)
{
    uint32_t i;
    if (!ok(c)) {
        return 0;
    }
    if (c->n - c->at < size) {
        return fail(c, XXBYTE_STATUS_TRUNCATED);
    }
    *v = 0;
    for (i = 0; i < size; ++i) {
        *v = (*v << 8) | c->d[c->at + i];
    }
    c->at += size;
    return 1;
}

/* ReadTypeDeclaration phase 1. kind: 0 enum, 1 class, 2 typedef */
static int rd_decl1(as_ctx *c, int kind, as_class *cl)
{
    xx_buf_t name, ns;
    uint32_t size, ext = ' ';
    uint64_t flags;
    int r = 0;
    static const char *const kinds[3] = {"enum", "class", "typedef"};

    xx_buf_init(&name);
    xx_buf_init(&ns);
    memset(cl, 0, sizeof(*cl));
    if (!rd_name(c, &name) || !rd_u64be(c, 8, &flags) || !rd_count(c, &size) || !rd_name(c, &ns)) {
        goto done;
    }
    if ((kind == 0 && !(flags & AS_OBJ_ENUM)) || (kind == 1 && !(flags & (AS_OBJ_REF | AS_OBJ_VALUE)))) {
        fail(c, XXBYTE_STATUS_INVALID_INSTRUCTION);
        goto done;
    }
    if ((flags & AS_OBJ_SHARED) && !rd_u8(c, &ext)) {
        goto done;
    }
    if (ext != 'e' && ext != ' ') {
        fail(c, XXBYTE_STATUS_INVALID_INSTRUCTION);
        goto done;
    }
    {
        xx_buf_t full;
        xx_buf_init(&full);
        if (ns.size) {
            xx_buf_append(&full, ns.data, ns.size);
            xx_buf_append_str(&full, "::");
        }
        xx_buf_append(&full, name.data ? name.data : "", name.size);
        cl->name = pool_add(c, full.data ? full.data : "", full.size);
        xx_buf_free(&full);
    }
    cl->flags = flags;
    cl->size = size;
    cl->external = ext == 'e';
    if (cl->external && !vec_push(c, &c->externals, cl->name)) {
        goto done;
    }
    {
        const char *what = kinds[kind];
        if (kind == 1) {
            what = (flags & AS_OBJ_SCRIPT_OBJECT) && size == 0 ? "interface" : (flags & AS_OBJ_FUNCDEF) ? "funcdef" : "class";
        }
        PUTF(c, "%s %s  ; flags 0x%llX, size %u%s%s\n", what, pool_str(c, cl->name), (unsigned long long)flags, (unsigned)size,
             (flags & AS_OBJ_SHARED) ? ", shared" : "", cl->external ? ", external" : "");
    }
    r = 1;
done:
    xx_buf_free(&name);
    xx_buf_free(&ns);
    return r && ok(c);
}

static int enum_size(uint32_t token)
{
    switch (token) {
        case 71: case 78: return 1;
        case 72: case 79: return 2;
        case 70: case 77: return 4;
        case 73: case 80: return 8;
        default: return 0;
    }
}

static int rd_enum2(as_ctx *c)
{
    uint32_t token, count, i;
    int size;

    if (!rd_uint(c, &token) || !rd_count(c, &count)) {
        return 0;
    }
    size = enum_size(token);
    if (size == 0) {
        return fail(c, XXBYTE_STATUS_INVALID_INSTRUCTION);
    }
    PUTF(c, "    ; underlying type %s, %u values\n", token_name(token), (unsigned)count);
    for (i = 0; i < count; ++i) {
        size_t off, len;
        uint64_t v;
        if (!rd_string(c, &off, &len) || !rd_u64be(c, (uint32_t)size, &v)) {
            return 0;
        }
        if (c->output) {
            int64_t sv = (int64_t)v;
            if (size < 8 && token < 77 && (v >> (8 * size - 1)) & 1u) {
                sv = (int64_t)(v | (~(uint64_t)0 << (8 * size)));
            }
            xx_buf_append_str(c->out, "    ");
            xx_buf_append(c->out, pool_str(c, off), len);
            if (token < 77) {
                xx_buf_appendf(c->out, " = %lld\n", (long long)sv);
            } else {
                xx_buf_appendf(c->out, " = %llu\n", (unsigned long long)v);
            }
        }
    }
    return 1;
}

static int is_interface(const as_class *cl)
{
    return (cl->flags & AS_OBJ_SCRIPT_OBJECT) && cl->size == 0;
}

static int rd_class2(as_ctx *c, const as_class *cl)
{
    uint32_t n, i;
    xx_buf_t t;
    int iface = is_interface(cl);

    PUTF(c, "\n; %s %s: declaration\n", iface ? "interface" : "class", pool_str(c, cl->name));
    xx_buf_init(&t);
    if (!rd_typeinfo(c, &t)) {
        xx_buf_free(&t);
        return 0;
    }
    if (t.size && c->output) {
        xx_buf_appendf(c->out, "    ; derived from %s\n", t.data);
    }
    xx_buf_free(&t);
    if (!rd_count(c, &n)) {
        return 0;
    }
    for (i = 0; i < n; ++i) {
        uint32_t off = 0;
        xx_buf_init(&t);
        if (!rd_typeinfo(c, &t) || (!iface && !rd_count(c, &off))) {
            xx_buf_free(&t);
            return 0;
        }
        if (iface) {
            PUTF(c, "    ; implements %s\n", t.data ? t.data : "");
        } else {
            PUTF(c, "    ; implements %s, vftable offset %u\n", t.data ? t.data : "", (unsigned)off);
        }
        xx_buf_free(&t);
    }
    if (!iface) {
        if (!rd_function(c, "destructor") || !rd_count(c, &n)) {
            return 0;
        }
        for (i = 0; i < n; ++i) {
            if (!rd_function(c, "constructor") || !rd_function(c, "factory")) {
                return 0;
            }
        }
    }
    if (!rd_count(c, &n)) {
        return 0;
    }
    for (i = 0; i < n; ++i) {
        if (!rd_function(c, "method")) {
            return 0;
        }
    }
    if (!rd_count(c, &n)) {
        return 0;
    }
    for (i = 0; i < n; ++i) {
        if (!rd_function(c, "virtual function table")) {
            return 0;
        }
    }
    return 1;
}

static int rd_class3(as_ctx *c, const as_class *cl)
{
    uint32_t n, i;

    if (!rd_count(c, &n)) {
        return 0;
    }
    PUTF(c, "\n; class %s: %u properties\n", pool_str(c, cl->name), (unsigned)n);
    for (i = 0; i < n; ++i) {
        xx_buf_t name, type;
        uint32_t flags;
        int r;
        xx_buf_init(&name);
        xx_buf_init(&type);
        r = rd_name(c, &name) && rd_datatype(c, &type) && rd_uint(c, &flags);
        if (r && c->output) {
            xx_buf_appendf(c->out, "    %s%s%s%s %.*s\n", (flags & 1) ? "private " : "", (flags & 2) ? "protected " : "", (flags & 4) ? "(inherited) " : "",
                           type.data ? type.data : "", (int)name.size, name.data ? name.data : "");
        }
        xx_buf_free(&name);
        xx_buf_free(&type);
        if (!r) {
            return 0;
        }
    }
    return 1;
}

/* ---- the stream ---- */

static int rd_table_signature(as_ctx *c, as_vec *into)
{
    uint32_t ch;
    as_sig s;
    int r;

    if (!rd_u8(c, &ch)) {
        return 0;
    }
    if (ch == 'n') {
        return vec_push(c, into, pool_add(c, "null", 4));
    }
    xx_buf_init(&s.text);
    xx_buf_init(&s.object);
    r = rd_signature(c, &s);
    if (r) {
        xx_buf_t full;
        xx_buf_init(&full);
        xx_buf_appendf(&full, "%s %s", ch == 'a' ? "application" : ch == 's' ? "shared" : ch == 'm' ? "module" : "?", s.text.data ? s.text.data : "");
        r = xx_buf_ok(&full) ? vec_push(c, into, pool_add(c, full.data, full.size)) : fail(c, XXBYTE_STATUS_OUT_OF_MEMORY);
        xx_buf_free(&full);
    }
    xx_buf_free(&s.text);
    xx_buf_free(&s.object);
    return r && ok(c);
}

static void print_table(as_ctx *c, const char *title, const as_vec *v, const as_vec *lengths)
{
    size_t i;
    if (!c->output) {
        return;
    }
    xx_buf_appendf(c->out, "\n; %s: %llu\n", title, (unsigned long long)v->n);
    for (i = 0; i < v->n; ++i) {
        xx_buf_appendf(c->out, "    %4llu  ", (unsigned long long)i);
        if (lengths) {
            put_escaped(c->out, pool_str(c, v->v[i]), lengths->v[i], 1u << 20);
        } else {
            xx_buf_append_str(c->out, pool_str(c, v->v[i]));
        }
        xx_buf_append_char(c->out, '\n');
    }
}

static void parse(as_ctx *c, uint32_t mode)
{
    uint32_t flag, count, i;

    if (!rd_uint(c, &flag)) {
        return;
    }
    c->stripped = flag != 0;
    if (mode != XXBYTE_MODE_AUTO) {
        c->stripped = (mode & XXBYTE_ANGELSCRIPT_MODE_STRIPPED) != 0;
    }
    PUTF(c, "; AngelScript saved bytecode (2.39.0 format), %llu bytes\n; debug info %s%s\n", (unsigned long long)c->n, flag ? "stripped" : "present",
         mode != XXBYTE_MODE_AUTO && c->stripped != (flag != 0) ? (c->stripped ? " (read as stripped)" : " (read as present)") : "");

    /* enums */
    if (!rd_count(c, &count)) {
        return;
    }
    PUTF(c, "\n; enums: %u\n", (unsigned)count);
    for (i = 0; i < count; ++i) {
        as_class cl;
        if (!rd_decl1(c, 0, &cl)) {
            return;
        }
        if (!cl.external && !rd_enum2(c)) {
            return;
        }
    }
    /* classes and interfaces */
    if (!rd_count(c, &count)) {
        return;
    }
    PUTF(c, "\n; classes and interfaces: %u\n", (unsigned)count);
    if (count) {
        c->classes = (as_class *)xx_mem_calloc(count, sizeof(as_class));
        if (c->classes == NULL) {
            fail(c, XXBYTE_STATUS_OUT_OF_MEMORY);
            return;
        }
    }
    c->class_count = count;
    for (i = 0; i < count; ++i) {
        if (!rd_decl1(c, 1, &c->classes[i])) {
            return;
        }
    }
    /* funcdefs */
    if (!rd_count(c, &count)) {
        return;
    }
    PUTF(c, "\n; funcdefs: %u\n", (unsigned)count);
    for (i = 0; i < count; ++i) {
        if (!rd_function(c, "funcdef")) {
            return;
        }
    }
    for (i = 0; i < c->class_count; ++i) {
        if (is_interface(&c->classes[i]) && !c->classes[i].external && !rd_class2(c, &c->classes[i])) {
            return;
        }
    }
    for (i = 0; i < c->class_count; ++i) {
        if (!is_interface(&c->classes[i]) && !c->classes[i].external && !rd_class2(c, &c->classes[i])) {
            return;
        }
    }
    for (i = 0; i < c->class_count; ++i) {
        if (!is_interface(&c->classes[i]) && !c->classes[i].external && !rd_class3(c, &c->classes[i])) {
            return;
        }
    }
    /* typedefs */
    if (!rd_count(c, &count)) {
        return;
    }
    PUTF(c, "\n; typedefs: %u\n", (unsigned)count);
    for (i = 0; i < count; ++i) {
        as_class cl;
        uint32_t token;
        if (!rd_decl1(c, 2, &cl)) {
            return;
        }
        if (!cl.external) {
            if (!rd_uint(c, &token)) {
                return;
            }
            if (c->output) {
                xx_buf_append_str(c->out, "    ; for ");
                put_token(c->out, token);
                xx_buf_append_char(c->out, '\n');
            }
        }
    }
    /* global variables */
    if (!rd_count(c, &count)) {
        return;
    }
    PUTF(c, "\n; global variables: %u\n", (unsigned)count);
    for (i = 0; i < count; ++i) {
        xx_buf_t name, ns, type;
        int r;
        xx_buf_init(&name);
        xx_buf_init(&ns);
        xx_buf_init(&type);
        r = rd_name(c, &name) && rd_name(c, &ns) && rd_datatype(c, &type);
        if (r && c->output) {
            xx_buf_appendf(c->out, "global %s %s%s%.*s\n", type.data ? type.data : "", ns.size ? ns.data : "", ns.size ? "::" : "", (int)name.size,
                           name.data ? name.data : "");
        }
        xx_buf_free(&name);
        xx_buf_free(&ns);
        xx_buf_free(&type);
        if (!r || !rd_function(c, "initialiser")) {
            return;
        }
    }
    /* script functions */
    if (!rd_count(c, &count)) {
        return;
    }
    PUTF(c, "\n; script functions: %u\n", (unsigned)count);
    for (i = 0; i < count; ++i) {
        if (!rd_function(c, "global function")) {
            return;
        }
    }
    if (!rd_count(c, &count)) {
        return;
    }
    PUTF(c, "\n; global functions: %u\n", (unsigned)count);
    for (i = 0; i < count; ++i) {
        if (!rd_function(c, "global function")) {
            return;
        }
    }
    /* imported functions */
    if (!rd_count(c, &count)) {
        return;
    }
    PUTF(c, "\n; imported functions: %u\n", (unsigned)count);
    for (i = 0; i < count; ++i) {
        size_t before = c->funcs.n, off, len;
        xx_buf_t text;
        if (!rd_function(c, "import") || !rd_string(c, &off, &len)) {
            return;
        }
        xx_buf_init(&text);
        xx_buf_append_str(&text, c->funcs.n > before ? pool_str(c, c->funcs.v[before]) : "?");
        xx_buf_append_str(&text, " from ");
        put_escaped(&text, pool_str(c, off), len, 256);
        if (!xx_buf_ok(&text)) {
            fail(c, XXBYTE_STATUS_OUT_OF_MEMORY);
        } else if (vec_push(c, &c->binds, pool_add(c, text.data, text.size))) {
            PUTF(c, "    ; import %u: %s\n", (unsigned)i, text.data);
        }
        xx_buf_free(&text);
        if (!ok(c)) {
            return;
        }
    }
    /* the tables */
    if (!rd_count(c, &count)) {
        return;
    }
    for (i = 0; i < count; ++i) {
        xx_buf_t t;
        xx_buf_init(&t);
        if (rd_typeinfo(c, &t)) {
            vec_push(c, &c->used_types, pool_add(c, t.data ? t.data : "", t.size));
        }
        xx_buf_free(&t);
        if (!ok(c)) {
            return;
        }
    }
    print_table(c, "used types", &c->used_types, NULL);
    if (!rd_count(c, &count)) {
        return;
    }
    for (i = 0; i < count; ++i) {
        xx_buf_t t;
        xx_buf_init(&t);
        if (rd_datatype(c, &t)) {
            vec_push(c, &c->used_typeids, pool_add(c, t.data ? t.data : "", t.size));
        }
        xx_buf_free(&t);
        if (!ok(c)) {
            return;
        }
    }
    print_table(c, "used type ids", &c->used_typeids, NULL);
    if (!rd_count(c, &count)) {
        return;
    }
    for (i = 0; i < count; ++i) {
        if (!rd_table_signature(c, &c->used_funcs)) {
            return;
        }
    }
    print_table(c, "used functions", &c->used_funcs, NULL);
    if (!rd_count(c, &count)) {
        return;
    }
    for (i = 0; i < count; ++i) {
        xx_buf_t name, ns, type, t;
        uint32_t module;
        int r;
        xx_buf_init(&name);
        xx_buf_init(&ns);
        xx_buf_init(&type);
        xx_buf_init(&t);
        r = rd_name(c, &name) && rd_name(c, &ns) && rd_datatype(c, &type) && rd_u8(c, &module);
        if (r) {
            xx_buf_appendf(&t, "%s %s%s%.*s (%s)", type.data ? type.data : "", ns.size ? ns.data : "", ns.size ? "::" : "", (int)name.size,
                           name.data ? name.data : "", module ? "module" : "application");
            r = xx_buf_ok(&t) ? vec_push(c, &c->used_globals, pool_add(c, t.data, t.size)) : fail(c, XXBYTE_STATUS_OUT_OF_MEMORY);
        }
        xx_buf_free(&name);
        xx_buf_free(&ns);
        xx_buf_free(&type);
        xx_buf_free(&t);
        if (!r) {
            return;
        }
    }
    print_table(c, "used global properties", &c->used_globals, NULL);
    if (!rd_count(c, &count)) {
        return;
    }
    for (i = 0; i < count; ++i) {
        size_t off, len;
        if (!rd_string(c, &off, &len) || !vec_push(c, &c->used_strings, off) || !vec_push(c, &c->used_string_len, len)) {
            return;
        }
    }
    print_table(c, "string constants", &c->used_strings, &c->used_string_len);
    if (!rd_count(c, &count)) {
        return;
    }
    for (i = 0; i < count; ++i) {
        xx_buf_t t;
        int r;
        xx_buf_init(&t);
        r = rd_typeinfo(c, &t);
        if (r) {
            xx_buf_append_str(&t, "::");
            r = rd_name(c, &t);
        }
        if (r) {
            r = xx_buf_ok(&t) ? vec_push(c, &c->used_props, pool_add(c, t.data, t.size)) : fail(c, XXBYTE_STATUS_OUT_OF_MEMORY);
        }
        xx_buf_free(&t);
        if (!r) {
            return;
        }
    }
    print_table(c, "used object properties", &c->used_props, NULL);
    if (c->at < c->n) {
        PUTF(c, "\n; %llu bytes after the end of the stream\n", (unsigned long long)(c->n - c->at));
    }
    PUTF(c, "\n; %u script functions with bytecode\n", (unsigned)c->script_functions);
}

static void ctx_free(as_ctx *c)
{
    xx_buf_free(&c->pool);
    vec_free(&c->strings);
    vec_free(&c->string_len);
    vec_free(&c->dtypes);
    vec_free(&c->funcs);
    vec_free(&c->externals);
    vec_free(&c->used_types);
    vec_free(&c->used_typeids);
    vec_free(&c->used_funcs);
    vec_free(&c->used_globals);
    vec_free(&c->used_strings);
    vec_free(&c->used_string_len);
    vec_free(&c->used_props);
    vec_free(&c->binds);
    xx_mem_free(c->classes);
    c->classes = NULL;
}

xxbyte_status xxbyte_as_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    as_ctx first, second;
    xxbyte_status st;

    if (mode != XXBYTE_MODE_AUTO && !XXBYTE_AS_IS_STREAM(mode)) {
        return XXBYTE_STATUS_UNSUPPORTED_MODE;
    }
    if (size == 0) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    memset(&first, 0, sizeof(first));
    first.d = data;
    first.n = size;
    first.out = out;
    first.lflags = listing_flags;
    xx_buf_init(&first.pool);
    parse(&first, mode);

    memset(&second, 0, sizeof(second));
    second.d = data;
    second.n = size;
    second.out = out;
    second.lflags = listing_flags;
    second.output = 1;
    second.tables = &first;
    xx_buf_init(&second.pool);
    parse(&second, mode);
    st = second.st;
    if (st == XXBYTE_STATUS_OK && first.st != XXBYTE_STATUS_OK) {
        st = first.st;
    }
    if (st != XXBYTE_STATUS_OK && st != XXBYTE_STATUS_OUT_OF_MEMORY) {
        xx_buf_appendf(out, "\n; the stream does not read at offset 0x%llX: %s\n", (unsigned long long)second.at, xxbyte_status_string(st));
    }
    if (st == XXBYTE_STATUS_TRUNCATED) {
        st = XXBYTE_STATUS_TRUNCATED;
    } else if (st != XXBYTE_STATUS_OK && st != XXBYTE_STATUS_OUT_OF_MEMORY) {
        st = XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    ctx_free(&first);
    ctx_free(&second);
    return st;
}

#endif
