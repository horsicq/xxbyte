/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Java Card CAP files (JCVMS Classic Edition 3.1, chapter 6): a JAR of
 * component files or the components concatenated. Lists the header,
 * imports, applets, constant pool and every method of the Descriptor
 * component, with names from the Debug component when present.
 */

#include "xxbyte_javacard_internal.h"

#include <xxfclib/memory/xx_memory.h>

#if XXBYTE_USE_JAVACARD

#define JC_TAGS 14u
#define JC_ENTRY_LIMIT (64u * 1024u * 1024u)
#define JC_MAX_BLOCKS 128u

enum {
    C_HEADER = 1,
    C_DIRECTORY,
    C_APPLET,
    C_IMPORT,
    C_CONSTANT_POOL,
    C_CLASS,
    C_METHOD,
    C_STATIC_FIELD,
    C_REF_LOCATION,
    C_EXPORT,
    C_DESCRIPTOR,
    C_DEBUG,
    C_STATIC_RESOURCES
};

static const char *const component_names[JC_TAGS] = {
    NULL, "Header", "Directory", "Applet", "Import", "ConstantPool", "Class", "Method", "StaticField", "RefLocation", "Export", "Descriptor", "Debug",
    "StaticResources",
};

typedef struct jc_span {
    const uint8_t *p;
    uint32_t n;
} jc_span;

typedef struct jc_dbg_class {
    uint16_t name, location;
} jc_dbg_class;

typedef struct jc_dbg_method {
    uint32_t cls; /* index into classes */
    uint16_t name, desc, flags, location;
    uint8_t block;
} jc_dbg_method;

typedef struct jc_dbg_field {
    uint32_t cls;
    uint16_t name, desc, flags;
    uint32_t contents;
} jc_dbg_field;

typedef struct jc_cap {
    const uint8_t *raw[JC_TAGS]; /* whole component: tag, size, info */
    uint32_t raw_size[JC_TAGS];
    jc_span info[JC_TAGS];
    int present[JC_TAGS];
    int truncated[JC_TAGS];
    int extended;
    /* Method component blocks (compact: one, the whole info) */
    uint32_t block_count;
    jc_span blocks[JC_MAX_BLOCKS];
    /* Debug */
    int has_debug;
    uint32_t string_count;
    uint32_t *string_offset; /* into info[C_DEBUG] */
    uint16_t *string_length;
    uint32_t class_count, method_count, field_count;
    jc_dbg_class *classes;
    jc_dbg_method *methods;
    jc_dbg_field *fields;
    /* Descriptor */
    jc_span types; /* type_descriptor_info */
} jc_cap;

static uint32_t u16(const uint8_t *p)
{
    return xxbyte_u16be(p);
}

static uint32_t u32(const uint8_t *p)
{
    return xxbyte_u32be(p);
}

/* ---- text helpers ---- */

static int put(xx_buf_t *out, const char *s)
{
    return xx_buf_append_str(out, s) ? 1 : 0;
}

static int put_safe(xx_buf_t *out, const uint8_t *s, size_t n)
{
    size_t i;
    for (i = 0; i < n; ++i) {
        unsigned char ch = s[i];
        if (!xx_buf_append_char(out, ch < 0x20u || ch == 0x7Fu ? '?' : (char)ch)) return 0;
    }
    return 1;
}

static int put_hex(xx_buf_t *out, const uint8_t *p, size_t n)
{
    size_t i;
    for (i = 0; i < n; ++i)
        if (!xx_buf_appendf(out, "%02X", (unsigned)p[i])) return 0;
    return 1;
}

/* Java Card API packages by AID (RID A000000062). */
static const struct {
    uint8_t length;
    uint8_t aid[8];
    const char *name;
} known_aids[] = {
    {7, {0xA0, 0x00, 0x00, 0x00, 0x62, 0x00, 0x01}, "java.lang"},
    {7, {0xA0, 0x00, 0x00, 0x00, 0x62, 0x00, 0x02}, "java.io"},
    {7, {0xA0, 0x00, 0x00, 0x00, 0x62, 0x00, 0x03}, "java.rmi"},
    {7, {0xA0, 0x00, 0x00, 0x00, 0x62, 0x01, 0x01}, "javacard.framework"},
    {7, {0xA0, 0x00, 0x00, 0x00, 0x62, 0x01, 0x02}, "javacard.security"},
    {7, {0xA0, 0x00, 0x00, 0x00, 0x62, 0x02, 0x01}, "javacardx.crypto"},
};

static const char *aid_name(const uint8_t *aid, uint32_t length)
{
    size_t i;
    for (i = 0; i < sizeof(known_aids) / sizeof(known_aids[0]); ++i)
        if (known_aids[i].length == length && memcmp(known_aids[i].aid, aid, length) == 0) return known_aids[i].name;
    return NULL;
}

/* ---- debug component ---- */

static int dbg_string(const jc_cap *cap, uint32_t index, const uint8_t **s, uint32_t *n)
{
    if (!cap->has_debug || index >= cap->string_count) return 0;
    *s = cap->info[C_DEBUG].p + cap->string_offset[index];
    *n = cap->string_length[index];
    return 1;
}

/* A debug name with '/' shown as '.'. */
static int put_dbg_name(xx_buf_t *out, const jc_cap *cap, uint32_t index)
{
    const uint8_t *s;
    uint32_t n, i;
    if (!dbg_string(cap, index, &s, &n)) return put(out, "?");
    for (i = 0; i < n; ++i) {
        unsigned char ch = s[i] == '/' ? '.' : s[i];
        if (!xx_buf_append_char(out, ch < 0x20u || ch == 0x7Fu ? '?' : (char)ch)) return 0;
    }
    return 1;
}

static void free_debug(jc_cap *cap)
{
    xx_mem_free(cap->string_offset);
    xx_mem_free(cap->string_length);
    xx_mem_free(cap->classes);
    xx_mem_free(cap->methods);
    xx_mem_free(cap->fields);
    cap->string_offset = NULL;
    cap->string_length = NULL;
    cap->classes = NULL;
    cap->methods = NULL;
    cap->fields = NULL;
    cap->has_debug = 0;
    cap->string_count = cap->class_count = cap->method_count = cap->field_count = 0;
}

static void *grow(void *p, uint32_t *cap, uint32_t need, size_t item)
{
    uint32_t n;
    void *q;
    if (need <= *cap) return p;
    n = *cap ? *cap * 2u : 16u;
    while (n < need) n *= 2u;
    q = xx_mem_realloc(p, (size_t)n * item);
    if (q != NULL) *cap = n;
    return q;
}

/* 1 parsed, 0 malformed, -1 out of memory. */
static int parse_debug(jc_cap *cap)
{
    const uint8_t *p = cap->info[C_DEBUG].p;
    uint32_t n = cap->info[C_DEBUG].n, at = 0, i, k, packages = 1, pk;
    uint32_t ccap = 0, mcap = 0, fcap = 0;

#define NEED(x)                         \
    do {                                \
        if ((uint64_t)at + (x) > n) goto bad; \
    } while (0)
    NEED(2);
    cap->string_count = u16(p);
    at = 2;
    cap->string_offset = (uint32_t *)xx_mem_alloc((cap->string_count ? cap->string_count : 1u) * sizeof(uint32_t));
    cap->string_length = (uint16_t *)xx_mem_alloc((cap->string_count ? cap->string_count : 1u) * sizeof(uint16_t));
    if (cap->string_offset == NULL || cap->string_length == NULL) goto oom;
    for (i = 0; i < cap->string_count; ++i) {
        NEED(2);
        cap->string_length[i] = (uint16_t)u16(p + at);
        at += 2;
        NEED(cap->string_length[i]);
        cap->string_offset[i] = at;
        at += cap->string_length[i];
    }
    if (cap->extended) {
        NEED(1);
        packages = p[at++];
    }
    for (pk = 0; pk < packages; ++pk) {
        uint32_t classes;
        NEED(4);
        classes = u16(p + at + 2);
        at += 4;
        for (i = 0; i < classes; ++i) {
            uint32_t ifaces, nf, nm, ci;
            NEED(15);
            ci = cap->class_count;
            if ((cap->classes = (jc_dbg_class *)grow(cap->classes, &ccap, ci + 1u, sizeof(jc_dbg_class))) == NULL) goto oom;
            cap->classes[ci].name = (uint16_t)u16(p + at);
            cap->classes[ci].location = (uint16_t)u16(p + at + 4);
            ifaces = p[at + 10];
            nf = u16(p + at + 11);
            nm = u16(p + at + 13);
            at += 15;
            cap->class_count = ci + 1u;
            NEED(ifaces * 2u);
            at += ifaces * 2u;
            for (k = 0; k < nf; ++k) {
                jc_dbg_field *f;
                NEED(10);
                if ((cap->fields = (jc_dbg_field *)grow(cap->fields, &fcap, cap->field_count + 1u, sizeof(jc_dbg_field))) == NULL) goto oom;
                f = &cap->fields[cap->field_count++];
                f->cls = ci;
                f->name = (uint16_t)u16(p + at);
                f->desc = (uint16_t)u16(p + at + 2);
                f->flags = (uint16_t)u16(p + at + 4);
                f->contents = u32(p + at + 6);
                at += 10;
            }
            for (k = 0; k < nm; ++k) {
                jc_dbg_method *m;
                uint32_t vars, lines, x = cap->extended ? 1u : 0u;
                NEED(15u + x);
                if ((cap->methods = (jc_dbg_method *)grow(cap->methods, &mcap, cap->method_count + 1u, sizeof(jc_dbg_method))) == NULL) goto oom;
                m = &cap->methods[cap->method_count++];
                m->cls = ci;
                m->name = (uint16_t)u16(p + at);
                m->desc = (uint16_t)u16(p + at + 2);
                m->flags = (uint16_t)u16(p + at + 4);
                m->block = x ? p[at + 6] : 0;
                m->location = (uint16_t)u16(p + at + 6 + x);
                vars = u16(p + at + 11 + x);
                lines = u16(p + at + 13 + x);
                at += 15u + x;
                NEED(vars * 9u + lines * 6u);
                at += vars * 9u + lines * 6u;
            }
        }
    }
#undef NEED
    for (i = 0; i < cap->class_count; ++i)
        if (cap->classes[i].name >= cap->string_count) goto bad;
    for (i = 0; i < cap->method_count; ++i)
        if (cap->methods[i].name >= cap->string_count || cap->methods[i].desc >= cap->string_count) goto bad;
    for (i = 0; i < cap->field_count; ++i)
        if (cap->fields[i].name >= cap->string_count || cap->fields[i].desc >= cap->string_count) goto bad;
    cap->has_debug = 1;
    return 1;
bad:
    free_debug(cap);
    return 0;
oom:
    free_debug(cap);
    return -1;
}

static const jc_dbg_class *debug_class(const jc_cap *cap, uint32_t location)
{
    uint32_t i;
    for (i = 0; i < cap->class_count; ++i)
        if (cap->classes[i].location == location) return &cap->classes[i];
    return NULL;
}

static const jc_dbg_method *debug_method(const jc_cap *cap, uint32_t block, uint32_t location)
{
    uint32_t i;
    for (i = 0; i < cap->method_count; ++i)
        if (cap->methods[i].block == block && cap->methods[i].location == location && (cap->methods[i].flags & 0x0400u) == 0) return &cap->methods[i];
    return NULL;
}

/* ---- references and types ---- */

static const uint8_t *import_entry(const jc_cap *cap, uint32_t token, uint32_t *aid_length)
{
    const uint8_t *p = cap->info[C_IMPORT].p;
    uint32_t n = cap->info[C_IMPORT].n, at = 1, i;
    if (!cap->present[C_IMPORT] || n < 1 || token >= p[0]) return NULL;
    for (i = 0;; ++i) {
        if (at + 3u > n || at + 3u + p[at + 2] > n) return NULL;
        if (i == token) {
            *aid_length = p[at + 2];
            return p + at + 3;
        }
        at += 3u + p[at + 2];
    }
}

static int put_package(xx_buf_t *out, const jc_cap *cap, uint32_t token)
{
    uint32_t length = 0;
    const uint8_t *aid = import_entry(cap, token, &length);
    const char *name = aid != NULL ? aid_name(aid, length) : NULL;
    if (name != NULL) return put(out, name);
    return xx_buf_appendf(out, "pkg%u", (unsigned)token) ? 1 : 0;
}

static int put_class_ref(xx_buf_t *out, const jc_cap *cap, uint32_t ref)
{
    if (ref & 0x8000u) return put_package(out, cap, (ref >> 8) & 0x7Fu) && xx_buf_appendf(out, ".class%u", (unsigned)(ref & 0xFFu));
    {
        const jc_dbg_class *c = cap->has_debug ? debug_class(cap, ref) : NULL;
        if (c != NULL) return put_dbg_name(out, cap, c->name);
    }
    return xx_buf_appendf(out, "class@0x%04X", (unsigned)ref) ? 1 : 0;
}

static int put_type_nibbles(xx_buf_t *out, const jc_cap *cap, const uint8_t *t, uint32_t count, uint32_t *i)
{
    static const char *const prim = "??ZBSI";
    uint32_t v = (t[*i / 2u] >> ((*i & 1u) ? 0 : 4)) & 0xFu;
    ++*i;
    if (v == 1) return put(out, "V");
    if (v >= 2 && v <= 5) return xx_buf_append_char(out, prim[v]) ? 1 : 0;
    if (v >= 0xA && v <= 0xD) return xx_buf_append_char(out, '[') && xx_buf_append_char(out, prim[v - 8u]);
    if (v == 6 || v == 0xE) {
        uint32_t ref = 0, k;
        if (*i + 4u > count) return put(out, "?");
        for (k = 0; k < 4; ++k, ++*i) ref = ref << 4 | ((t[*i / 2u] >> ((*i & 1u) ? 0 : 4)) & 0xFu);
        return put(out, v == 6 ? "L" : "[L") && put_class_ref(out, cap, ref) && put(out, ";");
    }
    return put(out, "?");
}

/* The type_descriptor at offset into type_descriptor_info: a field type, or
 * with method nonzero a signature (the last type is the return type). */
static int put_type(xx_buf_t *out, const jc_cap *cap, uint32_t offset, int method)
{
    const uint8_t *p = cap->types.p;
    uint32_t count, i = 0, last = 0;
    if (p == NULL || offset >= cap->types.n) return put(out, "?");
    count = p[offset];
    if (count == 0 || offset + 1u + (count + 1u) / 2u > cap->types.n) return put(out, "?");
    p += offset + 1u;
    if (!method) return put_type_nibbles(out, cap, p, count, &i);
    /* find where the return type starts */
    while (i < count) {
        uint32_t v = (p[i / 2u] >> ((i & 1u) ? 0 : 4)) & 0xFu;
        last = i;
        i += (v == 6 || v == 0xE) ? 5u : 1u;
    }
    i = 0;
    if (!put(out, "(")) return 0;
    while (i < last)
        if (!put_type_nibbles(out, cap, p, count, &i)) return 0;
    return put(out, ")") && put_type_nibbles(out, cap, p, count, &i);
}

/* The Descriptor's method with the given class_ref and token, as a debug
 * name. */
static const jc_dbg_method *virtual_method(const jc_cap *cap, uint32_t class_ref, uint32_t token);
static const jc_dbg_field *instance_field(const jc_cap *cap, uint32_t class_ref, uint32_t token)
{
    const jc_dbg_class *c = debug_class(cap, class_ref);
    uint32_t i;
    if (c == NULL) return NULL;
    for (i = 0; i < cap->field_count; ++i) {
        const jc_dbg_field *f = &cap->fields[i];
        if (&cap->classes[f->cls] == c && (f->flags & 0x0008u) == 0 && (f->contents & 0xFFu) == token) return f;
    }
    return NULL;
}

static const jc_dbg_field *static_field(const jc_cap *cap, uint32_t offset)
{
    uint32_t i;
    for (i = 0; i < cap->field_count; ++i) {
        const jc_dbg_field *f = &cap->fields[i];
        if ((f->flags & 0x0008u) && !((f->flags & 0x0010u) && f->desc < cap->string_count &&
                                       cap->string_length[f->desc] == 1) && (f->contents & 0xFFFFu) == offset)
            return f;
    }
    return NULL;
}

static int put_member(xx_buf_t *out, const jc_cap *cap, uint32_t cls, uint32_t name)
{
    return put_dbg_name(out, cap, cap->classes[cls].name) && put(out, ".") && put_dbg_name(out, cap, name);
}

static int put_cp_entry(xx_buf_t *out, const jc_cap *cap, uint32_t index)
{
    static const char *const tags[7] = {NULL, "Classref", "InstanceFieldref", "VirtualMethodref", "SuperMethodref", "StaticFieldref", "StaticMethodref"};
    const uint8_t *p = cap->info[C_CONSTANT_POOL].p;
    uint32_t tag, ref, b1;
    int ok = 1;

    if (!cap->present[C_CONSTANT_POOL] || cap->info[C_CONSTANT_POOL].n < 2 || index >= u16(p) ||
        2u + ((uint64_t)index + 1u) * 4u > cap->info[C_CONSTANT_POOL].n)
        return put(out, "?");
    p += 2u + index * 4u;
    tag = p[0];
    if (tag < 1 || tag > 6) return xx_buf_appendf(out, "tag %u?", (unsigned)tag) ? 1 : 0;
    if (!put(out, tags[tag]) || !put(out, " ")) return 0;
    ref = u16(p + 1);
    b1 = p[1];
    switch (tag) {
        case 1: return put_class_ref(out, cap, ref);
        case 2:
        case 3:
        case 4: {
            const jc_dbg_field *f = NULL;
            const jc_dbg_method *m = NULL;
            if (!(ref & 0x8000u) && cap->has_debug) {
                if (tag == 2) f = instance_field(cap, ref, p[3]);
                else if (tag == 3) m = virtual_method(cap, ref, p[3]);
            }
            if (f != NULL) ok = put_member(out, cap, f->cls, f->name);
            else if (m != NULL) ok = put_member(out, cap, m->cls, m->name);
            else ok = put_class_ref(out, cap, ref) && xx_buf_appendf(out, tag == 2 ? ".field%u" : ".method%u", (unsigned)p[3]);
            break;
        }
        case 5:
        case 6:
            if (b1 & 0x80u) {
                ok = put_package(out, cap, b1 & 0x7Fu) && xx_buf_appendf(out, ".class%u.%s%u", (unsigned)p[2], tag == 5 ? "field" : "method", (unsigned)p[3]);
            } else {
                uint32_t offset = u16(p + 2);
                const jc_dbg_field *f = tag == 5 && cap->has_debug ? static_field(cap, offset) : NULL;
                const jc_dbg_method *m = tag == 6 && cap->has_debug ? debug_method(cap, b1, offset) : NULL;
                if (f != NULL) ok = put_member(out, cap, f->cls, f->name);
                else if (m != NULL) ok = put_member(out, cap, m->cls, m->name);
                else if (tag == 5) ok = xx_buf_appendf(out, "static@0x%04X", (unsigned)offset) ? 1 : 0;
                else ok = xx_buf_appendf(out, cap->extended ? "method@%u:0x%04X" : "method@0x%04X", cap->extended ? (unsigned)b1 : (unsigned)offset, (unsigned)offset) ? 1 : 0;
            }
            break;
        default: break;
    }
    /* the type from constant_pool_types */
    if (ok && tag != 1 && cap->types.p != NULL && cap->types.n >= 2 && index < u16(cap->types.p) && 2u + (index + 1u) * 2u <= cap->types.n) {
        uint32_t t = u16(cap->types.p + 2u + index * 2u);
        if (t != 0xFFFFu) ok = put(out, " ") && put_type(out, cap, t, tag != 2 && tag != 5);
    }
    return ok;
}

/* ---- descriptor walking ---- */

typedef struct jc_method_desc {
    uint32_t class_ref, class_flags, class_token;
    uint32_t token, flags, block, offset, type, bytecodes, handler_count, handler_index;
} jc_method_desc;

typedef int (*jc_method_fn)(void *user, const jc_method_desc *m, int first_of_class);

/* Calls fn for every method; 1 ok, 0 malformed, -1 out of memory (from fn). */
static int walk_descriptor(const jc_cap *cap, jc_method_fn fn, void *user, uint32_t *types_offset)
{
    const uint8_t *p = cap->info[C_DESCRIPTOR].p;
    uint32_t n = cap->info[C_DESCRIPTOR].n, at = 0, packages = 1, pk, i, k;
    uint32_t msize = cap->extended ? 13u : 12u;

    if (n < 1) return 0;
    if (cap->extended) packages = p[at++];
    for (pk = 0; pk < packages; ++pk) {
        uint32_t classes;
        if (at + 1u > n) return 0;
        classes = p[at++];
        for (i = 0; i < classes; ++i) {
            jc_method_desc m;
            uint32_t ifaces, nf, nm;
            if (at + 9u > n) return 0;
            memset(&m, 0, sizeof(m));
            m.class_token = p[at];
            m.class_flags = p[at + 1];
            m.class_ref = u16(p + at + 2);
            ifaces = p[at + 4];
            nf = u16(p + at + 5);
            nm = u16(p + at + 7);
            at += 9u;
            if ((uint64_t)at + ifaces * 2u + nf * 7u + (uint64_t)nm * msize > n) return 0;
            at += ifaces * 2u + nf * 7u;
            for (k = 0; k < nm; ++k) {
                const uint8_t *q = p + at;
                uint32_t x = cap->extended ? 1u : 0u;
                int r;
                m.token = q[0];
                m.flags = q[1];
                m.block = x ? q[2] : 0;
                m.offset = u16(q + 2 + x);
                m.type = u16(q + 4 + x);
                m.bytecodes = u16(q + 6 + x);
                m.handler_count = u16(q + 8 + x);
                m.handler_index = u16(q + 10 + x);
                at += msize;
                if (fn != NULL && (r = fn(user, &m, k == 0)) <= 0) return r;
            }
            if (nm == 0 && fn != NULL) {
                int r;
                m.token = 0xFFFFFFFFu;
                if ((r = fn(user, &m, 1)) <= 0) return r;
            }
        }
    }
    if (types_offset != NULL) *types_offset = at;
    return 1;
}

typedef struct jc_find_virtual {
    const jc_cap *cap;
    uint32_t class_ref, token;
    const jc_dbg_method *found;
} jc_find_virtual;

static int find_virtual_fn(void *user, const jc_method_desc *m, int first)
{
    jc_find_virtual *f = (jc_find_virtual *)user;
    (void)first;
    if (m->token != 0xFFFFFFFFu && m->class_ref == f->class_ref && m->token == f->token && (m->flags & 0x88u) == 0)
        f->found = debug_method(f->cap, m->block, m->offset);
    return f->found == NULL ? 1 : 0;
}

static const jc_dbg_method *virtual_method(const jc_cap *cap, uint32_t class_ref, uint32_t token)
{
    jc_find_virtual f;
    if (!cap->present[C_DESCRIPTOR]) return NULL;
    f.cap = cap;
    f.class_ref = class_ref;
    f.token = token;
    f.found = NULL;
    walk_descriptor(cap, find_virtual_fn, &f, NULL);
    return f.found;
}

/* ---- method listing ---- */

typedef struct jc_lister {
    const jc_cap *cap;
    uint32_t flags;
    xx_buf_t *out;
    int oom;
} jc_lister;

static int has_constant(const xxbyte_instruction *insn, uint32_t *index)
{
    uint32_t i;
    for (i = 0; i < insn->operand_count; ++i)
        if (insn->operands[i].type == XXBYTE_OPERAND_INDEX && insn->operands[i].kind == XXBYTE_INDEX_CONSTANT) {
            *index = (uint32_t)insn->operands[i].value;
            return !(insn->opcode == 0x94u || insn->opcode == 0x95u) || (insn->operands[0].value != 10 && insn->operands[0].value != 11 &&
                                                                         insn->operands[0].value != 12 && insn->operands[0].value != 13);
        }
    return 0;
}

static void strip_newline(xx_buf_t *out)
{
    if (out->size > 0 && out->data[out->size - 1] == '\n') out->data[--out->size] = '\0';
}

/* Lists code[begin, end) of a block; addresses are block offsets. */
static xxbyte_status list_code(const jc_cap *cap, const jc_span *block, uint32_t begin, uint32_t end, uint32_t flags, xx_buf_t *out)
{
    uint32_t at = begin;
    while (at < end) {
        xxbyte_instruction insn;
        uint32_t n = 1, index = 0;
        int comment = 0;
        xxbyte_status st;
        if (xxbyte_decode(XXBYTE_FAMILY_JAVACARD, XXBYTE_JAVACARD_MODE_DEFAULT, block->p + at, end - at, at, &insn) == XXBYTE_STATUS_OK) {
            n = insn.size;
            comment = has_constant(&insn, &index);
        }
        st = xxbyte_disasm_buf_ex(XXBYTE_FAMILY_JAVACARD, XXBYTE_JAVACARD_MODE_DEFAULT, NULL, block->p + at, n, at, flags, NULL, NULL, out);
        if (st != XXBYTE_STATUS_OK) return st;
        if (comment && cap->present[C_CONSTANT_POOL]) {
            strip_newline(out);
            if (!put(out, "  // ") || !put_cp_entry(out, cap, index) || !put(out, "\n")) return XXBYTE_STATUS_OUT_OF_MEMORY;
        }
        at += n;
    }
    return XXBYTE_STATUS_OK;
}

static int put_flags(xx_buf_t *out, uint32_t flags, int method)
{
    static const struct {
        uint32_t bit;
        const char *name;
    } mf[] = {{0x01, "public"}, {0x02, "private"}, {0x04, "protected"}, {0x08, "static"}, {0x10, "final"}, {0x40, "abstract"}, {0x80, "init"}},
      cf[] = {{0x01, "public"}, {0x10, "final"}, {0x40, "interface"}, {0x80, "abstract"}};
    size_t i, count = method ? sizeof(mf) / sizeof(mf[0]) : sizeof(cf) / sizeof(cf[0]);
    int any = 0;
    for (i = 0; i < count; ++i) {
        uint32_t bit = method ? mf[i].bit : cf[i].bit;
        if (flags & bit) {
            if (!put(out, any ? " " : "") || !put(out, method ? mf[i].name : cf[i].name)) return 0;
            any = 1;
            flags &= ~bit;
        }
    }
    if (flags && !xx_buf_appendf(out, "%s0x%02X", any ? " " : "", (unsigned)flags)) return 0;
    if (!any && !flags) return put(out, "package");
    return 1;
}

static int list_method_fn(void *user, const jc_method_desc *m, int first)
{
    jc_lister *l = (jc_lister *)user;
    const jc_cap *cap = l->cap;
    xx_buf_t *out = l->out;
    const jc_dbg_method *dm;
    const jc_span *block;
    xxbyte_javacard_method_header h;
    uint32_t i, hstart;

    if (first) {
        if (!put(out, "\n// class ") || !put_class_ref(out, cap, m->class_ref) || !xx_buf_appendf(out, " (class@0x%04X, token ", (unsigned)m->class_ref))
            goto oom;
        if (!(m->class_token == 0xFFu ? put(out, "none") : xx_buf_appendf(out, "%u", (unsigned)m->class_token)) || !put(out, ", ") ||
            !put_flags(out, m->class_flags, 0) || !put(out, ")\n"))
            goto oom;
    }
    if (m->token == 0xFFFFFFFFu) return 1;
    dm = cap->has_debug ? debug_method(cap, m->block, m->offset) : NULL;
    if (!put(out, "\n// method "))
        goto oom;
    if (dm != NULL) {
        if (!put_dbg_name(out, cap, dm->name) || !put_dbg_name(out, cap, dm->desc)) goto oom;
    } else {
        if (!(m->token == 0xFFu ? xx_buf_appendf(out, "method@0x%04X", (unsigned)m->offset) : xx_buf_appendf(out, "method%u", (unsigned)m->token)) ||
            !put_type(out, cap, m->type, 1))
            goto oom;
    }
    if (!put(out, " [") || !put_flags(out, m->flags, 1) || !put(out, "]")) goto oom;
    if (m->token != 0xFFu && !xx_buf_appendf(out, " token %u", (unsigned)m->token)) goto oom;
    if ((m->class_flags & 0x40u) != 0) return put(out, "\n") ? 1 : -1; /* interface: no method_info */
    if (cap->extended && !xx_buf_appendf(out, " block %u", (unsigned)m->block)) goto oom;
    if (!xx_buf_appendf(out, " at 0x%04X", (unsigned)m->offset)) goto oom;
    if (m->block >= cap->block_count) return put(out, "\n// (no such method component block)\n") ? 1 : -1;
    block = &cap->blocks[m->block];
    hstart = m->offset;
    if (hstart >= block->n || xxbyte_javacard_parse_method_header(block->p + hstart, block->n - hstart, &h) != XXBYTE_STATUS_OK)
        return put(out, "\n// (method header outside the Method component)\n") ? 1 : -1;
    if (!xx_buf_appendf(out, "\n// max_stack %u, nargs %u, max_locals %u", (unsigned)h.max_stack, (unsigned)h.nargs, (unsigned)h.max_locals)) goto oom;
    if ((h.flags & XXBYTE_JAVACARD_METHOD_ACC_ABSTRACT) && !put(out, ", abstract")) goto oom;
    if ((h.flags & XXBYTE_JAVACARD_METHOD_ACC_EXTENDED) && !put(out, ", extended header")) goto oom;
    if (!xx_buf_appendf(out, ", %u bytes\n", (unsigned)m->bytecodes)) goto oom;
    if ((uint64_t)hstart + h.size + m->bytecodes > block->n) return put(out, "// (bytecodes run past the Method component)\n") ? 1 : -1;
    {
        xxbyte_status st = list_code(cap, block, hstart + h.size, hstart + h.size + m->bytecodes, l->flags, out);
        if (st == XXBYTE_STATUS_OUT_OF_MEMORY) goto oom;
        if (st != XXBYTE_STATUS_OK) return 0;
    }
    if (m->handler_count != 0) {
        uint32_t count = block->n ? block->p[0] : 0;
        for (i = 0; i < m->handler_count; ++i) {
            uint32_t idx = m->handler_index + i;
            const uint8_t *e;
            uint32_t start, length, handler, type;
            if (idx >= count || 1u + (idx + 1u) * 8u > block->n) {
                if (!put(out, "// handler outside the exception table\n")) goto oom;
                break;
            }
            e = block->p + 1u + idx * 8u;
            start = u16(e);
            length = u16(e + 2) & 0x7FFFu;
            handler = u16(e + 4);
            type = u16(e + 6);
            if (!xx_buf_appendf(out, "// handler %u: 0x%04X-0x%04X -> 0x%04X ", (unsigned)idx, (unsigned)start, (unsigned)(start + length), (unsigned)handler))
                goto oom;
            if (type == 0 ? !put(out, "finally") : (!xx_buf_appendf(out, "catch #%u (", (unsigned)type) || !put_cp_entry(out, cap, type) || !put(out, ")"))) goto oom;
            if ((e[2] & 0x80u) && !put(out, " stop")) goto oom;
            if (!put(out, "\n")) goto oom;
        }
    }
    return 1;
oom:
    l->oom = 1;
    return -1;
}

/* ---- components ---- */

/* Splits the Method component into blocks. 1 ok, 0 malformed. */
static int split_blocks(jc_cap *cap)
{
    const jc_span *m = &cap->info[C_METHOD];
    uint32_t i;
    cap->block_count = 0;
    if (!cap->present[C_METHOD]) return 1;
    if (!cap->extended) {
        cap->blocks[0] = *m;
        cap->block_count = 1;
        return 1;
    }
    if (m->n < 1 || m->p[0] > 127u || 1u + m->p[0] * 4u > m->n) return 0;
    for (i = 0; i < m->p[0]; ++i) {
        uint32_t start = u32(m->p + 1 + i * 4u), end = i + 1u < m->p[0] ? u32(m->p + 1 + (i + 1u) * 4u) : m->n;
        if (start > m->n || end > m->n || end < start) return 0;
        cap->blocks[i].p = m->p + start;
        cap->blocks[i].n = end - start;
    }
    cap->block_count = m->p[0];
    return 1;
}

static int long_size(const jc_cap *cap, uint32_t tag)
{
    return cap->extended && (tag == C_METHOD || tag == C_REF_LOCATION || tag == C_DESCRIPTOR || tag == C_DEBUG || tag >= 128u);
}

/* The info span of a whole component file; 0 when the header is short. */
static int component_info(jc_cap *cap, uint32_t tag, const uint8_t *p, uint32_t n)
{
    uint32_t hdr = long_size(cap, tag) ? 5u : 3u, size;
    if (n < hdr) return 0;
    size = hdr == 5u ? u32(p + 1) : u16(p + 1);
    if (hdr == 3u && tag == C_DEBUG && size == 0xFFFFu) size = n - hdr; /* compact Debug of 64 KiB or more */
    cap->truncated[tag] = size > n - hdr;
    cap->info[tag].p = p + hdr;
    cap->info[tag].n = size > n - hdr ? n - hdr : size;
    return 1;
}

static int list_header(const jc_cap *cap, xx_buf_t *out)
{
    const uint8_t *p = cap->info[C_HEADER].p;
    uint32_t n = cap->info[C_HEADER].n, at, i, count = 1;
    if (n < 7 || u32(p) != 0xDECAFFEDu) return put(out, "// Header component: bad magic\n");
    if (!xx_buf_appendf(out, "// CAP format %u.%u, %s, flags 0x%02X", (unsigned)p[5], (unsigned)p[4], cap->extended ? "extended" : "compact", (unsigned)p[6]))
        return 0;
    if (p[6] & 0x0Fu) {
        static const char *const names[4] = {"int", "export", "applet", "extended"};
        int any = 0;
        if (!put(out, " (")) return 0;
        for (i = 0; i < 4; ++i)
            if (p[6] & (1u << i)) {
                if (!put(out, any ? " " : "") || !put(out, names[i])) return 0;
                any = 1;
            }
        if (!put(out, ")")) return 0;
    }
    if (!put(out, "\n")) return 0;
    at = 7;
    if (cap->extended) {
        if (at + 3u > n || at + 3u + p[at + 2] + 1u > n) return put(out, "// Header component truncated\n");
        if (!xx_buf_appendf(out, "// CAP version %u.%u, AID ", (unsigned)p[at + 1], (unsigned)p[at]) || !put_hex(out, p + at + 3, p[at + 2]) || !put(out, "\n"))
            return 0;
        at += 3u + p[at + 2];
        count = p[at++];
    }
    for (i = 0; i < count; ++i) {
        if (at + 3u > n || at + 3u + p[at + 2] > n) return put(out, "// Header component truncated\n");
        if (!put(out, "// package ") || !put_hex(out, p + at + 3, p[at + 2]) || !xx_buf_appendf(out, " version %u.%u\n", (unsigned)p[at + 1], (unsigned)p[at]))
            return 0;
        at += 3u + p[at + 2];
    }
    /* package names (format 2.2 and later) */
    for (i = 0; i < count && at < n; ++i) {
        uint32_t len = p[at];
        if (at + 1u + len > n) break;
        if (len != 0 && (!put(out, "// package name ") || !put_safe(out, p + at + 1, len) || !put(out, "\n"))) return 0;
        at += 1u + len;
    }
    return 1;
}

static int list_imports(const jc_cap *cap, xx_buf_t *out)
{
    const uint8_t *p = cap->info[C_IMPORT].p;
    uint32_t n = cap->info[C_IMPORT].n, i, count, at = 1;
    if (n < 1) return 1;
    count = p[0];
    for (i = 0; i < count; ++i) {
        const char *name;
        if (at + 3u > n || at + 3u + p[at + 2] > n) return put(out, "// Import component truncated\n");
        name = aid_name(p + at + 3, p[at + 2]);
        if (!xx_buf_appendf(out, "// import %u: ", (unsigned)i) || !put_hex(out, p + at + 3, p[at + 2]) ||
            !xx_buf_appendf(out, " version %u.%u%s%s\n", (unsigned)p[at + 1], (unsigned)p[at], name ? " " : "", name ? name : ""))
            return 0;
        at += 3u + p[at + 2];
    }
    return 1;
}

static int list_applets(const jc_cap *cap, xx_buf_t *out)
{
    const uint8_t *p = cap->info[C_APPLET].p;
    uint32_t n = cap->info[C_APPLET].n, i, count, at = 1, x = cap->extended ? 1u : 0u;
    if (n < 1) return 1;
    count = p[0];
    for (i = 0; i < count; ++i) {
        uint32_t len, block, offset;
        const jc_dbg_method *m;
        if (at + 1u > n || at + 1u + p[at] + 2u + x > n) return put(out, "// Applet component truncated\n");
        len = p[at];
        block = x ? p[at + 1 + len] : 0;
        offset = u16(p + at + 1 + len + x);
        if (!put(out, "// applet ") || !put_hex(out, p + at + 1, len)) return 0;
        if (x && !xx_buf_appendf(out, " install block %u", (unsigned)block)) return 0;
        if (!xx_buf_appendf(out, " install at 0x%04X", (unsigned)offset)) return 0;
        m = cap->has_debug ? debug_method(cap, block, offset) : NULL;
        if (m != NULL && (!put(out, " (") || !put_member(out, cap, m->cls, m->name) || !put(out, ")"))) return 0;
        if (!put(out, "\n")) return 0;
        at += 1u + len + 2u + x;
    }
    return 1;
}

static int list_constant_pool(const jc_cap *cap, xx_buf_t *out)
{
    uint32_t i, count;
    if (cap->info[C_CONSTANT_POOL].n < 2) return 1;
    count = u16(cap->info[C_CONSTANT_POOL].p);
    if (!xx_buf_appendf(out, "// constant pool, %u entries\n", (unsigned)count)) return 0;
    for (i = 0; i < count; ++i) {
        if (2u + (i + 1u) * 4u > cap->info[C_CONSTANT_POOL].n) return put(out, "// constant pool truncated\n");
        if (!xx_buf_appendf(out, "//   #%u ", (unsigned)i) || !put_cp_entry(out, cap, i) || !put(out, "\n")) return 0;
    }
    return 1;
}

static xxbyte_status list_cap(jc_cap *cap, uint32_t flags, xx_buf_t *out)
{
    uint32_t t, i;
    int r;
    xxbyte_status st = XXBYTE_STATUS_OK;

    if (cap->present[C_DEBUG] && (r = parse_debug(cap)) <= 0) {
        if (r < 0) return XXBYTE_STATUS_OUT_OF_MEMORY;
        if (!put(out, "// Debug component not readable: names unavailable\n")) return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    if (cap->present[C_HEADER] && !list_header(cap, out)) goto oom;
    if (!put(out, "// components:")) goto oom;
    for (t = 1; t < JC_TAGS; ++t)
        if (cap->present[t] && !xx_buf_appendf(out, " %s %u%s", component_names[t], (unsigned)cap->info[t].n, cap->truncated[t] ? " (truncated)" : "")) goto oom;
    if (!put(out, "\n")) goto oom;
    if (cap->present[C_IMPORT] && !list_imports(cap, out)) goto oom;
    if (cap->present[C_DESCRIPTOR]) {
        uint32_t types = 0;
        if (walk_descriptor(cap, NULL, NULL, &types) == 1) {
            cap->types.p = cap->info[C_DESCRIPTOR].p + types;
            cap->types.n = cap->info[C_DESCRIPTOR].n - types;
        }
    }
    if (cap->present[C_APPLET] && !list_applets(cap, out)) goto oom;
    if (cap->present[C_CONSTANT_POOL] && !list_constant_pool(cap, out)) goto oom;
    if (!split_blocks(cap)) return put(out, "// Method component: bad block table\n") ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
    if (cap->present[C_METHOD] && cap->present[C_DESCRIPTOR]) {
        jc_lister l;
        l.cap = cap;
        l.flags = flags;
        l.out = out;
        l.oom = 0;
        r = walk_descriptor(cap, list_method_fn, &l, NULL);
        if (l.oom) goto oom;
        if (r == 0 && !put(out, "// Descriptor component truncated\n")) goto oom;
    } else if (cap->present[C_METHOD]) {
        if (!put(out, "// no Descriptor component: method boundaries are unknown, linear sweep of each block\n")) goto oom;
        for (i = 0; i < cap->block_count; ++i) {
            const jc_span *b = &cap->blocks[i];
            uint32_t start;
            if (b->n == 0) continue;
            start = 1u + b->p[0] * 8u;
            if (start > b->n) start = b->n;
            if (!xx_buf_appendf(out, "\n// block %u: %u exception handlers, methods at 0x%04X\n", (unsigned)i, (unsigned)b->p[0], (unsigned)start)) goto oom;
            st = list_code(cap, b, start, b->n, flags, out);
            if (st != XXBYTE_STATUS_OK) return st;
        }
    }
    return XXBYTE_STATUS_OK;
oom:
    return XXBYTE_STATUS_OUT_OF_MEMORY;
}

/* ---- raw components ---- */

static xxbyte_status list_raw(const uint8_t *data, size_t size, uint32_t flags, xx_buf_t *out)
{
    jc_cap cap;
    size_t at = 0;
    xxbyte_status st;
    int any = 0;

    memset(&cap, 0, sizeof(cap));
    if (size >= 10 && data[0] == C_HEADER && u32(data + 3) == 0xDECAFFEDu) cap.extended = (data[9] & 0x08u) != 0;
    while (at + 3u <= size) {
        uint32_t tag = data[at], hdr, sz;
        if (tag == 0) break;
        hdr = long_size(&cap, tag) ? 5u : 3u;
        if (at + hdr > size) break;
        sz = hdr == 5u ? u32(data + at + 1) : u16(data + at + 1);
        if (hdr == 3u && tag == C_DEBUG && sz == 0xFFFFu) sz = (uint32_t)(size - at - hdr);
        if (tag < JC_TAGS) {
            if (cap.present[tag]) break;
            cap.present[tag] = 1;
            if (!component_info(&cap, tag, data + at, (uint32_t)(size - at > UINT32_MAX ? UINT32_MAX : size - at))) break;
        }
        any = 1;
        if ((uint64_t)at + hdr + sz > size) break;
        at += hdr + sz;
    }
    if (!any || (!cap.present[C_HEADER] && !cap.present[C_METHOD])) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    st = list_cap(&cap, flags, out);
    free_debug(&cap);
    return st;
}

/* ---- ZIP ---- */

#define ZIP_LOCAL 0x04034B50u
#define ZIP_CENTRAL 0x02014B50u
#define ZIP_END 0x06054B50u

static uint32_t crc32_of(const uint8_t *p, size_t n)
{
    uint32_t crc = 0xFFFFFFFFu;
    size_t i;
    int k;
    for (i = 0; i < n; ++i) {
        crc ^= p[i];
        for (k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static int find_end(const uint8_t *data, size_t size, size_t *end)
{
    size_t pos, lowest;
    if (size < 22) return 0;
    lowest = size - 22 > 65535u ? size - 22 - 65535u : 0;
    for (pos = size - 22;; --pos) {
        if (xxbyte_u32le(data + pos) == ZIP_END && pos + 22u + xxbyte_u16le(data + pos + 20) <= size) {
            *end = pos;
            return 1;
        }
        if (pos == lowest) return 0;
    }
}

static int ieq_n(const char *a, const char *b, size_t n)
{
    size_t i;
    for (i = 0; i < n; ++i) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
        if (x != y) return 0;
    }
    return 1;
}

/* The component tag of an entry name ".../javacard/<Name>.cap[x]", and the
 * length of its directory prefix (up to and including "javacard/"). */
static uint32_t entry_tag(const char *name, size_t length, size_t *prefix)
{
    size_t slash = length, base, ext;
    uint32_t t;
    while (slash > 0 && name[slash - 1] != '/') --slash;
    if (slash < 9 || !ieq_n(name + slash - 9, "javacard/", 9) || (slash > 9 && name[slash - 10] != '/')) return 0;
    base = slash;
    if (length - base > 5 && ieq_n(name + length - 5, ".capx", 5)) ext = 5;
    else if (length - base > 4 && ieq_n(name + length - 4, ".cap", 4)) ext = 4;
    else return 0;
    for (t = 1; t < JC_TAGS; ++t) {
        size_t cn = strlen(component_names[t]);
        if (cn == length - base - ext && ieq_n(name + base, component_names[t], cn)) {
            *prefix = slash;
            return t;
        }
    }
    return 0;
}

typedef struct jc_zip_entry {
    const uint8_t *cd;
    uint32_t tag;
    size_t prefix;
    int done;
} jc_zip_entry;

/* The content of one entry: *buffer is set when it was inflated. */
static const char *entry_content(const uint8_t *data, size_t size, size_t base, const uint8_t *cd, const uint8_t **content, uint32_t *length, uint8_t **buffer,
                                 xxbyte_status *fatal)
{
    uint16_t flags = xxbyte_u16le(cd + 8), method = xxbyte_u16le(cd + 10);
    uint32_t crc = xxbyte_u32le(cd + 16), csize = xxbyte_u32le(cd + 20), usize = xxbyte_u32le(cd + 24), local = xxbyte_u32le(cd + 42);
    uint64_t start;
    *buffer = NULL;
    if (flags & 1u) return "encrypted";
    if (csize == 0xFFFFFFFFu || usize == 0xFFFFFFFFu || local == 0xFFFFFFFFu) return "ZIP64";
    if (method != 0 && method != 8) return "compression method";
    if (usize > JC_ENTRY_LIMIT) return "larger than 64 MiB";
    if (method == 0 && csize != usize) return "bad stored size";
    start = (uint64_t)base + local;
    if (start + 30u > size || xxbyte_u32le(data + start) != ZIP_LOCAL) return "bad local header";
    start += 30u + (uint64_t)xxbyte_u16le(data + start + 26) + xxbyte_u16le(data + start + 28);
    if (start + csize > size) return "truncated";
    if (method == 0) {
        *content = data + start;
    } else {
        size_t got = 0;
        xxbyte_status st;
        *buffer = (uint8_t *)xx_mem_alloc(usize ? usize : 1u);
        if (*buffer == NULL) {
            *fatal = XXBYTE_STATUS_OUT_OF_MEMORY;
            return "out of memory";
        }
        st = xxbyte_inflate(data + start, csize, 0, *buffer, usize, &got, NULL);
        if (st == XXBYTE_STATUS_OUT_OF_MEMORY || (st == XXBYTE_STATUS_OK && got != usize)) return "bad size";
        if (st != XXBYTE_STATUS_OK) return "bad deflate data";
        *content = *buffer;
    }
    if (crc32_of(*content, usize) != crc) return "bad CRC-32";
    *length = usize;
    return NULL;
}

static xxbyte_status list_zip(const uint8_t *data, size_t size, size_t end, uint32_t flags, xx_buf_t *out)
{
    uint32_t entries = xxbyte_u16le(data + end + 10), cd_size = xxbyte_u32le(data + end + 12), cd_offset = xxbyte_u32le(data + end + 16);
    size_t base, pos, i, j, count = 0;
    jc_zip_entry *list;
    xxbyte_status st = XXBYTE_STATUS_OK;
    int listed = 0;

    if ((uint64_t)cd_offset + cd_size > end) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    base = end - cd_size - cd_offset; /* bytes prepended to the archive */
    list = (jc_zip_entry *)xx_mem_alloc((entries ? entries : 1u) * sizeof(jc_zip_entry));
    if (list == NULL) return XXBYTE_STATUS_OUT_OF_MEMORY;
    pos = base + cd_offset;
    for (i = 0; i < entries; ++i) {
        uint32_t nl;
        size_t prefix = 0;
        uint32_t tag;
        if (pos + 46u > end || xxbyte_u32le(data + pos) != ZIP_CENTRAL) break;
        nl = xxbyte_u16le(data + pos + 28);
        if (pos + 46u + nl > end) break;
        tag = entry_tag((const char *)data + pos + 46, nl, &prefix);
        if (tag != 0) {
            list[count].cd = data + pos;
            list[count].tag = tag;
            list[count].prefix = prefix;
            list[count].done = 0;
            ++count;
        }
        pos += 46u + nl + xxbyte_u16le(data + pos + 30) + xxbyte_u16le(data + pos + 32);
    }
    for (i = 0; i < count && st == XXBYTE_STATUS_OK; ++i) {
        jc_cap cap;
        uint8_t *buffers[JC_TAGS];
        const char *dir = (const char *)list[i].cd + 46;
        size_t dl = list[i].prefix;
        if (list[i].done) continue;
        memset(&cap, 0, sizeof(cap));
        memset(buffers, 0, sizeof(buffers));
        if ((listed++ && !put(out, "\n")) || !put(out, "// CAP ") || !put_safe(out, (const uint8_t *)dir, dl) || !put(out, "\n")) {
            st = XXBYTE_STATUS_OUT_OF_MEMORY;
            break;
        }
        for (j = i; j < count; ++j) {
            const char *reason;
            const uint8_t *content = NULL;
            uint32_t length = 0, tag = list[j].tag;
            uint8_t *buffer = NULL;
            xxbyte_status fatal = XXBYTE_STATUS_OK;
            if (list[j].done || list[j].prefix != dl || memcmp(list[j].cd + 46, dir, dl) != 0) continue;
            list[j].done = 1;
            if (cap.present[tag]) continue;
            reason = entry_content(data, size, base, list[j].cd, &content, &length, &buffer, &fatal);
            if (fatal != XXBYTE_STATUS_OK) {
                st = fatal;
                xx_mem_free(buffer);
                break;
            }
            if (reason == NULL && (length < 3 || content[0] != tag)) reason = "bad component tag";
            if (reason != NULL) {
                xx_mem_free(buffer);
                if (!xx_buf_appendf(out, "// %s component skipped (%s)\n", component_names[tag], reason)) st = XXBYTE_STATUS_OUT_OF_MEMORY;
                continue;
            }
            buffers[tag] = buffer;
            cap.raw[tag] = content;
            cap.raw_size[tag] = length;
            cap.present[tag] = 1;
        }
        if (st == XXBYTE_STATUS_OK) {
            uint32_t t;
            if (cap.present[C_HEADER] && cap.raw_size[C_HEADER] >= 10) cap.extended = (cap.raw[C_HEADER][9] & 0x08u) != 0;
            for (t = 1; t < JC_TAGS; ++t)
                if (cap.present[t] && !component_info(&cap, t, cap.raw[t], cap.raw_size[t])) cap.present[t] = 0;
            st = list_cap(&cap, flags, out);
        }
        free_debug(&cap);
        for (j = 0; j < JC_TAGS; ++j) xx_mem_free(buffers[j]);
    }
    xx_mem_free(list);
    if (st == XXBYTE_STATUS_OK && listed == 0) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    return st;
}

xxbyte_status xxbyte_javacard_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    size_t end;
    (void)mode;
    if (data == NULL || out == NULL) return XXBYTE_STATUS_INVALID_ARGUMENT;
    if (size >= 4 && find_end(data, size, &end)) {
        size_t mark = out->size;
        xxbyte_status st = list_zip(data, size, end, listing_flags, out);
        if (st != XXBYTE_STATUS_INVALID_INSTRUCTION || xxbyte_u32le(data) == ZIP_LOCAL) return st;
        out->size = mark; /* not a CAP archive: try the raw components */
        if (out->data != NULL) out->data[mark] = '\0';
    }
    return list_raw(data, size, listing_flags, out);
}

#endif
