/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Move module and script files (CompiledModule / CompiledScript, binary
 * format versions 1..5): the deserializer and the bounds checker, with the
 * checks, their order and the StatusCode of each failure as the Diem/Move
 * move-binary-format crate has them (mv-binary-format 0.3.2, Apache-2.0,
 * read for facts; deserializer.rs, check_bounds.rs), then the listing
 * documented in xxbyte_move.h.
 */

#include "xxbyte_move_internal.h"

#if XXBYTE_USE_MOVE

#include "xxbyte/xxbyte_xxfc.h"

#include <xxfclib/memory/xx_memory.h>

/* ---- growable arrays ---- */

typedef struct mv_vec {
    unsigned char *data;
    size_t count, cap, elem;
} mv_vec;

static void mv_vec_init(mv_vec *v, size_t elem)
{
    v->data = NULL;
    v->count = 0;
    v->cap = 0;
    v->elem = elem;
}

static void mv_vec_free(mv_vec *v)
{
    xx_mem_free(v->data);
    v->data = NULL;
    v->count = v->cap = 0;
}

static void *mv_vec_push(mv_vec *v)
{
    void *e;
    if (v->count == v->cap) {
        size_t cap = v->cap ? v->cap * 2u : 16u;
        unsigned char *d;
        if (cap > ((size_t)-1) / v->elem) {
            return NULL;
        }
        d = (unsigned char *)xx_mem_realloc(v->data, cap * v->elem);
        if (d == NULL) {
            return NULL;
        }
        v->data = d;
        v->cap = cap;
    }
    e = v->data + v->count * v->elem;
    memset(e, 0, v->elem);
    ++v->count;
    return e;
}

#define MV_AT(v, T, i) ((T *)(void *)((v).data + (size_t)(i) * sizeof(T)))

/* ---- model ---- */

enum { T_BOOL = 1, T_U8, T_U64, T_U128, T_ADDRESS, T_REFERENCE, T_MUTREF, T_STRUCT, T_TYPEPARAM, T_VECTOR, T_STRUCTINST, T_SIGNER };

typedef struct mv_node {
    uint8_t kind;
    uint32_t value;  /* struct handle or type parameter index */
    uint32_t nchild; /* direct children (StructInstantiation arguments) */
    uint32_t end;    /* one past the last node of the subtree */
} mv_node;

typedef struct mv_mh {
    uint32_t address, name;
} mv_mh;

typedef struct mv_tparam {
    uint8_t constraints, phantom;
} mv_tparam;

typedef struct mv_sh {
    uint32_t module, name;
    uint8_t abilities;
    uint32_t tp_start, tp_count; /* mv_tparam pool */
} mv_sh;

typedef struct mv_fh {
    uint32_t module, name, params, ret;
    uint32_t tp_start, tp_count; /* ability pool */
} mv_fh;

typedef struct mv_pair {
    uint32_t a, b;
} mv_pair;

typedef struct mv_sig {
    uint32_t start, count; /* root pool */
} mv_sig;

typedef struct mv_blob {
    const uint8_t *p;
    size_t len;
} mv_blob;

typedef struct mv_const {
    uint32_t type; /* node */
    mv_blob data;
} mv_const;

typedef struct mv_meta {
    mv_blob key, value;
} mv_meta;

typedef struct mv_field {
    uint32_t name, type;
} mv_field;

typedef struct mv_sdef {
    uint32_t handle;
    int native;
    uint32_t f_start, f_count;
} mv_sdef;

typedef struct mv_code {
    uint32_t locals;
    uint32_t start, count; /* bytecode pool */
} mv_code;

typedef struct mv_fdef {
    uint32_t function;
    uint8_t visibility; /* 0 private, 1 public, 3 friend */
    uint8_t is_entry;
    uint32_t acq_start, acq_count; /* u32 pool */
    int has_code;
    mv_code code;
} mv_fdef;

typedef struct mv_unit {
    int script;
    uint32_t version;
    size_t addr_len;
    uint32_t self_idx;
    mv_vec nodes, roots, abil, tparams, u32s, fields, bytecodes;
    mv_vec mh, sh, fh, fieldh, friends, sdi, fni, fdi, sigs, idents, addrs, consts, meta, sdefs, fdefs;
    /* script */
    uint32_t s_tp_start, s_tp_count, s_params;
    mv_code s_code;
} mv_unit;

static void mv_unit_init(mv_unit *u, int script, size_t addr_len)
{
    memset(u, 0, sizeof(*u));
    u->script = script;
    u->addr_len = addr_len;
    mv_vec_init(&u->nodes, sizeof(mv_node));
    mv_vec_init(&u->roots, sizeof(uint32_t));
    mv_vec_init(&u->abil, sizeof(uint8_t));
    mv_vec_init(&u->tparams, sizeof(mv_tparam));
    mv_vec_init(&u->u32s, sizeof(uint32_t));
    mv_vec_init(&u->fields, sizeof(mv_field));
    mv_vec_init(&u->bytecodes, sizeof(mv_bytecode));
    mv_vec_init(&u->mh, sizeof(mv_mh));
    mv_vec_init(&u->sh, sizeof(mv_sh));
    mv_vec_init(&u->fh, sizeof(mv_fh));
    mv_vec_init(&u->fieldh, sizeof(mv_pair));
    mv_vec_init(&u->friends, sizeof(mv_mh));
    mv_vec_init(&u->sdi, sizeof(mv_pair));
    mv_vec_init(&u->fni, sizeof(mv_pair));
    mv_vec_init(&u->fdi, sizeof(mv_pair));
    mv_vec_init(&u->sigs, sizeof(mv_sig));
    mv_vec_init(&u->idents, sizeof(mv_blob));
    mv_vec_init(&u->addrs, sizeof(mv_blob));
    mv_vec_init(&u->consts, sizeof(mv_const));
    mv_vec_init(&u->meta, sizeof(mv_meta));
    mv_vec_init(&u->sdefs, sizeof(mv_sdef));
    mv_vec_init(&u->fdefs, sizeof(mv_fdef));
}

static void mv_unit_free(mv_unit *u)
{
    mv_vec *all[] = {&u->nodes, &u->roots,  &u->abil, &u->tparams, &u->u32s,   &u->fields, &u->bytecodes, &u->mh,
                     &u->sh,    &u->fh,     &u->fieldh, &u->friends, &u->sdi,  &u->fni,    &u->fdi,       &u->sigs,
                     &u->idents, &u->addrs, &u->consts, &u->meta,  &u->sdefs, &u->fdefs};
    size_t i;
    for (i = 0; i < sizeof(all) / sizeof(all[0]); ++i) {
        mv_vec_free(all[i]);
    }
}

/* ---- cursor ---- */

typedef struct mv_cur {
    const uint8_t *p;
    size_t size, pos;
    uint32_t version;
} mv_cur;

static mv_status mv_u8(mv_cur *c, uint8_t *v)
{
    if (c->pos >= c->size) {
        return MV_MALFORMED;
    }
    *v = c->p[c->pos++];
    return MV_OK;
}

static mv_status mv_uleb(mv_cur *c, uint64_t max, uint64_t *value)
{
    uint64_t v = 0;
    unsigned shift = 0;

    while (c->pos < c->size) {
        uint8_t byte = c->p[c->pos++];
        uint64_t cur = byte & 0x7Fu;
        if (((cur << shift) >> shift) != cur) {
            return MV_MALFORMED;
        }
        v |= cur << shift;
        if ((byte & 0x80u) == 0) {
            if (shift > 0 && cur == 0) {
                return MV_MALFORMED;
            }
            if (v > max) {
                return MV_MALFORMED;
            }
            *value = v;
            return MV_OK;
        }
        shift += 7;
        if (shift > 64) {
            break;
        }
    }
    return MV_MALFORMED;
}

static mv_status mv_idx(mv_cur *c, uint32_t *v)
{
    uint64_t x = 0;
    mv_status st = mv_uleb(c, 65535u, &x);
    *v = (uint32_t)x;
    return st;
}

static mv_status mv_small(mv_cur *c, uint64_t max, uint32_t *v)
{
    uint64_t x = 0;
    mv_status st = mv_uleb(c, max, &x);
    *v = (uint32_t)x;
    return st;
}

#define TRY(x)                \
    do {                      \
        mv_status st_ = (x);  \
        if (st_ != MV_OK) {   \
            return st_;       \
        }                     \
    } while (0)

#define PUSH(var, vec)              \
    do {                            \
        (var) = mv_vec_push(&(vec)); \
        if ((var) == NULL) {        \
            return MV_OUT_OF_MEMORY; \
        }                           \
    } while (0)

/* ---- signature tokens ---- */

typedef struct mv_build {
    int saturated;
    uint32_t need; /* remaining children of a constructor */
    uint32_t node;
} mv_build;

static mv_status mv_read_next(mv_unit *u, mv_cur *c, mv_build *b)
{
    uint8_t byte = 0;
    mv_node *n;
    uint32_t index = (uint32_t)u->nodes.count;
    uint64_t x = 0;

    if (mv_u8(c, &byte) != MV_OK) {
        return MV_MALFORMED;
    }
    if (byte < T_BOOL || byte > T_SIGNER) {
        return MV_UNKNOWN_SERIALIZED_TYPE;
    }
    PUSH(n, u->nodes);
    n->kind = byte;
    n->end = index + 1u;
    b->node = index;
    b->saturated = 1;
    b->need = 0;
    switch (byte) {
        case T_VECTOR:
        case T_REFERENCE:
        case T_MUTREF:
            b->saturated = 0;
            b->need = 1;
            n->nchild = 1;
            break;
        case T_STRUCT:
            TRY(mv_uleb(c, 65535u, &x));
            MV_AT(u->nodes, mv_node, index)->value = (uint32_t)x;
            break;
        case T_STRUCTINST: {
            uint64_t arity = 0;
            TRY(mv_uleb(c, 65535u, &x));
            TRY(mv_uleb(c, 255u, &arity));
            n = MV_AT(u->nodes, mv_node, index);
            n->value = (uint32_t)x;
            /* the crate saturates after max(arity, 1) arguments */
            n->nchild = arity == 0 ? 1u : (uint32_t)arity;
            b->saturated = 0;
            b->need = n->nchild;
            break;
        }
        case T_TYPEPARAM:
            TRY(mv_uleb(c, 65536u, &x));
            if (x > 65535u) {
                return MV_UNKNOWN_INVARIANT_VIOLATION_ERROR; /* u64 -> u16 conversion */
            }
            MV_AT(u->nodes, mv_node, index)->value = (uint32_t)x;
            break;
        default:
            break;
    }
    return MV_OK;
}

/* load_signature_token: appends the token's nodes; *root is its first node. */
static mv_status mv_token(mv_unit *u, mv_cur *c, uint32_t *root)
{
    mv_build stack[260];
    size_t sp = 0;
    mv_build b;

    memset(&b, 0, sizeof(b));
    TRY(mv_read_next(u, c, &b));
    *root = b.node;
    if (b.saturated) {
        return MV_OK;
    }
    stack[sp++] = b;
    for (;;) {
        if (sp > 256u) {
            return MV_MALFORMED;
        }
        if (stack[sp - 1u].saturated) {
            --sp;
            if (sp == 0) {
                return MV_OK;
            }
            if (--stack[sp - 1u].need == 0) {
                stack[sp - 1u].saturated = 1;
                MV_AT(u->nodes, mv_node, stack[sp - 1u].node)->end = (uint32_t)u->nodes.count;
            }
        } else {
            TRY(mv_read_next(u, c, &stack[sp]));
            ++sp;
        }
    }
}

/* ---- abilities ---- */

enum { POS_FUNCTION_TP, POS_STRUCT_TP, POS_STRUCT_HANDLE };

static mv_status mv_ability(mv_cur *c, int pos, uint8_t *out)
{
    if (c->version < 2u) {
        uint8_t byte = 0;
        uint8_t set = 0;
        if (mv_u8(c, &byte) != MV_OK) {
            return MV_MALFORMED;
        }
        if (pos == POS_STRUCT_HANDLE) {
            if (byte == 1) {
                *out = 0x4 | 0x8;
            } else if (byte == 2) {
                *out = 0x4 | 0x1 | 0x2;
            } else {
                return MV_UNKNOWN_ABILITY;
            }
            return MV_OK;
        }
        if (byte == 1) {
            set = 0;
        } else if (byte == 2) {
            set = 0x1 | 0x2;
        } else if (byte == 3) {
            set = 0x8;
        } else {
            return MV_UNKNOWN_ABILITY;
        }
        *out = (uint8_t)(pos == POS_FUNCTION_TP ? (set | 0x4) : set);
        return MV_OK;
    } else {
        uint64_t x = 0;
        TRY(mv_uleb(c, 0xFu, &x));
        *out = (uint8_t)x;
        return MV_OK;
    }
}

static mv_status mv_ability_sets(mv_unit *u, mv_cur *c, uint32_t *start, uint32_t *count)
{
    uint32_t n = 0, i;
    TRY(mv_small(c, 255u, &n));
    *start = (uint32_t)u->abil.count;
    *count = n;
    for (i = 0; i < n; ++i) {
        uint8_t *a;
        uint8_t set = 0;
        TRY(mv_ability(c, POS_FUNCTION_TP, &set));
        PUSH(a, u->abil);
        *a = set;
    }
    return MV_OK;
}

/* ---- code ---- */

static mv_status mv_code_unit(mv_unit *u, mv_cur *c, mv_code *code)
{
    uint32_t count = 0;

    TRY(mv_idx(c, &code->locals));
    TRY(mv_small(c, 65535u, &count));
    code->start = (uint32_t)u->bytecodes.count;
    code->count = 0;
    while (code->count < count) {
        mv_bytecode bc;
        mv_bytecode *slot;
        size_t used = 0;
        int eof = 0;
        mv_status st = xxbyte_move_read_bytecode(c->version, c->p + c->pos, c->size - c->pos, &used, &bc, &eof);
        if (st != MV_OK) {
            return st;
        }
        c->pos += used;
        PUSH(slot, u->bytecodes);
        *slot = bc;
        ++code->count;
    }
    return MV_OK;
}

/* ---- tables ---- */

enum {
    TT_MODULE_HANDLES = 1,
    TT_STRUCT_HANDLES = 2,
    TT_FUNCTION_HANDLES = 3,
    TT_FUNCTION_INST = 4,
    TT_SIGNATURES = 5,
    TT_CONSTANT_POOL = 6,
    TT_IDENTIFIERS = 7,
    TT_ADDRESS_IDENTIFIERS = 8,
    TT_STRUCT_DEFS = 0xA,
    TT_STRUCT_DEF_INST = 0xB,
    TT_FUNCTION_DEFS = 0xC,
    TT_FIELD_HANDLE = 0xD,
    TT_FIELD_INST = 0xE,
    TT_FRIEND_DECLS = 0xF,
    TT_METADATA = 0x10
};

typedef struct mv_table {
    uint8_t kind;
    uint32_t offset, count;
} mv_table;

static int mv_ident_valid(const uint8_t *p, size_t n)
{
    size_t i;
    if (n == 6 && memcmp(p, "<SELF>", 6) == 0) {
        return 1;
    }
    if (n == 0) {
        return 0;
    }
    if (!((p[0] >= 'a' && p[0] <= 'z') || (p[0] >= 'A' && p[0] <= 'Z') || (p[0] == '_' && n > 1))) {
        return 0;
    }
    for (i = 1; i < n; ++i) {
        uint8_t ch = p[i];
        if (!(ch == '_' || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9'))) {
            return 0;
        }
    }
    return 1;
}

static mv_status mv_blob_read(mv_cur *c, uint64_t max, mv_blob *b)
{
    uint64_t n = 0;
    TRY(mv_uleb(c, max, &n));
    if (c->size - c->pos < n) {
        return MV_MALFORMED;
    }
    b->p = c->p + c->pos;
    b->len = (size_t)n;
    c->pos += (size_t)n;
    return MV_OK;
}

static mv_status mv_load_mh(mv_cur *c, mv_vec *v)
{
    while (c->pos < c->size) {
        mv_mh *m;
        uint32_t a = 0, n = 0;
        TRY(mv_idx(c, &a));
        TRY(mv_idx(c, &n));
        PUSH(m, *v);
        m->address = a;
        m->name = n;
    }
    return MV_OK;
}

static mv_status mv_load_pairs(mv_cur *c, mv_vec *v, uint64_t max_b)
{
    while (c->pos < c->size) {
        mv_pair *m;
        uint32_t a = 0, b = 0;
        TRY(mv_idx(c, &a));
        TRY(mv_small(c, max_b, &b));
        PUSH(m, *v);
        m->a = a;
        m->b = b;
    }
    return MV_OK;
}

static mv_status mv_load_common(mv_unit *u, mv_cur *c, uint8_t kind)
{
    switch (kind) {
        case TT_MODULE_HANDLES:
            return mv_load_mh(c, &u->mh);
        case TT_STRUCT_HANDLES:
            while (c->pos < c->size) {
                mv_sh h;
                mv_sh *slot;
                uint32_t n = 0, i;
                memset(&h, 0, sizeof(h));
                TRY(mv_idx(c, &h.module));
                TRY(mv_idx(c, &h.name));
                TRY(mv_ability(c, POS_STRUCT_HANDLE, &h.abilities));
                TRY(mv_small(c, 255u, &n));
                h.tp_start = (uint32_t)u->tparams.count;
                h.tp_count = n;
                for (i = 0; i < n; ++i) {
                    mv_tparam tp;
                    mv_tparam *t;
                    memset(&tp, 0, sizeof(tp));
                    TRY(mv_ability(c, POS_STRUCT_TP, &tp.constraints));
                    if (c->version >= 3u) {
                        uint32_t ph = 0;
                        TRY(mv_small(c, 1u, &ph));
                        tp.phantom = (uint8_t)ph;
                    }
                    PUSH(t, u->tparams);
                    *t = tp;
                }
                PUSH(slot, u->sh);
                *slot = h;
            }
            return MV_OK;
        case TT_FUNCTION_HANDLES:
            while (c->pos < c->size) {
                mv_fh h;
                mv_fh *slot;
                memset(&h, 0, sizeof(h));
                TRY(mv_idx(c, &h.module));
                TRY(mv_idx(c, &h.name));
                TRY(mv_idx(c, &h.params));
                TRY(mv_idx(c, &h.ret));
                TRY(mv_ability_sets(u, c, &h.tp_start, &h.tp_count));
                PUSH(slot, u->fh);
                *slot = h;
            }
            return MV_OK;
        case TT_FUNCTION_INST:
            return mv_load_pairs(c, &u->fni, 65535u);
        case TT_SIGNATURES:
            while (c->pos < c->size) {
                mv_sig s;
                mv_sig *slot;
                uint32_t n = 0, i;
                TRY(mv_small(c, 255u, &n));
                s.start = (uint32_t)u->roots.count;
                s.count = n;
                for (i = 0; i < n; ++i) {
                    uint32_t root = 0;
                    uint32_t *r;
                    TRY(mv_token(u, c, &root));
                    PUSH(r, u->roots);
                    *r = root;
                }
                PUSH(slot, u->sigs);
                *slot = s;
            }
            return MV_OK;
        case TT_CONSTANT_POOL:
            while (c->pos < c->size) {
                mv_const k;
                mv_const *slot;
                memset(&k, 0, sizeof(k));
                TRY(mv_token(u, c, &k.type));
                TRY(mv_blob_read(c, 65535u, &k.data));
                PUSH(slot, u->consts);
                *slot = k;
            }
            return MV_OK;
        case TT_METADATA:
            while (c->pos < c->size) {
                mv_meta m;
                mv_meta *slot;
                memset(&m, 0, sizeof(m));
                TRY(mv_blob_read(c, 1023u, &m.key));
                TRY(mv_blob_read(c, 65535u, &m.value));
                PUSH(slot, u->meta);
                *slot = m;
            }
            return MV_OK;
        case TT_IDENTIFIERS:
            while (c->pos < c->size) {
                mv_blob b;
                mv_blob *slot;
                memset(&b, 0, sizeof(b));
                TRY(mv_blob_read(c, 65535u, &b));
                if (!mv_ident_valid(b.p, b.len)) {
                    return MV_MALFORMED;
                }
                PUSH(slot, u->idents);
                *slot = b;
            }
            return MV_OK;
        case TT_ADDRESS_IDENTIFIERS: {
            size_t i;
            if (c->size % u->addr_len != 0) {
                return MV_MALFORMED;
            }
            for (i = 0; i < c->size / u->addr_len; ++i) {
                mv_blob *slot;
                PUSH(slot, u->addrs);
                slot->p = c->p + i * u->addr_len;
                slot->len = u->addr_len;
            }
            return MV_OK;
        }
        default:
            return MV_OK;
    }
}

static mv_status mv_function_def(mv_unit *u, mv_cur *c)
{
    mv_fdef f;
    mv_fdef *slot;
    uint8_t flags = 0, extra = 0;
    uint32_t n = 0, i;

    memset(&f, 0, sizeof(f));
    TRY(mv_idx(c, &f.function));
    if (mv_u8(c, &flags) != MV_OK) {
        return MV_MALFORMED;
    }
    if (c->version == 1u) {
        if ((flags & 1u) != 0) {
            flags ^= 1u;
            f.visibility = 1;
        }
        extra = flags;
    } else if (c->version < 5u) {
        if (flags == 2u) {
            f.visibility = 1;
            f.is_entry = 1;
        } else if (flags == 0 || flags == 1 || flags == 3) {
            f.visibility = flags;
        } else {
            return MV_MALFORMED;
        }
        if (mv_u8(c, &extra) != MV_OK) {
            return MV_MALFORMED;
        }
    } else {
        if (flags == 0 || flags == 1 || flags == 3) {
            f.visibility = flags;
        } else {
            return MV_MALFORMED;
        }
        if (mv_u8(c, &extra) != MV_OK) {
            return MV_MALFORMED;
        }
        if ((extra & 4u) != 0) {
            f.is_entry = 1;
            extra ^= 4u;
        }
    }
    TRY(mv_small(c, 255u, &n));
    f.acq_start = (uint32_t)u->u32s.count;
    f.acq_count = n;
    for (i = 0; i < n; ++i) {
        uint32_t v = 0;
        uint32_t *s;
        TRY(mv_idx(c, &v));
        PUSH(s, u->u32s);
        *s = v;
    }
    if ((extra & 2u) != 0) {
        extra ^= 2u;
    } else {
        f.has_code = 1;
        TRY(mv_code_unit(u, c, &f.code));
    }
    if (extra != 0) {
        return MV_INVALID_FLAG_BITS;
    }
    PUSH(slot, u->fdefs);
    *slot = f;
    return MV_OK;
}

static mv_status mv_load_module_table(mv_unit *u, mv_cur *c, uint8_t kind)
{
    switch (kind) {
        case TT_STRUCT_DEFS:
            while (c->pos < c->size) {
                mv_sdef d;
                mv_sdef *slot;
                uint8_t flag = 0;
                memset(&d, 0, sizeof(d));
                TRY(mv_idx(c, &d.handle));
                if (mv_u8(c, &flag) != MV_OK) {
                    return MV_MALFORMED;
                }
                if (flag == 1) {
                    d.native = 1;
                } else if (flag == 2) {
                    uint32_t n = 0, i;
                    TRY(mv_small(c, 255u, &n));
                    d.f_start = (uint32_t)u->fields.count;
                    d.f_count = n;
                    for (i = 0; i < n; ++i) {
                        mv_field fd;
                        mv_field *fs;
                        memset(&fd, 0, sizeof(fd));
                        TRY(mv_idx(c, &fd.name));
                        TRY(mv_token(u, c, &fd.type));
                        PUSH(fs, u->fields);
                        *fs = fd;
                    }
                } else {
                    return MV_UNKNOWN_NATIVE_STRUCT_FLAG;
                }
                PUSH(slot, u->sdefs);
                *slot = d;
            }
            return MV_OK;
        case TT_STRUCT_DEF_INST:
            return mv_load_pairs(c, &u->sdi, 65535u);
        case TT_FUNCTION_DEFS:
            while (c->pos < c->size) {
                TRY(mv_function_def(u, c));
            }
            return MV_OK;
        case TT_FIELD_HANDLE:
            return mv_load_pairs(c, &u->fieldh, 255u);
        case TT_FIELD_INST:
            return mv_load_pairs(c, &u->fdi, 65535u);
        case TT_FRIEND_DECLS:
            return mv_load_mh(c, &u->friends);
        default:
            return MV_OK;
    }
}

static int mv_is_common(uint8_t kind)
{
    return kind <= TT_ADDRESS_IDENTIFIERS || kind == TT_METADATA;
}

static mv_status mv_deserialize(mv_unit *u, const uint8_t *data, size_t size)
{
    mv_cur c;
    mv_table tables[255];
    uint32_t ntables = 0, i, j;
    uint32_t current = 0;
    uint32_t seen = 0;
    const uint8_t *content;
    uint32_t version;

    if (size < 4 || memcmp(data, "\xA1\x1C\xEB\x0B", 4) != 0) {
        return MV_BAD_MAGIC;
    }
    if (size < 8) {
        return MV_MALFORMED;
    }
    version = xxbyte_u32le(data + 4);
    if (version == 0 || version > XXBYTE_MOVE_VERSION_MAX) {
        return MV_UNKNOWN_VERSION;
    }
    u->version = version;
    c.p = data;
    c.size = size;
    c.pos = 8;
    c.version = version;
    TRY(mv_small(&c, 255u, &ntables));
    for (i = 0; i < ntables; ++i) {
        uint8_t kind = 0;
        uint64_t off = 0, cnt = 0;
        if (mv_u8(&c, &kind) != MV_OK) {
            return MV_MALFORMED;
        }
        TRY(mv_uleb(&c, 0xFFFFFFFFu, &off));
        TRY(mv_uleb(&c, 0xFFFFFFFFu, &cnt));
        if (kind == 0 || kind == 9 || kind > TT_METADATA) {
            return MV_UNKNOWN_TABLE_TYPE;
        }
        tables[i].kind = kind;
        tables[i].offset = (uint32_t)off;
        tables[i].count = (uint32_t)cnt;
    }
    /* stable sort by offset */
    for (i = 1; i < ntables; ++i) {
        mv_table t = tables[i];
        j = i;
        while (j > 0 && tables[j - 1u].offset > t.offset) {
            tables[j] = tables[j - 1u];
            --j;
        }
        tables[j] = t;
    }
    for (i = 0; i < ntables; ++i) {
        if (tables[i].offset != current || tables[i].count == 0) {
            return MV_BAD_HEADER_TABLE;
        }
        if (current > 0xFFFFFFFFu - tables[i].count) {
            return MV_BAD_HEADER_TABLE;
        }
        current += tables[i].count;
        if ((seen & (1u << tables[i].kind)) != 0) {
            return MV_DUPLICATE_TABLE;
        }
        seen |= 1u << tables[i].kind;
        if ((size_t)current > size) {
            return MV_BAD_HEADER_TABLE;
        }
    }
    if (c.size - c.pos < current) {
        return MV_MALFORMED;
    }
    content = data + c.pos;
    c.pos += current;
    /* trailer */
    if (u->script) {
        TRY(mv_ability_sets(u, &c, &u->s_tp_start, &u->s_tp_count));
        TRY(mv_idx(&c, &u->s_params));
        TRY(mv_code_unit(u, &c, &u->s_code));
    } else {
        TRY(mv_idx(&c, &u->self_idx));
    }
    /* common tables */
    for (i = 0; i < ntables; ++i) {
        mv_cur t;
        t.p = content + tables[i].offset;
        t.size = tables[i].count;
        t.pos = 0;
        t.version = version;
        if (tables[i].kind == TT_METADATA && version < 5u) {
            return MV_MALFORMED;
        }
        if (tables[i].kind == TT_FRIEND_DECLS && version < 2u) {
            return MV_MALFORMED;
        }
        if (mv_is_common(tables[i].kind)) {
            TRY(mv_load_common(u, &t, tables[i].kind));
        }
    }
    for (i = 0; i < ntables; ++i) {
        mv_cur t;
        if (mv_is_common(tables[i].kind)) {
            continue;
        }
        if (u->script) {
            return MV_MALFORMED;
        }
        t.p = content + tables[i].offset;
        t.size = tables[i].count;
        t.pos = 0;
        t.version = version;
        TRY(mv_load_module_table(u, &t, tables[i].kind));
    }
    return MV_OK;
}

/* ---- bounds checker ---- */

static mv_status mv_bound(uint32_t idx, size_t len)
{
    return (size_t)idx < len ? MV_OK : MV_INDEX_OUT_OF_BOUNDS;
}

static mv_status mv_check_type(const mv_unit *u, uint32_t root)
{
    const mv_node *r = MV_AT(u->nodes, mv_node, root);
    uint32_t i;
    for (i = root; i < r->end; ++i) {
        const mv_node *n = MV_AT(u->nodes, mv_node, i);
        if (n->kind == T_STRUCT || n->kind == T_STRUCTINST) {
            const mv_sh *sh;
            TRY(mv_bound(n->value, u->sh.count));
            sh = MV_AT(u->sh, mv_sh, n->value);
            if (n->kind == T_STRUCT ? sh->tp_count != 0 : sh->tp_count != n->nchild) {
                return MV_NUMBER_OF_TYPE_ARGUMENTS_MISMATCH;
            }
        }
    }
    return MV_OK;
}

static mv_status mv_check_tparam(const mv_unit *u, uint32_t root, uint32_t count)
{
    const mv_node *r = MV_AT(u->nodes, mv_node, root);
    uint32_t i;
    for (i = root; i < r->end; ++i) {
        const mv_node *n = MV_AT(u->nodes, mv_node, i);
        if (n->kind == T_TYPEPARAM && n->value >= count) {
            return MV_INDEX_OUT_OF_BOUNDS;
        }
    }
    return MV_OK;
}

/* check_type_parameter over every token of signature sig_idx, if it exists. */
static mv_status mv_check_sig_tparams(const mv_unit *u, uint32_t sig_idx, uint32_t count)
{
    const mv_sig *s;
    uint32_t i;
    if ((size_t)sig_idx >= u->sigs.count) {
        return MV_OK;
    }
    s = MV_AT(u->sigs, mv_sig, sig_idx);
    for (i = 0; i < s->count; ++i) {
        TRY(mv_check_tparam(u, *MV_AT(u->roots, uint32_t, s->start + i), count));
    }
    return MV_OK;
}

static mv_status mv_check_mh(const mv_unit *u, const mv_mh *m)
{
    TRY(mv_bound(m->address, u->addrs.count));
    return mv_bound(m->name, u->idents.count);
}

static mv_status mv_check_code(const mv_unit *u, const mv_code *code, uint32_t tp_count, uint32_t params_sig)
{
    const mv_sig *locals;
    size_t locals_count;
    uint32_t i;

    TRY(mv_bound(code->locals, u->sigs.count));
    locals = MV_AT(u->sigs, mv_sig, code->locals);
    locals_count = (size_t)locals->count + MV_AT(u->sigs, mv_sig, params_sig)->count;
    for (i = 0; i < locals->count; ++i) {
        TRY(mv_check_tparam(u, *MV_AT(u->roots, uint32_t, locals->start + i), tp_count));
    }
    for (i = 0; i < code->count; ++i) {
        const mv_bytecode *bc = MV_AT(u->bytecodes, mv_bytecode, code->start + i);
        uint32_t idx = (uint32_t)bc->a;
        switch (bc->op) {
            case 0x07: /* LdConst */
                TRY(mv_bound(idx, u->consts.count));
                break;
            case 0x0F:
            case 0x10: /* field handles */
                if (!u->script) {
                    TRY(mv_bound(idx, u->fieldh.count));
                }
                break;
            case 0x36:
            case 0x37: /* field instantiations */
                if (!u->script) {
                    TRY(mv_bound(idx, u->fdi.count));
                    TRY(mv_check_sig_tparams(u, MV_AT(u->fdi, mv_pair, idx)->b, tp_count));
                }
                break;
            case 0x11: /* Call */
                TRY(mv_bound(idx, u->fh.count));
                break;
            case 0x38: /* CallGeneric */
                TRY(mv_bound(idx, u->fni.count));
                TRY(mv_check_sig_tparams(u, MV_AT(u->fni, mv_pair, idx)->b, tp_count));
                break;
            case 0x12:
            case 0x13:
            case 0x29:
            case 0x2A:
            case 0x2B:
            case 0x2C:
            case 0x2D: /* struct definitions */
                if (!u->script) {
                    TRY(mv_bound(idx, u->sdefs.count));
                }
                break;
            case 0x39:
            case 0x3A:
            case 0x3B:
            case 0x3C:
            case 0x3D:
            case 0x3E:
            case 0x3F: /* struct instantiations */
                if (!u->script) {
                    TRY(mv_bound(idx, u->sdi.count));
                    TRY(mv_check_sig_tparams(u, MV_AT(u->sdi, mv_pair, idx)->b, tp_count));
                }
                break;
            case 0x03:
            case 0x04:
            case 0x05: /* branches */
                if ((size_t)idx >= code->count) {
                    return MV_INDEX_OUT_OF_BOUNDS;
                }
                break;
            case 0x0A:
            case 0x0B:
            case 0x0C:
            case 0x0D:
            case 0x0E: /* locals */
                if ((size_t)idx >= locals_count) {
                    return MV_INDEX_OUT_OF_BOUNDS;
                }
                break;
            default:
                if (bc->op >= 0x40 && bc->op <= 0x47) {
                    TRY(mv_bound(idx, u->sigs.count));
                    TRY(mv_check_sig_tparams(u, idx, tp_count));
                }
                break;
        }
    }
    return MV_OK;
}

static mv_status mv_bounds(const mv_unit *u)
{
    size_t i;
    uint32_t k;

    if (!u->script && u->mh.count == 0) {
        return MV_NO_MODULE_HANDLES;
    }
    for (i = 0; i < u->sigs.count; ++i) {
        const mv_sig *s = MV_AT(u->sigs, mv_sig, i);
        for (k = 0; k < s->count; ++k) {
            TRY(mv_check_type(u, *MV_AT(u->roots, uint32_t, s->start + k)));
        }
    }
    for (i = 0; i < u->consts.count; ++i) {
        TRY(mv_check_type(u, MV_AT(u->consts, mv_const, i)->type));
    }
    for (i = 0; i < u->mh.count; ++i) {
        TRY(mv_check_mh(u, MV_AT(u->mh, mv_mh, i)));
    }
    if (!u->script) {
        TRY(mv_bound(u->self_idx, u->mh.count));
    }
    for (i = 0; i < u->sh.count; ++i) {
        const mv_sh *h = MV_AT(u->sh, mv_sh, i);
        TRY(mv_bound(h->module, u->mh.count));
        TRY(mv_bound(h->name, u->idents.count));
    }
    for (i = 0; i < u->fh.count; ++i) {
        const mv_fh *h = MV_AT(u->fh, mv_fh, i);
        TRY(mv_bound(h->module, u->mh.count));
        TRY(mv_bound(h->name, u->idents.count));
        TRY(mv_bound(h->params, u->sigs.count));
        TRY(mv_bound(h->ret, u->sigs.count));
        TRY(mv_check_sig_tparams(u, h->params, h->tp_count));
        TRY(mv_check_sig_tparams(u, h->ret, h->tp_count));
    }
    for (i = 0; i < u->fieldh.count; ++i) {
        const mv_pair *f = MV_AT(u->fieldh, mv_pair, i);
        const mv_sdef *d;
        TRY(mv_bound(f->a, u->sdefs.count));
        d = MV_AT(u->sdefs, mv_sdef, f->a);
        if (f->b >= (d->native ? 0u : d->f_count)) {
            return MV_INDEX_OUT_OF_BOUNDS;
        }
    }
    for (i = 0; i < u->friends.count; ++i) {
        TRY(mv_check_mh(u, MV_AT(u->friends, mv_mh, i)));
    }
    for (i = 0; i < u->sdi.count; ++i) {
        const mv_pair *p = MV_AT(u->sdi, mv_pair, i);
        TRY(mv_bound(p->a, u->sdefs.count));
        TRY(mv_bound(p->b, u->sigs.count));
    }
    for (i = 0; i < u->fni.count; ++i) {
        const mv_pair *p = MV_AT(u->fni, mv_pair, i);
        TRY(mv_bound(p->a, u->fh.count));
        TRY(mv_bound(p->b, u->sigs.count));
    }
    for (i = 0; i < u->fdi.count; ++i) {
        const mv_pair *p = MV_AT(u->fdi, mv_pair, i);
        TRY(mv_bound(p->a, u->fieldh.count));
        TRY(mv_bound(p->b, u->sigs.count));
    }
    for (i = 0; i < u->sdefs.count; ++i) {
        const mv_sdef *d = MV_AT(u->sdefs, mv_sdef, i);
        uint32_t tps;
        TRY(mv_bound(d->handle, u->sh.count));
        if (d->native) {
            continue;
        }
        tps = MV_AT(u->sh, mv_sh, d->handle)->tp_count;
        for (k = 0; k < d->f_count; ++k) {
            const mv_field *f = MV_AT(u->fields, mv_field, d->f_start + k);
            TRY(mv_bound(f->name, u->idents.count));
            TRY(mv_check_type(u, f->type));
            TRY(mv_check_tparam(u, f->type, tps));
        }
    }
    for (i = 0; i < u->fdefs.count; ++i) {
        const mv_fdef *f = MV_AT(u->fdefs, mv_fdef, i);
        const mv_fh *h;
        size_t locals_count;
        TRY(mv_bound(f->function, u->fh.count));
        for (k = 0; k < f->acq_count; ++k) {
            TRY(mv_bound(*MV_AT(u->u32s, uint32_t, f->acq_start + k), u->sdefs.count));
        }
        if (!f->has_code) {
            continue;
        }
        h = MV_AT(u->fh, mv_fh, f->function);
        TRY(mv_bound(f->code.locals, u->sigs.count));
        locals_count = (size_t)MV_AT(u->sigs, mv_sig, f->code.locals)->count + MV_AT(u->sigs, mv_sig, h->params)->count;
        if (locals_count > 256u) {
            return MV_TOO_MANY_LOCALS;
        }
        TRY(mv_check_code(u, &f->code, h->tp_count, h->params));
    }
    if (u->script) {
        TRY(mv_bound(u->s_params, u->sigs.count));
        TRY(mv_check_sig_tparams(u, u->s_params, u->s_tp_count));
        TRY(mv_check_code(u, &u->s_code, u->s_tp_count, u->s_params));
    }
    return MV_OK;
}

/* ---- listing ---- */

static int mv_put(xx_buf_t *o, const char *s)
{
    return xx_buf_append_str(o, s) ? 1 : 0;
}

static int mv_abilities(xx_buf_t *o, uint8_t set)
{
    static const char *const names[4] = {"Copy", "Drop", "Store", "Key"};
    int i;
    if (!mv_put(o, "[")) {
        return 0;
    }
    for (i = 0; i < 4; ++i) {
        if ((set & (1u << i)) != 0 && !xx_buf_appendf(o, "%s, ", names[i])) {
            return 0;
        }
    }
    return mv_put(o, "]");
}

static int mv_print_token(xx_buf_t *o, const mv_unit *u, uint32_t idx)
{
    const mv_node *n = MV_AT(u->nodes, mv_node, idx);
    uint32_t child, k;
    switch (n->kind) {
        case T_BOOL:
            return mv_put(o, "Bool");
        case T_U8:
            return mv_put(o, "U8");
        case T_U64:
            return mv_put(o, "U64");
        case T_U128:
            return mv_put(o, "U128");
        case T_ADDRESS:
            return mv_put(o, "Address");
        case T_SIGNER:
            return mv_put(o, "Signer");
        case T_STRUCT:
            return xx_buf_appendf(o, "Struct(StructHandleIndex(%u))", (unsigned)n->value) ? 1 : 0;
        case T_TYPEPARAM:
            return xx_buf_appendf(o, "TypeParameter(%u)", (unsigned)n->value) ? 1 : 0;
        case T_VECTOR:
        case T_REFERENCE:
        case T_MUTREF:
            if (!mv_put(o, n->kind == T_VECTOR ? "Vector(" : n->kind == T_REFERENCE ? "Reference(" : "MutableReference(")) {
                return 0;
            }
            return mv_print_token(o, u, idx + 1u) && mv_put(o, ")");
        case T_STRUCTINST:
            if (!xx_buf_appendf(o, "StructInstantiation(StructHandleIndex(%u), [", (unsigned)n->value)) {
                return 0;
            }
            child = idx + 1u;
            for (k = 0; k < n->nchild; ++k) {
                if ((k > 0 && !mv_put(o, ", ")) || !mv_print_token(o, u, child)) {
                    return 0;
                }
                child = MV_AT(u->nodes, mv_node, child)->end;
            }
            return mv_put(o, "])");
        default:
            return 0;
    }
}

static int mv_bytes(xx_buf_t *o, const mv_blob *b)
{
    size_t i;
    if (!mv_put(o, "[")) {
        return 0;
    }
    for (i = 0; i < b->len; ++i) {
        if (!xx_buf_appendf(o, i ? ", %u" : "%u", (unsigned)b->p[i])) {
            return 0;
        }
    }
    return mv_put(o, "]");
}

static int mv_print_mh(xx_buf_t *o, const char *table, size_t i, const mv_mh *m)
{
    return xx_buf_appendf(o, "%s[%u]: ModuleHandle { address: AddressIdentifierIndex(%u), name: IdentifierIndex(%u) }\n", table, (unsigned)i,
                          (unsigned)m->address, (unsigned)m->name)
               ? 1
               : 0;
}

static int mv_print_code(xx_buf_t *o, const mv_unit *u, const mv_code *code)
{
    uint32_t i;
    if (!xx_buf_appendf(o, "locals: SignatureIndex(%u), %u instructions\n", (unsigned)code->locals, (unsigned)code->count)) {
        return 0;
    }
    for (i = 0; i < code->count; ++i) {
        if (!xx_buf_appendf(o, "    %u: ", (unsigned)i) || !xxbyte_move_format_bytecode(o, MV_AT(u->bytecodes, mv_bytecode, code->start + i)) ||
            !mv_put(o, "\n")) {
            return 0;
        }
    }
    return 1;
}

static int mv_print_ability_list(xx_buf_t *o, const mv_unit *u, uint32_t start, uint32_t count)
{
    uint32_t k;
    if (!mv_put(o, "[")) {
        return 0;
    }
    for (k = 0; k < count; ++k) {
        if ((k > 0 && !mv_put(o, ", ")) || !mv_abilities(o, *MV_AT(u->abil, uint8_t, start + k))) {
            return 0;
        }
    }
    return mv_put(o, "]");
}

static int mv_print_common_handles(xx_buf_t *o, const mv_unit *u)
{
    size_t i;
    uint32_t k;
    for (i = 0; i < u->mh.count; ++i) {
        if (!mv_print_mh(o, "module_handles", i, MV_AT(u->mh, mv_mh, i))) {
            return 0;
        }
    }
    for (i = 0; i < u->sh.count; ++i) {
        const mv_sh *h = MV_AT(u->sh, mv_sh, i);
        if (!xx_buf_appendf(o, "struct_handles[%u]: StructHandle { module: ModuleHandleIndex(%u), name: IdentifierIndex(%u), abilities: ", (unsigned)i,
                            (unsigned)h->module, (unsigned)h->name) ||
            !mv_abilities(o, h->abilities) || !mv_put(o, ", type_parameters: [")) {
            return 0;
        }
        for (k = 0; k < h->tp_count; ++k) {
            const mv_tparam *t = MV_AT(u->tparams, mv_tparam, h->tp_start + k);
            if ((k > 0 && !mv_put(o, ", ")) || !mv_put(o, "StructTypeParameter { constraints: ") || !mv_abilities(o, t->constraints) ||
                !mv_put(o, t->phantom ? ", is_phantom: true }" : ", is_phantom: false }")) {
                return 0;
            }
        }
        if (!mv_put(o, "] }\n")) {
            return 0;
        }
    }
    for (i = 0; i < u->fh.count; ++i) {
        const mv_fh *h = MV_AT(u->fh, mv_fh, i);
        if (!xx_buf_appendf(o,
                            "function_handles[%u]: FunctionHandle { module: ModuleHandleIndex(%u), name: IdentifierIndex(%u), parameters: SignatureIndex(%u), "
                            "return_: SignatureIndex(%u), type_parameters: ",
                            (unsigned)i, (unsigned)h->module, (unsigned)h->name, (unsigned)h->params, (unsigned)h->ret) ||
            !mv_print_ability_list(o, u, h->tp_start, h->tp_count) || !mv_put(o, " }\n")) {
            return 0;
        }
    }
    return 1;
}

static int mv_print_pools(xx_buf_t *o, const mv_unit *u)
{
    size_t i, j;
    for (i = 0; i < u->fni.count; ++i) {
        const mv_pair *p = MV_AT(u->fni, mv_pair, i);
        if (!xx_buf_appendf(o, "function_instantiations[%u]: FunctionInstantiation { handle: FunctionHandleIndex(%u), type_parameters: SignatureIndex(%u) }\n",
                            (unsigned)i, (unsigned)p->a, (unsigned)p->b)) {
            return 0;
        }
    }
    if (!u->script) {
        for (i = 0; i < u->fdi.count; ++i) {
            const mv_pair *p = MV_AT(u->fdi, mv_pair, i);
            if (!xx_buf_appendf(o, "field_instantiations[%u]: FieldInstantiation { handle: FieldHandleIndex(%u), type_parameters: SignatureIndex(%u) }\n",
                                (unsigned)i, (unsigned)p->a, (unsigned)p->b)) {
                return 0;
            }
        }
    }
    for (i = 0; i < u->sigs.count; ++i) {
        const mv_sig *s = MV_AT(u->sigs, mv_sig, i);
        if (!xx_buf_appendf(o, "signatures[%u]: Signature([", (unsigned)i)) {
            return 0;
        }
        for (j = 0; j < s->count; ++j) {
            if ((j > 0 && !mv_put(o, ", ")) || !mv_print_token(o, u, *MV_AT(u->roots, uint32_t, s->start + j))) {
                return 0;
            }
        }
        if (!mv_put(o, "])\n")) {
            return 0;
        }
    }
    for (i = 0; i < u->idents.count; ++i) {
        const mv_blob *b = MV_AT(u->idents, mv_blob, i);
        if (!xx_buf_appendf(o, "identifiers[%u]: Identifier(\"", (unsigned)i) || !xx_buf_append(o, b->p, b->len) || !mv_put(o, "\")\n")) {
            return 0;
        }
    }
    for (i = 0; i < u->addrs.count; ++i) {
        const mv_blob *b = MV_AT(u->addrs, mv_blob, i);
        if (!xx_buf_appendf(o, "address_identifiers[%u]: ", (unsigned)i)) {
            return 0;
        }
        for (j = 0; j < b->len; ++j) {
            if (!xx_buf_appendf(o, "%02X", (unsigned)b->p[j])) {
                return 0;
            }
        }
        if (!mv_put(o, "\n")) {
            return 0;
        }
    }
    for (i = 0; i < u->consts.count; ++i) {
        const mv_const *k = MV_AT(u->consts, mv_const, i);
        if (!xx_buf_appendf(o, "constant_pool[%u]: Constant { type_: ", (unsigned)i) || !mv_print_token(o, u, k->type) || !mv_put(o, ", data: ") ||
            !mv_bytes(o, &k->data) || !mv_put(o, " }\n")) {
            return 0;
        }
    }
    for (i = 0; i < u->meta.count; ++i) {
        const mv_meta *m = MV_AT(u->meta, mv_meta, i);
        if (!xx_buf_appendf(o, "metadata[%u]: Metadata { key: ", (unsigned)i) || !mv_bytes(o, &m->key) || !mv_put(o, ", value: ") ||
            !mv_bytes(o, &m->value) || !mv_put(o, " }\n")) {
            return 0;
        }
    }
    return 1;
}

static const char *const mv_visibility[4] = {"Private", "Public", "Script", "Friend"};

static int mv_print_module(xx_buf_t *o, const mv_unit *u)
{
    size_t i;
    uint32_t k;
    if (!xx_buf_appendf(o, "; move module, version %u\nself_module_handle_idx: ModuleHandleIndex(%u)\n", (unsigned)u->version, (unsigned)u->self_idx) ||
        !mv_print_common_handles(o, u)) {
        return 0;
    }
    for (i = 0; i < u->fieldh.count; ++i) {
        const mv_pair *p = MV_AT(u->fieldh, mv_pair, i);
        if (!xx_buf_appendf(o, "field_handles[%u]: FieldHandle { owner: StructDefinitionIndex(%u), field: %u }\n", (unsigned)i, (unsigned)p->a,
                            (unsigned)p->b)) {
            return 0;
        }
    }
    for (i = 0; i < u->friends.count; ++i) {
        if (!mv_print_mh(o, "friend_decls", i, MV_AT(u->friends, mv_mh, i))) {
            return 0;
        }
    }
    for (i = 0; i < u->sdi.count; ++i) {
        const mv_pair *p = MV_AT(u->sdi, mv_pair, i);
        if (!xx_buf_appendf(o, "struct_def_instantiations[%u]: StructDefInstantiation { def: StructDefinitionIndex(%u), type_parameters: SignatureIndex(%u) }\n",
                            (unsigned)i, (unsigned)p->a, (unsigned)p->b)) {
            return 0;
        }
    }
    if (!mv_print_pools(o, u)) {
        return 0;
    }
    for (i = 0; i < u->sdefs.count; ++i) {
        const mv_sdef *d = MV_AT(u->sdefs, mv_sdef, i);
        if (!xx_buf_appendf(o, "struct_defs[%u]: StructDefinition { struct_handle: StructHandleIndex(%u), field_information: ", (unsigned)i,
                            (unsigned)d->handle)) {
            return 0;
        }
        if (d->native) {
            if (!mv_put(o, "Native }\n")) {
                return 0;
            }
            continue;
        }
        if (!mv_put(o, "Declared([")) {
            return 0;
        }
        for (k = 0; k < d->f_count; ++k) {
            const mv_field *f = MV_AT(u->fields, mv_field, d->f_start + k);
            if ((k > 0 && !mv_put(o, ", ")) || !xx_buf_appendf(o, "FieldDefinition { name: IdentifierIndex(%u), signature: TypeSignature(", (unsigned)f->name) ||
                !mv_print_token(o, u, f->type) || !mv_put(o, ") }")) {
                return 0;
            }
        }
        if (!mv_put(o, "]) }\n")) {
            return 0;
        }
    }
    for (i = 0; i < u->fdefs.count; ++i) {
        const mv_fdef *f = MV_AT(u->fdefs, mv_fdef, i);
        if (!xx_buf_appendf(o, "function_defs[%u]: function: FunctionHandleIndex(%u), visibility: %s, is_entry: %s, acquires_global_resources: [", (unsigned)i,
                            (unsigned)f->function, mv_visibility[f->visibility & 3u], f->is_entry ? "true" : "false")) {
            return 0;
        }
        for (k = 0; k < f->acq_count; ++k) {
            if (!xx_buf_appendf(o, k ? ", StructDefinitionIndex(%u)" : "StructDefinitionIndex(%u)", (unsigned)*MV_AT(u->u32s, uint32_t, f->acq_start + k))) {
                return 0;
            }
        }
        if (!mv_put(o, "], ")) {
            return 0;
        }
        if (!f->has_code) {
            if (!mv_put(o, "native\n")) {
                return 0;
            }
        } else if (!mv_print_code(o, u, &f->code)) {
            return 0;
        }
    }
    return 1;
}

static int mv_print_script(xx_buf_t *o, const mv_unit *u)
{
    return xx_buf_appendf(o, "; move script, version %u\n", (unsigned)u->version) && mv_print_common_handles(o, u) && mv_print_pools(o, u) &&
           mv_put(o, "type_parameters: ") && mv_print_ability_list(o, u, u->s_tp_start, u->s_tp_count) &&
           xx_buf_appendf(o, "\nparameters: SignatureIndex(%u)\ncode: ", (unsigned)u->s_params) && mv_print_code(o, u, &u->s_code);
}

/* ---- entry points ---- */

static size_t mv_addr_len(uint32_t mode)
{
    if (mode == XXBYTE_MODE_AUTO) {
        return 32u;
    }
    switch (mode & XXBYTE_MOVE_MODE_ADDR_MASK) {
        case XXBYTE_MOVE_MODE_ADDR16:
            return 16u;
        case XXBYTE_MOVE_MODE_ADDR20:
            return 20u;
        default:
            return 32u;
    }
}

static mv_status mv_read(mv_unit *u, const uint8_t *data, size_t size)
{
    mv_status st = mv_deserialize(u, data, size);
    if (st == MV_OK) {
        st = mv_bounds(u);
    }
    return st;
}

/* Reads data as the mode says; *unit holds the result when MV_OK. */
static mv_status mv_open(uint32_t mode, const uint8_t *data, size_t size, mv_unit *unit)
{
    uint32_t kind = mode == XXBYTE_MODE_AUTO ? 0u : (mode & XXBYTE_MOVE_MODE_KIND_MASK);
    size_t alen = mv_addr_len(mode);
    mv_status st, st2;
    mv_unit script;

    mv_unit_init(unit, kind == XXBYTE_MOVE_MODE_SCRIPT, alen);
    st = mv_read(unit, data, size);
    if (st == MV_OK || kind != 0 || st == MV_OUT_OF_MEMORY) {
        return st;
    }
    mv_unit_init(&script, 1, alen);
    st2 = mv_read(&script, data, size);
    if (st2 == MV_OK || st2 == MV_OUT_OF_MEMORY) {
        mv_unit_free(unit);
        *unit = script;
        return st2;
    }
    mv_unit_free(&script);
    return st;
}

static xxbyte_status mv_xx_status(mv_status st)
{
    switch (st) {
        case MV_OK:
            return XXBYTE_STATUS_OK;
        case MV_OUT_OF_MEMORY:
            return XXBYTE_STATUS_OUT_OF_MEMORY;
        case MV_UNKNOWN_VERSION:
            return XXBYTE_STATUS_UNSUPPORTED_FORMAT;
        default:
            return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
}

xxbyte_status xxbyte_move_check_file(uint32_t mode, const uint8_t *data, size_t size, const char **status_name, uint32_t *version, int *is_script)
{
    mv_unit u;
    mv_status st;

    if (status_name != NULL) {
        *status_name = NULL;
    }
    if (data == NULL && size != 0) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    if (mode != XXBYTE_MODE_AUTO && xxbyte_get_ops(XXBYTE_FAMILY_MOVE)->check_mode(mode) != XXBYTE_STATUS_OK) {
        return XXBYTE_STATUS_UNSUPPORTED_MODE;
    }
    st = mv_open(mode, data != NULL ? data : (const uint8_t *)"", size, &u);
    if (status_name != NULL) {
        *status_name = xxbyte_move_status_names[st];
    }
    if (version != NULL) {
        *version = u.version;
    }
    if (is_script != NULL) {
        *is_script = u.script;
    }
    mv_unit_free(&u);
    return mv_xx_status(st);
}

xxbyte_status xxbyte_move_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    mv_unit u;
    mv_status st;
    int ok;

    (void)listing_flags;
    st = mv_open(mode, data != NULL ? data : (const uint8_t *)"", size, &u);
    if (st != MV_OK) {
        mv_unit_free(&u);
        if (st != MV_OUT_OF_MEMORY) {
            (void)xx_buf_appendf(out, "; error: %s\n", xxbyte_move_status_names[st]);
        }
        return mv_xx_status(st);
    }
    ok = u.script ? mv_print_script(out, &u) : mv_print_module(out, &u);
    mv_unit_free(&u);
    return ok ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
}

#endif
