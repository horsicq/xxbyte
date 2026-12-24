/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * SPIR-V module listing in the text of spirv-dis (SPIRV-Tools 2026.4):
 * header comments, friendly names, aligned results. The naming rules were
 * observed by running spirv-dis as a black box (tools/spirv/README.md).
 */

#include "xxbyte_spirv_internal.h"

#if XXBYTE_USE_SPIRV

#include "xxbyte/xxbyte_xxfc.h"

#include <xxfclib/memory/xx_memory.h>

/* ------------------------------------------------------------- name table */

typedef struct spv_name_slot {
    uint32_t id;  /* 0 = empty */
    uint32_t off; /* into arena */
} spv_name_slot;

typedef struct spv_names {
    spv_name_slot *ids; /* id -> name */
    uint32_t id_cap, id_count;
    uint32_t *used; /* name hash set: arena offsets + 1, 0 = empty */
    uint32_t used_cap, used_count;
    xx_buf_t arena; /* NUL-terminated names */
    int failed;
} spv_names;

static uint32_t hash_u32(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

static uint32_t hash_str(const char *s)
{
    uint32_t h = 2166136261u;
    for (; *s; ++s) {
        h = (h ^ (uint8_t)*s) * 16777619u;
    }
    return h;
}

static const char *names_get(const spv_names *n, uint32_t id)
{
    uint32_t i;
    if (n->ids == NULL) {
        return NULL;
    }
    for (i = hash_u32(id) & (n->id_cap - 1u);; i = (i + 1u) & (n->id_cap - 1u)) {
        if (n->ids[i].id == id) {
            return n->arena.data + n->ids[i].off;
        }
        if (n->ids[i].id == 0) {
            return NULL;
        }
    }
}

static int names_used(const spv_names *n, const char *s)
{
    uint32_t i;
    if (n->used == NULL) {
        return 0;
    }
    for (i = hash_str(s) & (n->used_cap - 1u);; i = (i + 1u) & (n->used_cap - 1u)) {
        if (n->used[i] == 0) {
            return 0;
        }
        if (strcmp(n->arena.data + n->used[i] - 1u, s) == 0) {
            return 1;
        }
    }
}

static int names_grow(spv_names *n)
{
    if (n->ids == NULL || (n->id_count + 1u) * 2u > n->id_cap) {
        uint32_t cap = n->id_cap ? n->id_cap * 2u : 256u, k, i;
        spv_name_slot *s;
        if (cap == 0 || cap > UINT32_C(0x40000000)) {
            return 0;
        }
        s = (spv_name_slot *)xx_mem_alloc(sizeof(*s) * cap);
        if (s == NULL) {
            return 0;
        }
        memset(s, 0, sizeof(*s) * cap);
        for (k = 0; k < n->id_cap; ++k) {
            if (n->ids[k].id != 0) {
                for (i = hash_u32(n->ids[k].id) & (cap - 1u); s[i].id != 0; i = (i + 1u) & (cap - 1u)) {
                }
                s[i] = n->ids[k];
            }
        }
        xx_mem_free(n->ids);
        n->ids = s;
        n->id_cap = cap;
    }
    if (n->used == NULL || (n->used_count + 1u) * 2u > n->used_cap) {
        uint32_t cap = n->used_cap ? n->used_cap * 2u : 256u, k, i;
        uint32_t *s;
        if (cap == 0 || cap > UINT32_C(0x40000000)) {
            return 0;
        }
        s = (uint32_t *)xx_mem_alloc(sizeof(*s) * cap);
        if (s == NULL) {
            return 0;
        }
        memset(s, 0, sizeof(*s) * cap);
        for (k = 0; k < n->used_cap; ++k) {
            if (n->used[k] != 0) {
                for (i = hash_str(n->arena.data + n->used[k] - 1u) & (cap - 1u); s[i] != 0; i = (i + 1u) & (cap - 1u)) {
                }
                s[i] = n->used[k];
            }
        }
        xx_mem_free(n->used);
        n->used = s;
        n->used_cap = cap;
    }
    return 1;
}

/* Gives id the name base, or base_0, base_1, ... (the first not taken). */
static void names_save(spv_names *n, uint32_t id, const char *base)
{
    xx_buf_t cand;
    uint32_t i, off, k;
    if (n->failed || names_get(n, id) != NULL) {
        return;
    }
    xx_buf_init(&cand);
    if (!xx_buf_append_str(&cand, base) || cand.data == NULL) {
        n->failed = 1;
        xx_buf_free(&cand);
        return;
    }
    for (k = 0; names_used(n, cand.data); ++k) {
        xx_buf_clear(&cand);
        if (!xx_buf_appendf(&cand, "%s_%u", base, (unsigned)k)) {
            n->failed = 1;
            xx_buf_free(&cand);
            return;
        }
    }
    if (!names_grow(n) || n->arena.size > UINT32_C(0xF0000000)) {
        n->failed = 1;
        xx_buf_free(&cand);
        return;
    }
    off = (uint32_t)n->arena.size;
    if (!xx_buf_append(&n->arena, cand.data, cand.size + 1u)) {
        n->failed = 1;
        xx_buf_free(&cand);
        return;
    }
    xx_buf_free(&cand);
    for (i = hash_u32(id) & (n->id_cap - 1u); n->ids[i].id != 0; i = (i + 1u) & (n->id_cap - 1u)) {
    }
    n->ids[i].id = id;
    n->ids[i].off = off;
    ++n->id_count;
    for (i = hash_str(n->arena.data + off) & (n->used_cap - 1u); n->used[i] != 0; i = (i + 1u) & (n->used_cap - 1u)) {
    }
    n->used[i] = off + 1u;
    ++n->used_count;
}

static void names_free(spv_names *n)
{
    xx_mem_free(n->ids);
    xx_mem_free(n->used);
    xx_buf_free(&n->arena);
}

/* Appends the current name of id, or its number. */
static int name_of(xx_buf_t *b, const spv_names *n, uint32_t id)
{
    const char *s = names_get(n, id);
    return s ? xx_buf_append_str(b, s) : xx_buf_appendf(b, "%u", (unsigned)id);
}

/* OpName text: bytes other than [A-Za-z0-9_] become '_'; "" becomes "_". */
static void sanitize(xx_buf_t *b, size_t from, int constant)
{
    size_t i;
    for (i = from; i < b->size; ++i) {
        char c = b->data[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) {
            b->data[i] = constant && c == '-' ? 'n' : '_';
        }
    }
}

typedef struct spv_type_info {
    uint32_t opcode;
    uint32_t width;
    uint32_t sign;
    int has_enc;
    uint32_t enc;
} spv_type_info;

static const char *int_name(uint32_t width, uint32_t sign)
{
    switch (width) {
        case 8u: return sign ? "char" : "uchar";
        case 16u: return sign ? "short" : "ushort";
        case 32u: return sign ? "int" : "uint";
        case 64u: return sign ? "long" : "ulong";
        default: return NULL;
    }
}

static const char *enc_name(uint32_t enc)
{
    switch (enc) {
        case SPV_FP_BFLOAT16: return "bfloat16";
        case SPV_FP_E4M3: return "fp8e4m3";
        case SPV_FP_E5M2: return "fp8e5m2";
        case SPV_FP_E2M3: return "fp6e2m3";
        case SPV_FP_E3M2: return "fp6e3m2";
        case SPV_FP_E2M1: return "fp4e2m1";
        case SPV_FP_E8M0: return "fp8e8m0";
        case SPV_FP_MXINT8: return "mxint8";
        default: return NULL;
    }
}

/* The friendly name spirv-dis derives for a definition, into b; 0 if none. */
static int derive_name(xx_buf_t *b, const spv_names *n, const xxbyte_instruction *insn, const uint8_t *code, int big)
{
    uint32_t wc = insn->size / 4u, i;
#define W(k) xxbyte_spirv_word(code, (k), big)
    switch (insn->opcode) {
        case 19u: return xx_buf_append_str(b, "void");
        case 20u: return xx_buf_append_str(b, "bool");
        case 21u: {
            const char *s = int_name(W(2), W(3));
            return s ? xx_buf_append_str(b, s) : xx_buf_appendf(b, "%c%u", W(3) ? 'i' : 'u', (unsigned)W(2));
        }
        case 22u:
            if (wc >= 4u) {
                const char *s = enc_name(W(3));
                return s ? xx_buf_append_str(b, s) : 0;
            }
            switch (W(2)) {
                case 16u: return xx_buf_append_str(b, "half");
                case 32u: return xx_buf_append_str(b, "float");
                case 64u: return xx_buf_append_str(b, "double");
                default: return xx_buf_appendf(b, "fp%u", (unsigned)W(2));
            }
        case 23u: return xx_buf_appendf(b, "v%u", (unsigned)W(3)) && name_of(b, n, W(2));
        case 24u: return xx_buf_appendf(b, "mat%u", (unsigned)W(3)) && name_of(b, n, W(2));
        case 28u: return xx_buf_append_str(b, "_arr_") && name_of(b, n, W(2)) && xx_buf_append_char(b, '_') && name_of(b, n, W(3));
        case 29u: return xx_buf_append_str(b, "_runtimearr_") && name_of(b, n, W(2));
        case 5076u: return xx_buf_append_str(b, "_payloadarr_") && name_of(b, n, W(2));
        case 30u: return xx_buf_appendf(b, "_struct_%u", (unsigned)W(1));
        case 31u: {
            size_t from;
            if (!xx_buf_append_str(b, "Opaque_")) {
                return 0;
            }
            from = b->size;
            for (i = 0; i + 2u < wc; ++i) {
                uint32_t k;
                for (k = 0; k < 4u; ++k) {
                    char c = (char)code[4u * (2u + i) + (big ? 3u - k : k)];
                    if (c == '\0') {
                        goto opaque_done;
                    }
                    if (!xx_buf_append_char(b, c)) {
                        return 0;
                    }
                }
            }
        opaque_done:
            if (b->size == from && !xx_buf_append_char(b, '_')) {
                return 0;
            }
            sanitize(b, from, 0);
            return 1;
        }
        case 32u:
        case 4417u: {
            const spv_enum_value *e = xxbyte_spirv_find_enum(spv_enum_storage_class, W(2));
            if (!xx_buf_append_str(b, "_ptr_") || !xx_buf_append_str(b, e ? e->name : "?")) {
                return 0;
            }
            return insn->opcode == 4417u ? 1 : xx_buf_append_char(b, '_') && name_of(b, n, W(3));
        }
        case 34u: return xx_buf_append_str(b, "Event");
        case 35u: return xx_buf_append_str(b, "DeviceEvent");
        case 36u: return xx_buf_append_str(b, "ReserveId");
        case 37u: return xx_buf_append_str(b, "Queue");
        case 38u: {
            const spv_enum_value *e = NULL;
            if (insn->operand_count >= 2u) {
                e = xxbyte_spirv_find_enum((uint32_t)insn->operands[1].extra, W(2));
            }
            return xx_buf_append_str(b, "Pipe") && xx_buf_append_str(b, e ? e->name : "");
        }
        case 322u: return xx_buf_append_str(b, "PipeStorage");
        case 327u: return xx_buf_append_str(b, "NamedBarrier");
        case 41u: return xx_buf_append_str(b, "true");
        case 42u: return xx_buf_append_str(b, "false");
        case 43u: {
            size_t from;
            uint32_t words[2] = {0, 0};
            const xxbyte_operand *o = insn->operand_count >= 3u ? &insn->operands[2] : NULL;
            if (!name_of(b, n, W(1)) || !xx_buf_append_char(b, '_')) {
                return 0;
            }
            from = b->size;
            if (o != NULL && wc - 3u <= 2u) {
                for (i = 0; i + 3u < wc; ++i) {
                    words[i] = W(3u + i);
                }
                if (!xxbyte_spirv_print_number(b, o->extra, words, wc - 3u)) {
                    return 0;
                }
            }
            sanitize(b, from, 1);
            return 1;
        }
        default: return 0;
    }
#undef W
}

/* ----------------------------------------------------------------- listing */

typedef struct spv_list {
    const spv_names *names;
    int raw;
} spv_list;

static size_t spv_resolver(void *context, const xxbyte_instruction *insn, uint32_t operand_index, char *buffer, size_t buffer_size)
{
    spv_list *l = (spv_list *)context;
    const xxbyte_operand *o = &insn->operands[operand_index];
    const char *s;
    size_t len;
    if (l->raw || o->type != XXBYTE_OPERAND_INDEX || o->kind != XXBYTE_SPIRV_INDEX_ID) {
        return 0;
    }
    s = names_get(l->names, (uint32_t)o->value);
    if (s == NULL) {
        return 0;
    }
    len = strlen(s);
    if (buffer_size != 0) {
        size_t i;
        buffer[0] = '%';
        for (i = 0; i < len && i + 2u < buffer_size; ++i) {
            buffer[i + 1u] = s[i];
        }
        buffer[len + 1u < buffer_size ? len + 1u : buffer_size - 1u] = '\0';
    }
    return len + 1u;
}

static const char *generator_name(uint32_t tool)
{
    uint32_t i;
    for (i = 0; i < spv_generator_count; ++i) {
        if (spv_generators[i].tool == tool) {
            return spv_generators[i].name;
        }
    }
    return NULL;
}

xxbyte_status xxbyte_spirv_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

xxbyte_status xxbyte_spirv_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    int big;
    uint32_t magic, version, generator, bound, schema, options, pass;
    size_t pos;
    xxbyte_spirv_context *ctx;
    spv_names names;
    xxbyte_status st = XXBYTE_STATUS_OK;
    xx_buf_t text;
    options = mode == XXBYTE_MODE_AUTO ? 0u : (mode & XXBYTE_SPIRV_LIST_OPTIONS);
    if (listing_flags & XXBYTE_LISTING_EXACT) {
        options |= XXBYTE_SPIRV_LIST_RAW_ID;
    }
    if (size < 4u) {
        return size == 0 ? XXBYTE_STATUS_INVALID_INSTRUCTION : XXBYTE_STATUS_TRUNCATED;
    }
    magic = xxbyte_spirv_word(data, 0, 0);
    if (magic == XXBYTE_SPIRV_MAGIC) {
        big = 0;
    } else if (xxbyte_spirv_word(data, 0, 1) == XXBYTE_SPIRV_MAGIC) {
        big = 1;
    } else {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    if (size < 20u) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    if (size % 4u != 0) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    version = xxbyte_spirv_word(data, 1, big);
    generator = xxbyte_spirv_word(data, 2, big);
    bound = xxbyte_spirv_word(data, 3, big);
    schema = xxbyte_spirv_word(data, 4, big);
    if ((version & 0xFF0000FFu) != 0 || ((version >> 16) & 0xFFu) != 1u || ((version >> 8) & 0xFFu) > 6u) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    ctx = xxbyte_spirv_context_create();
    if (ctx == NULL) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    memset(&names, 0, sizeof(names));
    xx_buf_init(&names.arena);
    xx_buf_init(&text);
    /* pass 0 checks the module and assigns names, pass 1 prints */
    for (pass = 0; pass < 2u && st == XXBYTE_STATUS_OK; ++pass) {
        xxbyte_spirv_context_reset(ctx);
        if (pass == 1u && !(options & XXBYTE_SPIRV_LIST_NO_HEADER)) {
            const char *g = generator_name(generator >> 16);
            if (!xx_buf_appendf(out, "; SPIR-V\n; Version: %u.%u\n", (unsigned)((version >> 16) & 0xFFu), (unsigned)((version >> 8) & 0xFFu)) ||
                !(g ? xx_buf_appendf(out, "; Generator: %s; %u\n", g, (unsigned)(generator & 0xFFFFu))
                    : xx_buf_appendf(out, "; Generator: Unknown(%u); %u\n", (unsigned)(generator >> 16), (unsigned)(generator & 0xFFFFu))) ||
                !xx_buf_appendf(out, "; Bound: %u\n; Schema: %u\n", (unsigned)bound, (unsigned)schema)) {
                st = XXBYTE_STATUS_OUT_OF_MEMORY;
                break;
            }
        }
        for (pos = 20u; pos < size;) {
            xxbyte_instruction insn;
            uint32_t m = big ? XXBYTE_SPIRV_MODE_BE : XXBYTE_SPIRV_MODE_LE;
            st = xxbyte_decode_ex(XXBYTE_FAMILY_SPIRV, m, ctx, data + pos, size - pos, pos, &insn);
            if (st != XXBYTE_STATUS_OK) {
                if (st == XXBYTE_STATUS_TRUNCATED) {
                    st = XXBYTE_STATUS_INVALID_INSTRUCTION; /* the word count runs past the module */
                }
                break;
            }
            if (pass == 0u && !(options & XXBYTE_SPIRV_LIST_RAW_ID)) {
                uint32_t result = 0, k;
                for (k = 0; k < insn.operand_count && k < 2u; ++k) {
                    if (XXBYTE_SPIRV_OPKIND(insn.operands[k].flags) == XXBYTE_SPIRV_OPKIND_RESULT) {
                        result = (uint32_t)insn.operands[k].value;
                    }
                }
                if (insn.opcode == 5u) { /* OpName */
                    char *s;
                    size_t len = (size_t)insn.operands[1].size, from;
                    xx_buf_clear(&text);
                    if (!xx_buf_reserve(&text, len + 1u)) {
                        st = XXBYTE_STATUS_OUT_OF_MEMORY;
                        break;
                    }
                    xxbyte_spirv_get_string(data + pos, 2, insn.size / 4u - 2u, big, text.data, len + 1u);
                    text.size = len;
                    from = 0;
                    sanitize(&text, from, 0);
                    s = text.data;
                    names_save(&names, (uint32_t)insn.operands[0].value, len ? s : "_");
                } else if (result != 0 && names_get(&names, result) == NULL) {
                    xx_buf_clear(&text);
                    /* every definition claims a name: a derived one, else its number */
                    if ((derive_name(&text, &names, &insn, data + pos, big) && text.data != NULL) ||
                        (xx_buf_ok(&text) && (xx_buf_clear(&text), xx_buf_appendf(&text, "%u", (unsigned)result)))) {
                        if (!xx_buf_append_char(&text, '\0')) {
                            st = XXBYTE_STATUS_OUT_OF_MEMORY;
                            break;
                        }
                        names_save(&names, result, text.data);
                    } else if (!xx_buf_ok(&text)) {
                        st = XXBYTE_STATUS_OUT_OF_MEMORY;
                        break;
                    }
                }
                if (names.failed) {
                    st = XXBYTE_STATUS_OUT_OF_MEMORY;
                    break;
                }
            }
            if (pass == 1u) {
                spv_list l;
                size_t start = out->size, len;
                l.names = &names;
                l.raw = (options & XXBYTE_SPIRV_LIST_RAW_ID) != 0;
                if (!xxbyte_format_to_buf(&insn, (listing_flags & XXBYTE_LISTING_UPPERCASE) ? XXBYTE_FORMAT_UPPERCASE : 0, spv_resolver, &l, out)) {
                    st = XXBYTE_STATUS_OUT_OF_MEMORY;
                    break;
                }
                if (!(options & XXBYTE_SPIRV_LIST_NO_INDENT)) {
                    /* "%result = " right-aligned to column 15, else 15 spaces */
                    const char *eq = strstr(out->data + start, " = ");
                    size_t pad, rlen;
                    int has_result = 0, k;
                    for (k = 0; k < (int)insn.operand_count && k < 2; ++k) {
                        has_result |= XXBYTE_SPIRV_OPKIND(insn.operands[k].flags) == XXBYTE_SPIRV_OPKIND_RESULT;
                    }
                    rlen = has_result && eq ? (size_t)(eq - (out->data + start)) : 0;
                    pad = has_result ? (rlen < 12u ? 12u - rlen : 0) : 15u;
                    len = out->size - start;
                    if (pad) {
                        size_t j;
                        for (j = 0; j < pad; ++j) {
                            if (!xx_buf_append_char(out, ' ')) {
                                st = XXBYTE_STATUS_OUT_OF_MEMORY;
                                break;
                            }
                        }
                        if (st != XXBYTE_STATUS_OK) {
                            break;
                        }
                        memmove(out->data + start + pad, out->data + start, len);
                        memset(out->data + start, ' ', pad);
                    }
                }
                if (!xx_buf_append_char(out, '\n')) {
                    st = XXBYTE_STATUS_OUT_OF_MEMORY;
                    break;
                }
            }
            st = xxbyte_spirv_context_add(ctx, &insn);
            if (st != XXBYTE_STATUS_OK) {
                break;
            }
            pos += insn.size;
        }
    }
    xx_buf_free(&text);
    names_free(&names);
    xxbyte_spirv_context_destroy(ctx);
    return st;
}

#endif
