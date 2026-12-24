/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Dart bytecode component listing (xxbyte_disasm_file): the file
 * dart2bytecode writes, format version 3 (Dart SDK 3.14). The layout was
 * recovered from dart2bytecode's own output (and checked against its size
 * statistics); see tools/dart/README.md:
 *
 *   u32 magic 'DBC3', u32 version 3, 14 x (u32 count, u32 offset) section
 *   descriptors: strings, objects, main, library index, libraries, classes,
 *   members, codes, source positions, source files, line starts, local
 *   variables, recorded coverage, annotations.
 *   Variable-length integers are kernel "packed" UInt30 (1, 2 or 4 bytes,
 *   big-endian payload, the top bits 0x, 10, 11 give the length).
 *   strings:  u32 one-byte count, u32 two-byte count, u32 end offsets, then
 *             Latin-1 bytes and UTF-16LE units. A string reference is
 *             (index << 1) | two-byte, index counted within its kind.
 *   objects:  packed count, packed contents size, the contents, packed
 *             entry offsets. An object reference is (index << 1) | 1, or an
 *             inline object: its header (flags << 5 | kind << 1) and
 *             contents.
 *   codes:    one Code per member body (flags, parameter flags, forwarding
 *             stub, default type arguments, closure declarations, constant
 *             pool, bytecode, exception table, link offsets, nullable
 *             fields, then each closure's code).
 */

#include "xxbyte_dart_internal.h"

#if XXBYTE_USE_DART

#include "xxbyte/xxbyte_xxfc.h"

#include <xxfclib/memory/xx_memory.h>

#define DART_SECTIONS 14u
#define DART_HEADER_SIZE (8u + DART_SECTIONS * 8u)
#define DART_INLINE_DEPTH 48
#define DART_REF_DEPTH 6
#define DART_REF_BUDGET 64
/* Object-table bytes one listing may re-read to expand references, per byte
 * of input (dart2bytecode outputs need less than 1): without this cap, K
 * references to an entry that itself holds K references cost K*K. */
#define DART_EXPAND_PER_BYTE 4u
#define DART_EXPAND_MIN 16384u

enum {
    SEC_STRINGS = 0,
    SEC_OBJECTS,
    SEC_MAIN,
    SEC_LIBRARY_INDEX,
    SEC_LIBRARIES,
    SEC_CLASSES,
    SEC_MEMBERS,
    SEC_CODES,
    SEC_SOURCE_POSITIONS,
    SEC_SOURCE_FILES,
    SEC_LINE_STARTS,
    SEC_LOCAL_VARIABLES,
    SEC_RECORDED_COVERAGE,
    SEC_ANNOTATIONS
};

static const char *const dart_section_names[DART_SECTIONS] = {"strings", "objects", "main", "library index", "libraries", "classes", "members",
                                                              "codes", "source positions", "source files", "line starts", "local variables",
                                                              "recorded coverage", "annotations"};

/* Object kinds and their names as dart2bytecode's statistics print them. */
#define DART_OBJ_KINDS 11u
static const char *const dart_obj_names[DART_OBJ_KINDS] = {"Invalid", "Library", "Script", "Class", "Member", "Closure",
                                                           "Name", "ConstObject", "Type", "TypeArguments", "ArgDesc"};
enum { OBJ_INVALID = 0, OBJ_LIBRARY, OBJ_SCRIPT, OBJ_CLASS, OBJ_MEMBER, OBJ_CLOSURE, OBJ_NAME, OBJ_CONST, OBJ_TYPE, OBJ_TYPE_ARGS, OBJ_ARG_DESC };

/* Constant-pool entry tags. */
#define DART_CP_TAGS 19u
static const char *const dart_cp_names[DART_CP_TAGS] = {"Invalid",
                                                        "ObjectRef",
                                                        "Class",
                                                        "Type",
                                                        "StaticField",
                                                        "InstanceField",
                                                        "TypeArgumentsField",
                                                        "ClosureFunction",
                                                        "EndClosureFunctionScope",
                                                        "SubtypeTestCache",
                                                        "EmptyTypeArguments",
                                                        "DirectCall",
                                                        "InterfaceCall",
                                                        "InstantiatedInterfaceCall",
                                                        "DynamicCall",
                                                        "ExternalCall",
                                                        "NativeFunction",
                                                        "DeferredLibraryPrefix",
                                                        "AllocateClosure"};
enum {
    CP_INVALID = 0,
    CP_OBJECT_REF,
    CP_CLASS,
    CP_TYPE,
    CP_STATIC_FIELD,
    CP_INSTANCE_FIELD,
    CP_TYPE_ARGUMENTS_FIELD,
    CP_CLOSURE_FUNCTION,
    CP_END_CLOSURE_FUNCTION_SCOPE,
    CP_SUBTYPE_TEST_CACHE,
    CP_EMPTY_TYPE_ARGUMENTS,
    CP_DIRECT_CALL,
    CP_INTERFACE_CALL,
    CP_INSTANTIATED_INTERFACE_CALL,
    CP_DYNAMIC_CALL,
    CP_EXTERNAL_CALL,
    CP_NATIVE_FUNCTION,
    CP_DEFERRED_LIBRARY_PREFIX,
    CP_ALLOCATE_CLOSURE
};
/* Pool slots an entry takes after its own (the VM's per-call caches). */
static const uint8_t dart_cp_reserved[DART_CP_TAGS] = {0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 1, 2, 1, 1, 0, 0, 1};

/* Constant-object tags (flags of a ConstObject). */
enum {
    CONST_NULL = 0,
    CONST_INT,
    CONST_DOUBLE,
    CONST_BOOL,
    CONST_STRING,
    CONST_SYMBOL,
    CONST_INSTANCE,
    CONST_LIST,
    CONST_MAP,
    CONST_SET,
    CONST_RECORD,
    CONST_TEAR_OFF,
    CONST_TEAR_OFF_INSTANTIATION
};

/* Type tags (flags & 0xF of a Type); flags & 0x10 = nullable. */
enum {
    TYPE_INVALID = 0,
    TYPE_DYNAMIC,
    TYPE_VOID,
    TYPE_NULL,
    TYPE_NEVER,
    TYPE_SIMPLE,
    TYPE_GENERIC,
    TYPE_PARAMETER,
    TYPE_FUNCTION,
    TYPE_RECORD
};

/* Code flags. */
#define CODE_HAS_EXCEPTIONS 0x001u
#define CODE_HAS_SOURCE_POSITIONS 0x002u
#define CODE_HAS_NULLABLE_FIELDS 0x004u
#define CODE_HAS_CLOSURES 0x008u
#define CODE_HAS_PARAMETER_FLAGS 0x010u
#define CODE_HAS_FORWARDING_STUB 0x020u
#define CODE_HAS_DEFAULT_TYPE_ARGS 0x040u
#define CODE_HAS_LOCAL_VARIABLES 0x080u
#define CODE_HAS_RECORDED_COVERAGE 0x100u
/* ClosureCode flags. */
#define CLOSURE_CODE_HAS_EXCEPTIONS 0x01u
#define CLOSURE_CODE_HAS_SOURCE_POSITIONS 0x02u
#define CLOSURE_CODE_HAS_LOCAL_VARIABLES 0x04u
#define CLOSURE_CODE_HAS_EXTRA 0x10u
#define CLOSURE_CODE_HAS_RECORDED_COVERAGE 0x20u
/* ClosureDeclaration / FunctionType flags. */
#define FN_HAS_OPTIONAL_POSITIONAL 0x001u
#define FN_HAS_OPTIONAL_NAMED 0x002u
#define FN_HAS_TYPE_PARAMS 0x004u
#define FN_HAS_SOURCE_POSITIONS 0x008u /* ClosureDeclaration; FunctionType: one extra field */
#define FN_HAS_PARAMETER_FLAGS 0x100u   /* ClosureDeclaration */
#define FN_TYPE_HAS_PARAMETER_FLAGS 0x010u
#define FN_HAS_ANNOTATIONS 0x200u /* ClosureDeclaration */

typedef struct dart_rd {
    const uint8_t *d;
    size_t end;
    size_t p;
    int bad;
} dart_rd;

typedef struct dart_comp {
    const uint8_t *d;
    size_t size;
    uint32_t version;
    uint32_t count[DART_SECTIONS];
    uint32_t off[DART_SECTIONS];
    size_t end[DART_SECTIONS];
    /* strings */
    uint32_t n1, n2;
    size_t str_ends, str_base, str_size;
    /* objects */
    uint32_t nobj;
    size_t obj_base, obj_csize;
    uint32_t *obj_off;
    int bad; /* a parse error somewhere */
    /* statistics */
    uint64_t kind_size[DART_OBJ_KINDS], kind_count[DART_OBJ_KINDS];
    uint64_t cp_size[DART_CP_TAGS], cp_count[DART_CP_TAGS];
    uint64_t pool_size, insn_size;
    int ref_depth;
    unsigned ref_budget;
    size_t expand_left; /* object-table bytes still allowed to be expanded */
} dart_comp;

static uint32_t rd_u8(dart_rd *r)
{
    if (r->p >= r->end) {
        r->bad = 1;
        return 0;
    }
    return r->d[r->p++];
}

static uint32_t rd_pk(dart_rd *r)
{
    uint32_t b0 = rd_u8(r);
    if (b0 < 0x80u) return b0;
    if ((b0 & 0xC0u) == 0x80u) return ((b0 & 0x3Fu) << 8) | rd_u8(r);
    {
        uint32_t b1 = rd_u8(r), b2 = rd_u8(r), b3 = rd_u8(r);
        return ((b0 & 0x3Fu) << 24) | (b1 << 16) | (b2 << 8) | b3;
    }
}

static int64_t rd_sleb(dart_rd *r)
{
    uint64_t v = 0;
    unsigned shift = 0;
    uint32_t b;
    do {
        b = rd_u8(r);
        if (shift < 64) v |= (uint64_t)(b & 0x7Fu) << shift;
        shift += 7;
        if (r->bad) return 0;
        if (shift > 70) {
            r->bad = 1;
            return 0;
        }
    } while (b & 0x80u);
    if (shift < 64 && (b & 0x40u)) v |= ~UINT64_C(0) << shift;
    return (int64_t)v;
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* ---------------------------------------------------------------- strings */

static void put_utf8(xx_buf_t *out, uint32_t c)
{
    char b[4];
    if (c < 0x80u) {
        xx_buf_append_char(out, (char)c);
    } else if (c < 0x800u) {
        b[0] = (char)(0xC0u | (c >> 6));
        b[1] = (char)(0x80u | (c & 0x3Fu));
        xx_buf_append(out, b, 2);
    } else if (c < 0x10000u) {
        b[0] = (char)(0xE0u | (c >> 12));
        b[1] = (char)(0x80u | ((c >> 6) & 0x3Fu));
        b[2] = (char)(0x80u | (c & 0x3Fu));
        xx_buf_append(out, b, 3);
    } else {
        b[0] = (char)(0xF0u | (c >> 18));
        b[1] = (char)(0x80u | ((c >> 12) & 0x3Fu));
        b[2] = (char)(0x80u | ((c >> 6) & 0x3Fu));
        b[3] = (char)(0x80u | (c & 0x3Fu));
        xx_buf_append(out, b, 4);
    }
}

static void put_char_escaped(xx_buf_t *out, uint32_t c, int quoted)
{
    if (quoted && (c == '\'' || c == '\\')) {
        xx_buf_append_char(out, '\\');
        xx_buf_append_char(out, (char)c);
    } else if (c == '\n' && quoted) {
        xx_buf_append_str(out, "\\n");
    } else if (c < 0x20u || c == 0x7Fu) {
        xx_buf_appendf(out, "\\x%02X", (unsigned)c);
    } else if (c >= 0xD800u && c <= 0xDFFFu) {
        xx_buf_appendf(out, "\\u%04X", (unsigned)c);
    } else {
        put_utf8(out, c);
    }
}

/* String index i (global: one-byte strings first), quoted or bare; at most
 * limit characters (0: all), then "...". */
static void put_string_n(const dart_comp *c, uint32_t i, xx_buf_t *out, int quoted, size_t limit)
{
    size_t a, b, k, shown = 0;
    if (i >= c->n1 + c->n2) {
        xx_buf_appendf(out, "<string %u?>", (unsigned)i);
        return;
    }
    a = i == 0 ? 0 : le32(c->d + c->str_ends + 4u * (i - 1u));
    b = le32(c->d + c->str_ends + 4u * i);
    if (quoted) xx_buf_append_char(out, '\'');
    if (i < c->n1) {
        for (k = a; k < b; ++k) {
            if (limit && shown++ == limit) {
                xx_buf_append_str(out, "...");
                break;
            }
            put_char_escaped(out, c->d[c->str_base + k], quoted);
        }
    } else {
        for (k = a; k + 1 < b; k += 2) {
            if (limit && shown++ == limit) {
                xx_buf_append_str(out, "...");
                break;
            }
            uint32_t u = (uint32_t)c->d[c->str_base + k] | ((uint32_t)c->d[c->str_base + k + 1] << 8);
            if (u >= 0xD800u && u <= 0xDBFFu && k + 3 < b) {
                uint32_t l = (uint32_t)c->d[c->str_base + k + 2] | ((uint32_t)c->d[c->str_base + k + 3] << 8);
                if (l >= 0xDC00u && l <= 0xDFFFu) {
                    put_char_escaped(out, 0x10000u + ((u - 0xD800u) << 10) + (l - 0xDC00u), quoted);
                    k += 2;
                    continue;
                }
            }
            put_char_escaped(out, u, quoted);
        }
    }
    if (quoted) xx_buf_append_char(out, '\'');
}

#define DART_REF_STRING_LIMIT 200

static void put_string(const dart_comp *c, uint32_t i, xx_buf_t *out, int quoted)
{
    put_string_n(c, i, out, quoted, DART_REF_STRING_LIMIT);
}

static void put_string_ref(const dart_comp *c, dart_rd *r, xx_buf_t *out, int quoted)
{
    uint32_t v = rd_pk(r), i = v >> 1;
    if (r->bad) return;
    if (v & 1u) {
        if (i >= c->n2) {
            r->bad = 1;
            return;
        }
        i += c->n1;
    } else if (i >= c->n1) {
        r->bad = 1;
        return;
    }
    put_string(c, i, out, quoted);
}

/* Is string reference v the empty string? */
static int string_ref_empty(const dart_comp *c, uint32_t v)
{
    uint32_t i = (v >> 1) + ((v & 1u) ? c->n1 : 0u);
    size_t a, b;
    if (i >= c->n1 + c->n2) return 0;
    a = i == 0 ? 0 : le32(c->d + c->str_ends + 4u * (i - 1u));
    b = le32(c->d + c->str_ends + 4u * i);
    return a == b;
}

/* ---------------------------------------------------------------- objects */

/* Rendering styles. */
#define STYLE_FULL 0
#define STYLE_SHORT 1 /* class and type names without their library */
#define STYLE_BARE 2  /* strings without quotes (library URIs, names) */

static void obj_ref(dart_comp *c, dart_rd *r, xx_buf_t *out, int depth, int style);
static void obj_body(dart_comp *c, dart_rd *r, uint32_t header, xx_buf_t *out, int depth, int style);

static void table_entry(dart_comp *c, uint32_t index, xx_buf_t *out, int style)
{
    dart_rd r;
    uint32_t h;
    size_t len;
    if (index >= c->nobj) {
        xx_buf_appendf(out, "#%u?", (unsigned)index);
        c->bad = 1;
        return;
    }
    /* a reference outside any other is rendered with a fresh budget of
     * table expansions; past it (or too deep) the entry number is shown */
    if (c->ref_depth == 0) c->ref_budget = DART_REF_BUDGET;
    len = (index + 1u < c->nobj ? c->obj_off[index + 1u] : c->obj_csize) - c->obj_off[index];
    if (c->ref_depth >= DART_REF_DEPTH || c->ref_budget == 0 || len > c->expand_left) {
        xx_buf_appendf(out, "#%u", (unsigned)index);
        return;
    }
    --c->ref_budget;
    c->expand_left -= len;
    r.d = c->d;
    r.p = c->obj_base + c->obj_off[index];
    r.end = r.p + len;
    r.bad = 0;
    ++c->ref_depth;
    h = rd_pk(&r);
    if (!r.bad) obj_body(c, &r, h, out, 0, style);
    --c->ref_depth;
    if (r.bad) xx_buf_append_str(out, "<bad>");
}

static void obj_ref(dart_comp *c, dart_rd *r, xx_buf_t *out, int depth, int style)
{
    uint32_t v = rd_pk(r);
    if (r->bad) return;
    if (v & 1u) {
        table_entry(c, v >> 1, out, style);
        return;
    }
    if (depth >= DART_INLINE_DEPTH) {
        r->bad = 1;
        return;
    }
    obj_body(c, r, v, out, depth + 1, style);
}

/* A reference that names a type or class: returns 1 when it is the null
 * object (Invalid), used for "no parent". */
static int ref_is_null(dart_rd *r)
{
    size_t p = r->p;
    uint32_t v = rd_pk(r);
    if (!r->bad && v == 1u) return 1; /* #0, the Invalid entry */
    r->p = p;
    return 0;
}

static void obj_list(dart_comp *c, dart_rd *r, xx_buf_t *out, int depth, const char *open, const char *close, int style)
{
    uint32_t n = rd_pk(r), i;
    xx_buf_append_str(out, open);
    for (i = 0; i < n && !r->bad; ++i) {
        if (i) xx_buf_append_str(out, ", ");
        obj_ref(c, r, out, depth, style);
    }
    xx_buf_append_str(out, close);
}

static void type_params(dart_comp *c, dart_rd *r, xx_buf_t *out, int depth)
{
    uint32_t n = rd_pk(r), i;
    xx_buf_t names, rest;
    size_t *marks;
    if (r->bad) return;
    if (n > r->end - r->p) {
        r->bad = 1;
        return;
    }
    /* names first, then (bound, default) pairs: render the names into one
     * buffer and splice the bounds in */
    marks = (size_t *)xx_mem_calloc((size_t)n + 1u, sizeof(size_t));
    if (marks == NULL) {
        r->bad = 1;
        return;
    }
    xx_buf_init(&names);
    xx_buf_init(&rest);
    for (i = 0; i < n && !r->bad; ++i) {
        obj_ref(c, r, &names, depth, STYLE_BARE);
        marks[i + 1u] = names.size;
    }
    xx_buf_append_char(out, '<');
    for (i = 0; i < n && !r->bad; ++i) {
        if (i) xx_buf_append_str(out, ", ");
        xx_buf_append(out, names.data + marks[i], marks[i + 1u] - marks[i]);
        xx_buf_clear(&rest);
        obj_ref(c, r, &rest, depth, STYLE_SHORT);
        xx_buf_append_str(out, " extends ");
        xx_buf_append(out, rest.data, rest.size);
        xx_buf_clear(&rest);
        obj_ref(c, r, &rest, depth, STYLE_SHORT);
        xx_buf_append_str(out, " = ");
        xx_buf_append(out, rest.data, rest.size);
    }
    xx_buf_append_char(out, '>');
    xx_buf_free(&names);
    xx_buf_free(&rest);
    xx_mem_free(marks);
}

static void function_type(dart_comp *c, dart_rd *r, xx_buf_t *out, int depth)
{
    uint32_t fl = rd_pk(r), np, req, nn, i;
    if (fl & FN_HAS_SOURCE_POSITIONS) xx_buf_appendf(out, "[%u]", (unsigned)rd_pk(r));
    if (fl & FN_HAS_TYPE_PARAMS) type_params(c, r, out, depth);
    np = rd_pk(r);
    req = (fl & (FN_HAS_OPTIONAL_POSITIONAL | FN_HAS_OPTIONAL_NAMED)) ? rd_pk(r) : np;
    if (r->bad || req > np) {
        r->bad = 1;
        return;
    }
    nn = (fl & FN_HAS_OPTIONAL_NAMED) ? np - req : 0;
    xx_buf_append_char(out, '(');
    for (i = 0; i < np - nn && !r->bad; ++i) {
        if (i) xx_buf_append_str(out, ", ");
        if (i == req && (fl & FN_HAS_OPTIONAL_POSITIONAL)) xx_buf_append_char(out, '[');
        obj_ref(c, r, out, depth, STYLE_SHORT);
    }
    if ((fl & FN_HAS_OPTIONAL_POSITIONAL) && req < np) xx_buf_append_char(out, ']');
    if (nn) {
        if (np - nn) xx_buf_append_str(out, ", ");
        xx_buf_append_char(out, '{');
        for (i = 0; i < nn && !r->bad; ++i) {
            xx_buf_t name;
            if (i) xx_buf_append_str(out, ", ");
            xx_buf_init(&name);
            obj_ref(c, r, &name, depth, STYLE_BARE); /* name, then type */
            obj_ref(c, r, out, depth, STYLE_SHORT);
            xx_buf_append_char(out, ' ');
            xx_buf_append(out, name.data, name.size);
            xx_buf_free(&name);
        }
        xx_buf_append_char(out, '}');
    }
    xx_buf_append_char(out, ')');
    if (fl & FN_TYPE_HAS_PARAMETER_FLAGS) {
        uint32_t k = rd_pk(r);
        if (k > r->end - r->p) {
            r->bad = 1;
            return;
        }
        xx_buf_append_str(out, " flags [");
        for (i = 0; i < k && !r->bad; ++i) xx_buf_appendf(out, i ? ", %u" : "%u", (unsigned)rd_pk(r));
        xx_buf_append_char(out, ']');
    }
    xx_buf_append_str(out, " => ");
    obj_ref(c, r, out, depth, STYLE_SHORT);
}

static void const_body(dart_comp *c, dart_rd *r, uint32_t tag, xx_buf_t *out, int depth)
{
    uint32_t n, i;
    switch (tag) {
        case CONST_NULL: xx_buf_append_str(out, "null"); break;
        case CONST_INT: xx_buf_appendf(out, "%lld", (long long)rd_sleb(r)); break;
        case CONST_DOUBLE: {
            uint64_t bits = (uint64_t)rd_sleb(r);
            double v;
            xxbyte_fmt f;
            memcpy(&v, &bits, sizeof(v));
            memset(&f, 0, sizeof(f));
            f.out = out;
            xxbyte_fmt_double(&f, v);
            break;
        }
        case CONST_BOOL: xx_buf_append_str(out, rd_u8(r) ? "true" : "false"); break;
        case CONST_STRING: put_string_ref(c, r, out, 1); break;
        case CONST_SYMBOL:
            xx_buf_append_char(out, '#');
            obj_ref(c, r, out, depth, STYLE_BARE);
            break;
        case CONST_INSTANCE:
            xx_buf_append_str(out, "const ");
            obj_ref(c, r, out, depth, STYLE_SHORT);
            n = rd_pk(r);
            if (n > r->end - r->p) {
                r->bad = 1;
                return;
            }
            xx_buf_append_char(out, '{');
            for (i = 0; i < n && !r->bad; ++i) {
                if (i) xx_buf_append_str(out, ", ");
                obj_ref(c, r, out, depth, STYLE_SHORT);
                xx_buf_append_str(out, ": ");
                obj_ref(c, r, out, depth, STYLE_SHORT);
            }
            xx_buf_append_char(out, '}');
            break;
        case CONST_LIST:
        case CONST_SET:
        case CONST_MAP:
        case CONST_RECORD:
            xx_buf_append_str(out, "const ");
            obj_ref(c, r, out, depth, STYLE_SHORT);
            if (tag == CONST_LIST) {
                obj_list(c, r, out, depth, " [", "]", STYLE_SHORT);
            } else if (tag == CONST_SET) {
                obj_list(c, r, out, depth, " {", "}", STYLE_SHORT);
            } else if (tag == CONST_RECORD) {
                obj_list(c, r, out, depth, " (", ")", STYLE_SHORT);
            } else {
                n = rd_pk(r);
                if (n > r->end - r->p) {
                    r->bad = 1;
                    return;
                }
                xx_buf_append_str(out, " {");
                for (i = 0; i < n && !r->bad; ++i) {
                    xx_buf_append_str(out, i == 0 ? "" : (i & 1u) ? ": " : ", ");
                    obj_ref(c, r, out, depth, STYLE_SHORT);
                }
                xx_buf_append_char(out, '}');
            }
            break;
        case CONST_TEAR_OFF:
            xx_buf_append_str(out, "tear-off ");
            obj_ref(c, r, out, depth, STYLE_FULL);
            break;
        case CONST_TEAR_OFF_INSTANTIATION:
            obj_ref(c, r, out, depth, STYLE_FULL);
            obj_ref(c, r, out, depth, STYLE_SHORT);
            break;
        default: r->bad = 1; break;
    }
}

static void type_body(dart_comp *c, dart_rd *r, uint32_t flags, xx_buf_t *out, int depth)
{
    uint32_t tag = flags & 0xFu, n, k, i;
    int nullable = (flags & 0x10u) != 0;
    switch (tag) {
        case TYPE_DYNAMIC: xx_buf_append_str(out, "dynamic"); return;
        case TYPE_VOID: xx_buf_append_str(out, "void"); return;
        case TYPE_NULL: xx_buf_append_str(out, "Null"); return;
        case TYPE_NEVER: xx_buf_append_str(out, "Never"); break;
        case TYPE_SIMPLE: obj_ref(c, r, out, depth, STYLE_SHORT); break;
        case TYPE_GENERIC:
            obj_ref(c, r, out, depth, STYLE_SHORT);
            obj_ref(c, r, out, depth, STYLE_SHORT);
            break;
        case TYPE_PARAMETER:
            if (ref_is_null(r)) {
                xx_buf_append_str(out, "T");
            } else {
                xx_buf_append_char(out, '(');
                obj_ref(c, r, out, depth, STYLE_SHORT);
                xx_buf_append_str(out, ")::T");
            }
            xx_buf_appendf(out, "%u", (unsigned)rd_pk(r));
            break;
        case TYPE_FUNCTION:
            if (nullable) xx_buf_append_char(out, '(');
            function_type(c, r, out, depth);
            if (nullable) xx_buf_append_char(out, ')');
            break;
        case TYPE_RECORD:
            n = rd_pk(r);
            k = rd_pk(r);
            if (n > r->end - r->p || k > r->end - r->p) {
                r->bad = 1;
                return;
            }
            xx_buf_append_char(out, '(');
            for (i = 0; i < n && !r->bad; ++i) {
                if (i) xx_buf_append_str(out, ", ");
                obj_ref(c, r, out, depth, STYLE_SHORT);
            }
            if (k) {
                xx_buf_append_str(out, n ? ", {" : "{");
                for (i = 0; i < k && !r->bad; ++i) {
                    xx_buf_t name;
                    if (i) xx_buf_append_str(out, ", ");
                    xx_buf_init(&name);
                    obj_ref(c, r, &name, depth, STYLE_BARE);
                    obj_ref(c, r, out, depth, STYLE_SHORT);
                    xx_buf_append_char(out, ' ');
                    xx_buf_append(out, name.data, name.size);
                    xx_buf_free(&name);
                }
                xx_buf_append_char(out, '}');
            }
            xx_buf_append_char(out, ')');
            break;
        default: r->bad = 1; return;
    }
    if (nullable) xx_buf_append_char(out, '?');
}

static void obj_body(dart_comp *c, dart_rd *r, uint32_t header, xx_buf_t *out, int depth, int style)
{
    uint32_t kind = (header >> 1) & 0xFu, fl = header >> 5;
    switch (kind) {
        case OBJ_INVALID: xx_buf_append_str(out, "null"); break;
        case OBJ_LIBRARY: obj_ref(c, r, out, depth, STYLE_BARE); break;
        case OBJ_SCRIPT:
            xx_buf_append_str(out, "script ");
            obj_ref(c, r, out, depth, STYLE_BARE);
            if (fl & 1u) xx_buf_appendf(out, " (source file @%u)", (unsigned)rd_pk(r));
            break;
        case OBJ_CLASS: {
            xx_buf_t lib;
            uint32_t v;
            size_t p;
            xx_buf_init(&lib);
            obj_ref(c, r, &lib, depth, STYLE_BARE);
            /* the name is a Name object: an empty one is the library's
             * top-level class */
            p = r->p;
            v = rd_pk(r);
            if (!r->bad && v == 0x2Cu) {
                uint32_t s = rd_pk(r);
                if (!r->bad && string_ref_empty(c, s)) {
                    xx_buf_append(out, lib.data, lib.size);
                    xx_buf_free(&lib);
                    break;
                }
            }
            r->p = p;
            if (style != STYLE_SHORT) {
                xx_buf_append(out, lib.data, lib.size);
                xx_buf_append_str(out, "::");
            }
            xx_buf_free(&lib);
            obj_ref(c, r, out, depth, STYLE_BARE);
            break;
        }
        case OBJ_MEMBER:
            obj_ref(c, r, out, depth, STYLE_FULL);
            xx_buf_append_str(out, "::");
            obj_ref(c, r, out, depth, STYLE_BARE);
            break;
        case OBJ_CLOSURE:
            obj_ref(c, r, out, depth, STYLE_FULL);
            xx_buf_appendf(out, "::<closure %u>", (unsigned)rd_pk(r));
            break;
        case OBJ_NAME:
            if (!(fl & 1u)) {
                xx_buf_t lib;
                xx_buf_init(&lib);
                obj_ref(c, r, &lib, depth, STYLE_BARE); /* the private name's library */
                xx_buf_free(&lib);
            }
            put_string_ref(c, r, out, style != STYLE_BARE);
            break;
        case OBJ_CONST: const_body(c, r, fl, out, depth); break;
        case OBJ_TYPE: type_body(c, r, fl, out, depth); break;
        case OBJ_TYPE_ARGS: obj_list(c, r, out, depth, "<", ">", STYLE_SHORT); break;
        case OBJ_ARG_DESC: {
            uint32_t n = rd_pk(r), t = (fl & 2u) ? rd_pk(r) : 0u;
            xx_buf_appendf(out, "args(%u", (unsigned)n);
            if (fl & 2u) xx_buf_appendf(out, ", type-args %u", (unsigned)t);
            if (fl & 1u) {
                xx_buf_append_str(out, ", names ");
                obj_list(c, r, out, depth, "[", "]", STYLE_BARE);
            }
            xx_buf_append_char(out, ')');
            break;
        }
        default: r->bad = 1; break;
    }
}

/* ------------------------------------------------------------ the header */

static xxbyte_status comp_open(dart_comp *c, const uint8_t *data, size_t size)
{
    uint32_t i;
    memset(c, 0, sizeof(*c));
    c->d = data;
    c->size = size;
    c->expand_left = size > (SIZE_MAX - DART_EXPAND_MIN) / DART_EXPAND_PER_BYTE ? SIZE_MAX : size * DART_EXPAND_PER_BYTE + DART_EXPAND_MIN;
    if (size < 8u || le32(data) != XXBYTE_DART_MAGIC) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    c->version = le32(data + 4);
    if (c->version != XXBYTE_DART_MODE_DBC3) return XXBYTE_STATUS_UNSUPPORTED_FORMAT;
    if (size < DART_HEADER_SIZE) return XXBYTE_STATUS_TRUNCATED;
    /* sections are in file order; an absent one (no main) has offset 0 */
    for (i = 0; i < DART_SECTIONS; ++i) {
        c->count[i] = le32(data + 8u + 8u * i);
        c->off[i] = le32(data + 12u + 8u * i);
        if (c->off[i] > size) return XXBYTE_STATUS_TRUNCATED;
        if (c->off[i] != 0 && c->off[i] < DART_HEADER_SIZE) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    if (c->off[SEC_STRINGS] == 0 || c->off[SEC_OBJECTS] == 0) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    {
        size_t e = size;
        i = DART_SECTIONS;
        while (i-- > 0) {
            if (c->off[i] == 0) {
                c->end[i] = 0;
                continue;
            }
            if (c->off[i] > e) return XXBYTE_STATUS_INVALID_INSTRUCTION;
            c->end[i] = e;
            e = c->off[i];
        }
    }
    /* string table */
    {
        size_t o = c->off[SEC_STRINGS], e = c->end[SEC_STRINGS];
        uint64_t n;
        if (e - o < 8u) return XXBYTE_STATUS_INVALID_INSTRUCTION;
        c->n1 = le32(data + o);
        c->n2 = le32(data + o + 4);
        n = (uint64_t)c->n1 + c->n2;
        if (n * 4u > e - o - 8u) return XXBYTE_STATUS_INVALID_INSTRUCTION;
        c->str_ends = o + 8u;
        c->str_base = c->str_ends + (size_t)n * 4u;
        c->str_size = e - c->str_base;
        {
            uint32_t prev = 0, k;
            for (k = 0; k < (uint32_t)n; ++k) {
                uint32_t v = le32(data + c->str_ends + 4u * k);
                if (v < prev || v > c->str_size) return XXBYTE_STATUS_INVALID_INSTRUCTION;
                if (k >= c->n1 && ((v - prev) & 1u)) return XXBYTE_STATUS_INVALID_INSTRUCTION;
                prev = v;
            }
        }
    }
    /* object table */
    {
        dart_rd r;
        uint32_t k;
        r.d = data;
        r.p = c->off[SEC_OBJECTS];
        r.end = c->end[SEC_OBJECTS];
        r.bad = 0;
        c->nobj = rd_pk(&r);
        c->obj_csize = rd_pk(&r);
        c->obj_base = r.p;
        if (r.bad || c->obj_csize > r.end - r.p || c->nobj > r.end - r.p) return XXBYTE_STATUS_INVALID_INSTRUCTION;
        r.p += c->obj_csize;
        c->obj_off = (uint32_t *)xx_mem_calloc((size_t)c->nobj + 1u, sizeof(uint32_t));
        if (c->obj_off == NULL) return XXBYTE_STATUS_OUT_OF_MEMORY;
        for (k = 0; k < c->nobj; ++k) {
            c->obj_off[k] = rd_pk(&r);
            if (r.bad || c->obj_off[k] > c->obj_csize || (k && c->obj_off[k] < c->obj_off[k - 1u])) return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
        if (r.p != r.end) c->bad = 1;
    }
    return XXBYTE_STATUS_OK;
}

/* -------------------------------------------------------------- listing */

typedef struct dart_cp_entry {
    uint32_t slot;
    uint32_t tag;
    size_t text, text_size; /* in the pool text buffer */
} dart_cp_entry;

typedef struct dart_pool {
    dart_cp_entry *e;
    uint32_t n, slots;
    xx_buf_t text;
} dart_pool;

typedef struct dart_list {
    dart_comp *c;
    uint32_t flags; /* listing flags */
    xx_buf_t *out;
    dart_pool pool;
} dart_list;

static const dart_cp_entry *pool_find(const dart_pool *p, uint32_t slot)
{
    uint32_t lo = 0, hi = p->n;
    while (lo < hi) {
        uint32_t m = (lo + hi) / 2u;
        if (p->e[m].slot < slot) lo = m + 1u;
        else hi = m;
    }
    return lo < p->n && p->e[lo].slot == slot ? &p->e[lo] : NULL;
}

/* Parses (and lists) the constant pool. */
static int read_pool(dart_list *L, dart_rd *r)
{
    dart_comp *c = L->c;
    dart_pool *p = &L->pool;
    size_t start = r->p;
    uint32_t n = rd_pk(r), slot = 0;
    p->n = 0;
    p->slots = n;
    xx_buf_clear(&p->text);
    xx_mem_free(p->e);
    p->e = NULL;
    if (r->bad || n > r->end - r->p) {
        r->bad = 1;
        return 0;
    }
    p->e = (dart_cp_entry *)xx_mem_calloc((size_t)n + 1u, sizeof(dart_cp_entry));
    if (p->e == NULL) return 0;
    xx_buf_appendf(L->out, "  ; constant pool: %u slots\n", (unsigned)n);
    while (slot < n && !r->bad) {
        size_t a = r->p, t0 = p->text.size;
        uint32_t tag = rd_u8(r);
        dart_cp_entry *e = &p->e[p->n];
        if (r->bad || tag >= DART_CP_TAGS) {
            r->bad = 1;
            break;
        }
        switch (tag) {
            case CP_OBJECT_REF:
            case CP_CLASS:
            case CP_TYPE:
            case CP_STATIC_FIELD:
            case CP_INSTANCE_FIELD:
            case CP_TYPE_ARGUMENTS_FIELD: obj_ref(c, r, &p->text, 0, tag == CP_TYPE ? STYLE_SHORT : STYLE_FULL); break;
            case CP_CLOSURE_FUNCTION: xx_buf_appendf(&p->text, "closure %u", (unsigned)rd_pk(r)); break;
            case CP_DIRECT_CALL:
            case CP_INTERFACE_CALL:
            case CP_DYNAMIC_CALL:
                xx_buf_append_str(&p->text, "target ");
                obj_ref(c, r, &p->text, 0, STYLE_FULL);
                xx_buf_append_str(&p->text, ", ");
                obj_ref(c, r, &p->text, 0, STYLE_FULL);
                break;
            case CP_INSTANTIATED_INTERFACE_CALL:
                xx_buf_append_str(&p->text, "target ");
                obj_ref(c, r, &p->text, 0, STYLE_FULL);
                xx_buf_append_str(&p->text, ", ");
                obj_ref(c, r, &p->text, 0, STYLE_FULL);
                xx_buf_append_str(&p->text, ", static receiver type ");
                obj_ref(c, r, &p->text, 0, STYLE_SHORT);
                break;
            case CP_DEFERRED_LIBRARY_PREFIX:
                obj_ref(c, r, &p->text, 0, STYLE_BARE);
                xx_buf_append_str(&p->text, ", ");
                obj_ref(c, r, &p->text, 0, STYLE_FULL);
                xx_buf_append_str(&p->text, ", ");
                obj_ref(c, r, &p->text, 0, STYLE_FULL);
                break;
            case CP_ALLOCATE_CLOSURE: {
                uint32_t a1 = rd_pk(r), a2 = rd_pk(r), a3 = rd_pk(r);
                xx_buf_appendf(&p->text, "closure %u, %u, %u", (unsigned)a1, (unsigned)a2, (unsigned)a3);
                break;
            }
            default: break;
        }
        if (r->bad) break;
        e->slot = slot;
        e->tag = tag;
        e->text = t0;
        e->text_size = p->text.size - t0;
        ++p->n;
        c->cp_size[tag] += r->p - a;
        c->cp_count[tag] += 1;
        xx_buf_appendf(L->out, "  ;   CP#%u = %s", (unsigned)slot, dart_cp_names[tag]);
        if (e->text_size) {
            xx_buf_append_char(L->out, ' ');
            xx_buf_append(L->out, p->text.data + t0, e->text_size);
        }
        if (dart_cp_reserved[tag]) xx_buf_appendf(L->out, " (+%u reserved)", (unsigned)dart_cp_reserved[tag]);
        xx_buf_append_char(L->out, '\n');
        slot += 1u + dart_cp_reserved[tag];
    }
    if (slot != n) r->bad = 1;
    c->pool_size += r->p - start;
    return !r->bad;
}

/* The bytecode of one code or closure: packed length, then the bytes. */
static int read_bytecode(dart_list *L, dart_rd *r, const char *what)
{
    dart_comp *c = L->c;
    uint32_t n = rd_pk(r);
    size_t a, pc;
    if (r->bad || n > r->end - r->p) {
        r->bad = 1;
        return 0;
    }
    a = r->p;
    r->p += n;
    c->insn_size += n;
    xx_buf_appendf(L->out, "  ; %s: %u bytes of bytecode\n", what, (unsigned)n);
    for (pc = 0; pc < n;) {
        xxbyte_instruction insn;
        xxbyte_status st;
        uint32_t i, size;
        memset(&insn, 0, sizeof(insn));
        insn.family = XXBYTE_FAMILY_DART;
        insn.mode = XXBYTE_DART_MODE_DBC3;
        insn.code = c->d + a + pc;
        st = xxbyte_dart_decode_insn(c->d + a + pc, n - pc, pc, &insn);
        size = st == XXBYTE_STATUS_OK ? insn.size : 1u;
        xx_buf_append_str(L->out, "  ");
        if (!(L->flags & XXBYTE_LISTING_NO_ADDRESS)) xx_buf_appendf(L->out, "0x%04llx  ", (unsigned long long)pc);
        if (!(L->flags & XXBYTE_LISTING_NO_BYTES)) {
            for (i = 0; i < 6u; ++i) {
                if (i < size) xx_buf_appendf(L->out, "%02X ", (unsigned)c->d[a + pc + i]);
                else xx_buf_append_str(L->out, "   ");
            }
            xx_buf_append_char(L->out, ' ');
        }
        if (st != XXBYTE_STATUS_OK) {
            xx_buf_appendf(L->out, "db 0x%02X  ; %s\n", (unsigned)c->d[a + pc], xxbyte_status_string(st));
            c->bad = 1;
            pc += 1;
            continue;
        }
        if (!xxbyte_format_buf(&insn, (L->flags & XXBYTE_LISTING_UPPERCASE) ? XXBYTE_FORMAT_UPPERCASE : 0u, NULL, NULL, L->out)) return 0;
        for (i = 0; i < insn.operand_count; ++i) {
            const xxbyte_operand *o = &insn.operands[i];
            if (o->type == XXBYTE_OPERAND_INDEX && o->kind == XXBYTE_INDEX_CONSTANT) {
                const dart_cp_entry *e = pool_find(&L->pool, (uint32_t)o->value);
                if (e == NULL) {
                    xx_buf_append_str(L->out, "  ; not a pool entry");
                    continue;
                }
                xx_buf_append_str(L->out, "  ; ");
                if (e->text_size) xx_buf_append(L->out, L->pool.text.data + e->text, e->text_size);
                else xx_buf_append_str(L->out, dart_cp_names[e->tag]);
            } else if (o->type == XXBYTE_OPERAND_BRANCH && (o->value < 0 || (uint64_t)o->value > n)) {
                xx_buf_append_str(L->out, "  ; target outside the code");
            }
        }
        xx_buf_append_char(L->out, '\n');
        pc += size;
    }
    return 1;
}

static void read_exceptions(dart_list *L, dart_rd *r)
{
    uint32_t n = rd_pk(r), i, k, j;
    if (r->bad || n > r->end - r->p) {
        r->bad = 1;
        return;
    }
    xx_buf_appendf(L->out, "  ; exception table: %u try blocks\n", (unsigned)n);
    for (i = 0; i < n && !r->bad; ++i) {
        uint32_t outer = rd_pk(r), s = rd_pk(r), e = rd_pk(r), h = rd_pk(r), fl = rd_u8(r);
        k = rd_pk(r);
        if (r->bad || k > r->end - r->p) {
            r->bad = 1;
            return;
        }
        xx_buf_appendf(L->out, "  ;   try #%u: [0x%x, 0x%x) handler 0x%x", (unsigned)i, (unsigned)s, (unsigned)e, (unsigned)h);
        if (outer) xx_buf_appendf(L->out, ", outer try #%u", (unsigned)(outer - 1u));
        xx_buf_appendf(L->out, ", flags 0x%x, types", (unsigned)fl);
        for (j = 0; j < k && !r->bad; ++j) xx_buf_appendf(L->out, "%s CP#%u", j ? "," : "", (unsigned)rd_pk(r));
        if (k == 0) xx_buf_append_str(L->out, " none");
        xx_buf_append_char(L->out, '\n');
    }
}

static void read_closure_decl(dart_list *L, dart_rd *r, uint32_t index)
{
    dart_comp *c = L->c;
    xx_buf_t *out = L->out;
    uint32_t fl = rd_pk(r), np, req, i;
    xx_buf_t name;
    xx_buf_appendf(out, "  ; closure %u: flags 0x%x, parent ", (unsigned)index, (unsigned)fl);
    obj_ref(c, r, out, 0, STYLE_FULL);
    xx_buf_append_str(out, ", name ");
    obj_ref(c, r, out, 0, STYLE_BARE);
    if (fl & FN_HAS_SOURCE_POSITIONS) {
        uint32_t a = rd_pk(r), b = rd_pk(r);
        xx_buf_appendf(out, ", positions %u-%u", (unsigned)a, (unsigned)b);
    }
    if (fl & FN_HAS_TYPE_PARAMS) {
        xx_buf_append_str(out, ", type parameters ");
        type_params(c, r, out, 0);
    }
    np = rd_pk(r);
    req = (fl & (FN_HAS_OPTIONAL_POSITIONAL | FN_HAS_OPTIONAL_NAMED)) ? rd_pk(r) : np;
    if (r->bad || np > r->end - r->p || req > np) {
        r->bad = 1;
        return;
    }
    xx_buf_appendf(out, ", %u parameters (%u required): (", (unsigned)np, (unsigned)req);
    xx_buf_init(&name);
    for (i = 0; i < np && !r->bad; ++i) {
        if (i) xx_buf_append_str(out, ", ");
        if (i == req && (fl & FN_HAS_OPTIONAL_POSITIONAL)) xx_buf_append_char(out, '[');
        if (i == req && (fl & FN_HAS_OPTIONAL_NAMED)) xx_buf_append_char(out, '{');
        xx_buf_clear(&name);
        obj_ref(c, r, &name, 0, STYLE_BARE);
        obj_ref(c, r, out, 0, STYLE_SHORT);
        xx_buf_append_char(out, ' ');
        xx_buf_append(out, name.data, name.size);
    }
    xx_buf_free(&name);
    if (req < np) xx_buf_append_char(out, (fl & FN_HAS_OPTIONAL_NAMED) ? '}' : ']');
    xx_buf_append_char(out, ')');
    if (fl & FN_HAS_PARAMETER_FLAGS) {
        uint32_t k = rd_pk(r);
        if (r->bad || k > r->end - r->p) {
            r->bad = 1;
            return;
        }
        xx_buf_append_str(out, ", parameter flags [");
        for (i = 0; i < k && !r->bad; ++i) xx_buf_appendf(out, i ? ", 0x%x" : "0x%x", (unsigned)rd_pk(r));
        xx_buf_append_char(out, ']');
    }
    xx_buf_append_str(out, " => ");
    obj_ref(c, r, out, 0, STYLE_SHORT);
    if (fl & FN_HAS_ANNOTATIONS) xx_buf_appendf(out, ", annotations @%u", (unsigned)rd_pk(r));
    xx_buf_append_char(out, '\n');
}

static void put_code_flags(xx_buf_t *out, uint32_t fl, int closure)
{
    static const char *const code_names[9] = {"exceptions", "source-positions", "nullable-fields", "closures", "parameter-flags", "forwarding-stub",
                                              "default-type-args", "local-variables", "recorded-coverage"};
    static const char *const closure_names[6] = {"exceptions", "source-positions", "local-variables", "bit3", "bit4", "recorded-coverage"};
    const char *const *names = closure ? closure_names : code_names;
    uint32_t n = closure ? 6u : 9u, i, any = 0;
    xx_buf_appendf(out, "flags 0x%x", (unsigned)fl);
    for (i = 0; i < n; ++i) {
        if (fl & (1u << i)) {
            xx_buf_append_str(out, any ? ", " : " (");
            xx_buf_append_str(out, names[i]);
            any = 1;
        }
    }
    if (fl >> n) xx_buf_append_str(out, any ? ", unknown bits" : " (unknown bits");
    if (any || (fl >> n)) xx_buf_append_char(out, ')');
}

static int read_code(dart_list *L, dart_rd *r, uint32_t index)
{
    dart_comp *c = L->c;
    xx_buf_t *out = L->out;
    size_t at = r->p;
    uint32_t fl = rd_pk(r), nclos = 0, i;
    char what[48];

    xx_buf_appendf(out, "\ncode %u @0x%llx: ", (unsigned)index, (unsigned long long)at);
    put_code_flags(out, fl, 0);
    xx_buf_append_char(out, '\n');
    if (fl & CODE_HAS_PARAMETER_FLAGS) {
        uint32_t k = rd_pk(r);
        if (r->bad || k > r->end - r->p) return 0;
        xx_buf_append_str(out, "  ; parameter flags [");
        for (i = 0; i < k && !r->bad; ++i) xx_buf_appendf(out, i ? ", 0x%x" : "0x%x", (unsigned)rd_pk(r));
        xx_buf_append_str(out, "]\n");
    }
    if (fl & CODE_HAS_FORWARDING_STUB) xx_buf_appendf(out, "  ; forwarding stub target CP#%u\n", (unsigned)rd_pk(r));
    if (fl & CODE_HAS_DEFAULT_TYPE_ARGS) xx_buf_appendf(out, "  ; default function type arguments CP#%u\n", (unsigned)rd_pk(r));
    if (fl & CODE_HAS_CLOSURES) {
        nclos = rd_pk(r);
        if (r->bad || nclos > r->end - r->p) return 0;
        for (i = 0; i < nclos && !r->bad; ++i) read_closure_decl(L, r, i);
    }
    if (r->bad || !read_pool(L, r)) return 0;
    if (!read_bytecode(L, r, "code")) return 0;
    if (fl & CODE_HAS_EXCEPTIONS) read_exceptions(L, r);
    if (fl & CODE_HAS_SOURCE_POSITIONS) xx_buf_appendf(out, "  ; source positions @%u\n", (unsigned)rd_pk(r));
    if (fl & CODE_HAS_LOCAL_VARIABLES) xx_buf_appendf(out, "  ; local variables @%u\n", (unsigned)rd_pk(r));
    if (fl & CODE_HAS_RECORDED_COVERAGE) xx_buf_appendf(out, "  ; recorded coverage @%u\n", (unsigned)rd_pk(r));
    if (fl & CODE_HAS_NULLABLE_FIELDS) {
        xx_buf_append_str(out, "  ; nullable fields ");
        obj_list(c, r, out, 0, "[", "]\n", STYLE_FULL);
    }
    for (i = 0; i < nclos && !r->bad; ++i) {
        uint32_t cf = rd_pk(r);
        xx_buf_appendf(out, "\ncode %u closure %u: ", (unsigned)index, (unsigned)i);
        put_code_flags(out, cf, 1);
        xx_buf_append_char(out, '\n');
        if (cf & CLOSURE_CODE_HAS_EXTRA) xx_buf_appendf(out, "  ; extra %u\n", (unsigned)rd_pk(r));
        snprintf(what, sizeof(what), "closure %u", (unsigned)i);
        if (r->bad || !read_bytecode(L, r, what)) return 0;
        if (cf & CLOSURE_CODE_HAS_EXCEPTIONS) read_exceptions(L, r);
        if (cf & CLOSURE_CODE_HAS_SOURCE_POSITIONS) xx_buf_appendf(out, "  ; source positions @%u\n", (unsigned)rd_pk(r));
        if (cf & CLOSURE_CODE_HAS_LOCAL_VARIABLES) xx_buf_appendf(out, "  ; local variables @%u\n", (unsigned)rd_pk(r));
        if (cf & CLOSURE_CODE_HAS_RECORDED_COVERAGE) xx_buf_appendf(out, "  ; recorded coverage @%u\n", (unsigned)rd_pk(r));
    }
    return !r->bad;
}

static void put_stats(dart_list *L)
{
    dart_comp *c = L->c;
    xx_buf_t *out = L->out;
    uint32_t i;
#define SEC_SIZE(s) ((unsigned long long)(c->end[s] - c->off[s]))
    xx_buf_append_str(out, "\nBytecode size statistics:\n");
    xx_buf_appendf(out, "  %-21s%llu\n", "Bytecode component:", (unsigned long long)c->size);
    xx_buf_appendf(out, "   - %-18s%llu   (count: %u)\n", "object table:", SEC_SIZE(SEC_OBJECTS), (unsigned)c->nobj);
    for (i = 0; i < DART_OBJ_KINDS; ++i)
        xx_buf_appendf(out, "       - %-40s:%14llu  (count: %8llu)\n", dart_obj_names[i], (unsigned long long)c->kind_size[i],
                       (unsigned long long)c->kind_count[i]);
    xx_buf_appendf(out, "   - %-18s%llu\n", "string table:", SEC_SIZE(SEC_STRINGS));
    xx_buf_appendf(out, "  %-21s%llu\n", "Libraries:", SEC_SIZE(SEC_LIBRARY_INDEX) + SEC_SIZE(SEC_LIBRARIES));
    xx_buf_appendf(out, "  %-21s%llu\n", "Classes:", SEC_SIZE(SEC_CLASSES));
    xx_buf_appendf(out, "  %-21s%llu\n", "Members:", SEC_SIZE(SEC_MEMBERS));
    xx_buf_appendf(out, "  %-21s%llu\n", "Source positions:", SEC_SIZE(SEC_SOURCE_POSITIONS));
    xx_buf_appendf(out, "  %-21s%llu\n", "Source files:", SEC_SIZE(SEC_SOURCE_FILES));
    xx_buf_appendf(out, "  %-21s%llu\n", "Line starts:", SEC_SIZE(SEC_LINE_STARTS));
    xx_buf_appendf(out, "  %-21s%llu\n", "Local variables:", SEC_SIZE(SEC_LOCAL_VARIABLES));
    xx_buf_appendf(out, "  %-21s%llu\n", "Recorded coverage:", SEC_SIZE(SEC_RECORDED_COVERAGE));
    xx_buf_appendf(out, "  %-21s%llu\n", "Annotations:", SEC_SIZE(SEC_ANNOTATIONS));
    xx_buf_appendf(out, "  %-21s%llu\n", "Code:", SEC_SIZE(SEC_CODES));
    xx_buf_appendf(out, "   - %-18s%llu\n", "constant pool:", (unsigned long long)c->pool_size);
    for (i = 0; i < DART_CP_TAGS; ++i)
        xx_buf_appendf(out, "       - %-40s:%14llu  (count: %8llu)\n", dart_cp_names[i], (unsigned long long)c->cp_size[i],
                       (unsigned long long)c->cp_count[i]);
    xx_buf_appendf(out, "   - %-18s%llu\n", "instructions:", (unsigned long long)c->insn_size);
#undef SEC_SIZE
}

xxbyte_status xxbyte_dart_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    dart_comp c;
    dart_list L;
    xxbyte_status st;
    uint32_t i;
    dart_rd r;

    if (data == NULL) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    if (mode != XXBYTE_MODE_AUTO && mode != XXBYTE_DART_MODE_DBC3) return XXBYTE_STATUS_UNSUPPORTED_MODE;
    st = comp_open(&c, data, size);
    if (st != XXBYTE_STATUS_OK) {
        if (st == XXBYTE_STATUS_UNSUPPORTED_FORMAT)
            xx_buf_appendf(out, "; Dart bytecode component, format version %u: not supported (format 3 only)\n", (unsigned)c.version);
        xx_mem_free(c.obj_off);
        return st;
    }
    memset(&L, 0, sizeof(L));
    L.c = &c;
    L.flags = listing_flags;
    L.out = out;
    xx_buf_init(&L.pool.text);

    xx_buf_appendf(out, "; Dart bytecode component, format version %u (dart2bytecode, Dart SDK 3.14), %llu bytes\n", (unsigned)c.version,
                   (unsigned long long)size);
    xx_buf_append_str(out, "; section             count      offset        size\n");
    for (i = 0; i < DART_SECTIONS; ++i)
        xx_buf_appendf(out, ";   %-18s%6u  0x%08x  %10llu\n", dart_section_names[i], (unsigned)c.count[i], (unsigned)c.off[i],
                       (unsigned long long)(c.end[i] - c.off[i]));

    xx_buf_appendf(out, "\n; string table: %u one-byte, %u two-byte strings\n", (unsigned)c.n1, (unsigned)c.n2);
    for (i = 0; i < c.n1 + c.n2; ++i) {
        xx_buf_appendf(out, ";   S%u%s ", (unsigned)i, i < c.n1 ? "" : " (UTF-16)");
        put_string_n(&c, i, out, 1, 0);
        xx_buf_append_char(out, '\n');
    }

    xx_buf_appendf(out, "\n; object table: %u entries, %llu bytes of contents\n", (unsigned)c.nobj, (unsigned long long)c.obj_csize);
    for (i = 0; i < c.nobj; ++i) {
        size_t a = c.obj_base + c.obj_off[i], b = c.obj_base + (i + 1u < c.nobj ? c.obj_off[i + 1u] : c.obj_csize);
        uint32_t h, kind;
        r.d = data;
        r.p = a;
        r.end = b;
        r.bad = 0;
        h = rd_pk(&r);
        kind = (h >> 1) & 0xFu;
        if (r.bad || kind >= DART_OBJ_KINDS || (h & 1u)) {
            xx_buf_appendf(out, ";   #%u <bad header>\n", (unsigned)i);
            c.bad = 1;
            continue;
        }
        c.kind_size[kind] += b - a;
        c.kind_count[kind] += 1;
        xx_buf_appendf(out, ";   #%u %s", (unsigned)i, dart_obj_names[kind]);
        if (h >> 5) xx_buf_appendf(out, "/%u", (unsigned)(h >> 5));
        xx_buf_append_char(out, ' ');
        c.ref_depth = 0;
        obj_body(&c, &r, h, out, 0, STYLE_FULL);
        if (r.bad || r.p != b) {
            xx_buf_append_str(out, "  ; <malformed entry>");
            c.bad = 1;
        }
        xx_buf_append_char(out, '\n');
    }

    r.d = data;
    r.p = c.off[SEC_MAIN];
    r.end = c.end[SEC_MAIN];
    r.bad = 0;
    if (r.p < r.end) {
        xx_buf_append_str(out, "\n; main: ");
        obj_ref(&c, &r, out, 0, STYLE_FULL);
        xx_buf_append_char(out, '\n');
    }

    r.p = c.off[SEC_CODES];
    r.end = c.end[SEC_CODES];
    r.bad = 0;
    for (i = 0; r.p < r.end; ++i) {
        if (!read_code(&L, &r, i)) {
            xx_buf_appendf(out, "  ; <malformed code at 0x%llx>\n", (unsigned long long)r.p);
            c.bad = 1;
            break;
        }
    }
    if (!c.bad && i != c.count[SEC_CODES]) xx_buf_appendf(out, "; note: %u codes, the header says %u\n", (unsigned)i, (unsigned)c.count[SEC_CODES]);
    put_stats(&L);
    if (c.bad) xx_buf_append_str(out, "; the component is malformed: the listing and statistics are partial\n");

    xx_buf_free(&L.pool.text);
    xx_mem_free(L.pool.e);
    xx_mem_free(c.obj_off);
    if (!xx_buf_ok(out)) return XXBYTE_STATUS_OUT_OF_MEMORY;
    return c.bad ? XXBYTE_STATUS_INVALID_INSTRUCTION : XXBYTE_STATUS_OK;
}

#endif
