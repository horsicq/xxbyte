/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Pawn .amx files: the header (AMX_HEADER), the public, native, library,
 * public-variable, tag and overlay tables, the name table, the compact
 * encoding of file versions 7-10, and the whole-file listing.
 */

#include "xxbyte_amx_internal.h"

#include <xxfclib/memory/xx_memory.h>

#include <stdlib.h>

#if XXBYTE_USE_AMX

#define AMX_MAX_NAME 256u
#define AMX_MAX_STARTS (1u << 20)

static uint32_t rd16(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8;
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

xxbyte_status xxbyte_amx_parse_header(const uint8_t *data, size_t size, xxbyte_amx_header *h)
{
    uint32_t magic, c, nt_end;
    if (!data || !h) return XXBYTE_STATUS_INVALID_ARGUMENT;
    memset(h, 0, sizeof(*h));
    if (size < 8) return XXBYTE_STATUS_TRUNCATED;
    magic = rd16(data + 4);
    if (magic == 0xF1E2u) c = 2;
    else if (magic == 0xF1E0u) c = 4;
    else if (magic == 0xF1E1u) c = 8;
    else return XXBYTE_STATUS_INVALID_INSTRUCTION;
    h->magic = (uint16_t)magic;
    h->cell_size = c;
    h->file_version = data[6];
    h->amx_version = data[7];
    if (h->file_version < XXBYTE_AMX_VERSION_MIN || h->file_version > XXBYTE_AMX_VERSION_MAX) return XXBYTE_STATUS_UNSUPPORTED_FORMAT;
    h->header_size = h->file_version >= 10 ? 60u : 56u;
    if (size < h->header_size) return XXBYTE_STATUS_TRUNCATED;
    h->size = rd32(data);
    h->flags = (uint16_t)rd16(data + 8);
    h->defsize = (uint16_t)rd16(data + 10);
    h->cod = rd32(data + 12);
    h->dat = rd32(data + 16);
    h->hea = rd32(data + 20);
    h->stp = rd32(data + 24);
    h->cip = rd32(data + 28);
    h->publics = rd32(data + 32);
    h->natives = rd32(data + 36);
    h->libraries = rd32(data + 40);
    h->pubvars = rd32(data + 44);
    h->tags = rd32(data + 48);
    h->nametable = rd32(data + 52);
    h->overlays = h->file_version >= 10 ? rd32(data + 56) : 0u;
    h->mode = XXBYTE_AMX_MODE(h->file_version, c);
    /* records: {uint32 address, uint32 name} in v11, {ucell address,
     * uint32 name} or {ucell address, char name[20]} before */
    if (h->file_version >= 11 ? h->defsize != 8u : (h->defsize != c + 4u && h->defsize != c + 20u)) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    nt_end = h->file_version >= 10 ? h->overlays : h->nametable;
    if (h->publics < h->header_size || h->natives < h->publics || h->libraries < h->natives || h->pubvars < h->libraries || h->tags < h->pubvars ||
        nt_end < h->tags || h->nametable < nt_end || h->cod < h->nametable || h->dat < h->cod || h->hea < h->dat || h->stp < h->hea)
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    if ((h->natives - h->publics) % h->defsize || (h->libraries - h->natives) % h->defsize || (h->pubvars - h->libraries) % h->defsize ||
        (h->tags - h->pubvars) % h->defsize || (nt_end - h->tags) % h->defsize || (h->dat - h->cod) % c || (h->hea - h->dat) % c)
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    if (h->file_version >= 10 && (h->nametable - h->overlays) % 8u) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    if ((h->flags & XXBYTE_AMX_FLAG_COMPACT) && h->file_version <= 10) {
        if (h->size < h->cod) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    } else if (h->size < h->hea) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    if (h->size > size) return XXBYTE_STATUS_TRUNCATED;
    return XXBYTE_STATUS_OK;
}

xxbyte_status xxbyte_amx_expand(const uint8_t *in, size_t in_size, uint32_t cell_size, uint8_t *out, size_t out_size)
{
    size_t pos = 0, at = 0;
    if ((!in && in_size) || (!out && out_size) || (cell_size != 2 && cell_size != 4 && cell_size != 8)) return XXBYTE_STATUS_INVALID_ARGUMENT;
    while (pos < in_size) {
        uint64_t v = 0;
        uint32_t shift = 0, i;
        int negative = (in[pos] & 0x40u) != 0;
        for (;;) {
            uint8_t b;
            if (pos >= in_size) return XXBYTE_STATUS_TRUNCATED;
            b = in[pos++];
            v = (v << 7) | (b & 0x7Fu);
            shift += 7;
            if (shift > 8u * cell_size + 7u) return XXBYTE_STATUS_INVALID_INSTRUCTION;
            if (!(b & 0x80u)) break;
        }
        if (negative && shift < 64) v |= ~(uint64_t)0 << shift;
        if (out_size - at < cell_size) return XXBYTE_STATUS_INVALID_INSTRUCTION;
        for (i = 0; i < cell_size; ++i) out[at + i] = (uint8_t)(v >> (8u * i));
        at += cell_size;
    }
    /* the rest (uninitialized data) stays zero */
    if (at < out_size) memset(out + at, 0, out_size - at);
    return XXBYTE_STATUS_OK;
}

/* ---- listing ---- */

typedef struct amx_entry {
    uint64_t address;
    char name[AMX_MAX_NAME];
} amx_entry;

typedef struct amx_file {
    const uint8_t *data;
    size_t size;
    xxbyte_amx_header h;
    uint32_t mode;
    amx_entry *publics, *natives;
    uint32_t public_count, native_count;
} amx_file;

/* The name of the record at offset off (from the name table, or inline). */
static void amx_record_name(const amx_file *f, uint32_t off, char *name)
{
    uint32_t c = f->h.cell_size, from, i;
    size_t limit;
    if (f->h.file_version >= 11 || f->h.defsize == c + 4u) {
        from = rd32(f->data + off + (f->h.file_version >= 11 ? 4u : c));
        limit = AMX_MAX_NAME - 1u;
    } else {
        from = off + c;
        limit = 19u;
    }
    for (i = 0; i < limit && (size_t)from + i < f->size && f->data[from + i]; ++i) {
        uint8_t ch = f->data[from + i];
        name[i] = (char)(ch >= 0x20u && ch < 0x7Fu ? ch : '?');
    }
    name[i] = 0;
}

static uint64_t amx_record_address(const amx_file *f, uint32_t off)
{
    if (f->h.file_version >= 11) return rd32(f->data + off);
    return (uint64_t)xxbyte_amx_cell(f->data + off, f->h.cell_size) & (f->h.cell_size >= 8 ? ~(uint64_t)0 : (((uint64_t)1 << (8u * f->h.cell_size)) - 1u));
}

static uint32_t amx_count(const amx_file *f, uint32_t from, uint32_t to)
{
    return (to - from) / f->h.defsize;
}

static amx_entry *amx_load(const amx_file *f, uint32_t from, uint32_t to, uint32_t *count)
{
    uint32_t n = amx_count(f, from, to), i;
    amx_entry *e;
    *count = 0;
    if (!n) return NULL;
    e = (amx_entry *)xx_mem_alloc(sizeof(amx_entry) * n);
    if (!e) return NULL;
    for (i = 0; i < n; ++i) {
        uint32_t off = from + i * f->h.defsize;
        e[i].address = amx_record_address(f, off);
        amx_record_name(f, off, e[i].name);
    }
    *count = n;
    return e;
}

static int amx_table(const amx_file *f, xx_buf_t *out, const char *title, uint32_t from, uint32_t to, int kind)
{
    uint32_t n = amx_count(f, from, to), i;
    xx_buf_appendf(out, "; %s: %u\n", title, (unsigned)n);
    for (i = 0; i < n; ++i) {
        uint32_t off = from + i * f->h.defsize;
        char name[AMX_MAX_NAME];
        uint64_t a = amx_record_address(f, off);
        amx_record_name(f, off, name);
        switch (kind) {
            case 0: xx_buf_appendf(out, ";   %4u  0x%08llX  %s\n", (unsigned)i, (unsigned long long)a, name); break; /* code/data address */
            case 1: xx_buf_appendf(out, ";   %4u  %s\n", (unsigned)i, name); break;                                  /* natives, libraries */
            default: xx_buf_appendf(out, ";   %4u  %llu  %s\n", (unsigned)i, (unsigned long long)a, name); break;      /* tags */
        }
    }
    return xx_buf_ok(out);
}

static size_t amx_resolve(void *context, const xxbyte_instruction *insn, uint32_t index, char *buffer, size_t buffer_size)
{
    const amx_file *f = (const amx_file *)context;
    const xxbyte_operand *op = &insn->operands[index];
    const char *name = NULL;
    uint32_t i;
    size_t n;
    if (op->type == XXBYTE_OPERAND_INDEX && op->kind == XXBYTE_AMX_INDEX_NATIVE) {
        if (op->value >= 0 && (uint64_t)op->value < f->native_count) name = f->natives[op->value].name;
    } else if (op->type == XXBYTE_OPERAND_BRANCH && (insn->group & XXBYTE_GROUP_CALL) && !(f->h.flags & XXBYTE_AMX_FLAG_OVERLAY && f->h.file_version >= 10)) {
        for (i = 0; i < f->public_count; ++i)
            if (f->publics[i].address == (uint64_t)op->value) name = f->publics[i].name;
    } else if (op->type == XXBYTE_OPERAND_INDEX && op->kind == XXBYTE_AMX_INDEX_OVERLAY && (insn->group & XXBYTE_GROUP_CALL) &&
               (f->h.flags & XXBYTE_AMX_FLAG_OVERLAY) && f->h.file_version >= 10) {
        /* call.ovl: the overlay of a public function */
        for (i = 0; i < f->public_count; ++i)
            if (f->publics[i].address == (uint64_t)op->value) name = f->publics[i].name;
    }
    if (!name || !name[0]) return 0;
    n = strlen(name);
    if (buffer_size) {
        size_t k = n < buffer_size - 1 ? n : buffer_size - 1;
        memcpy(buffer, name, k);
        buffer[k] = 0;
    }
    return n;
}

static int cmp_u64(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : x > y;
}

/* The overlay whose code starts at at, or -1. */
static int64_t amx_overlay_at(const amx_file *f, uint64_t at)
{
    uint32_t n = (f->h.nametable - f->h.overlays) / 8u, i;
    for (i = 0; i < n; ++i)
        if (rd32(f->data + f->h.overlays + 8u * i) == at) return (int64_t)i;
    return -1;
}

static void amx_function_header(const amx_file *f, xx_buf_t *out, uint64_t at, int overlay_mode)
{
    uint32_t i;
    int named = 0;
    uint64_t key = at;
    xx_buf_appendf(out, "\n");
    if (overlay_mode) {
        /* publics and the entry point name overlays */
        int64_t ovl = amx_overlay_at(f, at);
        if (ovl < 0) {
            xx_buf_appendf(out, "; function at 0x%08llX\n", (unsigned long long)at);
            return;
        }
        xx_buf_appendf(out, "; overlay %lld\n", (long long)ovl);
        key = (uint64_t)ovl;
    }
    if (f->h.cip != 0xFFFFFFFFu && f->h.cip == key) {
        xx_buf_appendf(out, "; entry point (main)\n");
        named = 1;
    }
    for (i = 0; i < f->public_count; ++i)
        if (f->publics[i].address == key) {
            xx_buf_appendf(out, "; public %s\n", f->publics[i].name);
            named = 1;
        }
    if (!named && !overlay_mode) xx_buf_appendf(out, "; function at 0x%08llX\n", (unsigned long long)at);
}

xxbyte_status xxbyte_amx_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    amx_file f;
    xxbyte_status st;
    uint8_t *image = NULL;
    const uint8_t *code;
    size_t code_size, data_size, image_size, pos;
    uint64_t *starts = NULL;
    uint32_t start_count = 0, start_cap = 0, c, i;
    int overlay_mode;
    memset(&f, 0, sizeof(f));
    st = xxbyte_amx_parse_header(data, size, &f.h);
    if (st != XXBYTE_STATUS_OK) return st;
    f.data = data;
    f.size = size;
    f.mode = mode == XXBYTE_MODE_AUTO ? f.h.mode : mode;
    c = XXBYTE_AMX_MODE_CELL(f.mode);
    overlay_mode = f.h.file_version >= 10 && (f.h.flags & XXBYTE_AMX_FLAG_OVERLAY);

    xx_buf_appendf(out, "; Pawn AMX file version %u (AMX version %u), %u-bit cells, mode %s (0x%X)\n", (unsigned)f.h.file_version, (unsigned)f.h.amx_version,
                   (unsigned)(8u * f.h.cell_size), xxbyte_amx_mode_name(f.mode) ? xxbyte_amx_mode_name(f.mode) : "?", (unsigned)f.mode);
    xx_buf_appendf(out, "; flags 0x%04X", (unsigned)f.h.flags);
    if (f.h.file_version <= 10) {
        if (f.h.flags & XXBYTE_AMX_FLAG_OVERLAY && f.h.file_version == 10) xx_buf_append_str(out, " overlays");
        if (f.h.flags & XXBYTE_AMX_FLAG_DEBUG) xx_buf_append_str(out, " debug");
        if (f.h.flags & XXBYTE_AMX_FLAG_COMPACT) xx_buf_append_str(out, " compact");
        if (f.h.flags & XXBYTE_AMX_FLAG_SLEEP) xx_buf_append_str(out, " sleep");
        if (f.h.flags & XXBYTE_AMX_FLAG_NOCHECKS_V10) xx_buf_append_str(out, " nochecks");
    } else {
        if (f.h.flags & XXBYTE_AMX_FLAG_OVERLAY) xx_buf_append_str(out, " overlays");
        if (f.h.flags & XXBYTE_AMX_FLAG_DEBUG) xx_buf_append_str(out, " debug");
        if (f.h.flags & XXBYTE_AMX_FLAG_NOCHECKS) xx_buf_append_str(out, " nochecks");
        if (f.h.flags & XXBYTE_AMX_FLAG_SLEEP) xx_buf_append_str(out, " sleep");
        if (f.h.flags & XXBYTE_AMX_FLAG_CRYPT) xx_buf_append_str(out, " encrypted");
    }
    if (f.h.flags & XXBYTE_AMX_FLAG_DSEG_INIT) xx_buf_append_str(out, " dseg-init");
    xx_buf_appendf(out, "\n; size 0x%X, cod 0x%X, dat 0x%X, hea 0x%X, stp 0x%X, cip ", (unsigned)f.h.size, (unsigned)f.h.cod, (unsigned)f.h.dat, (unsigned)f.h.hea,
                   (unsigned)f.h.stp);
    if (f.h.cip == 0xFFFFFFFFu) xx_buf_append_str(out, "none\n");
    else xx_buf_appendf(out, "0x%X\n", (unsigned)f.h.cip);
    if (f.h.file_version >= 11 && (f.h.flags & XXBYTE_AMX_FLAG_CRYPT)) {
        xx_buf_append_str(out, "; encrypted script: code not listed\n");
        return xx_buf_ok(out) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    amx_table(&f, out, overlay_mode ? "publics (overlay index)" : "publics", f.h.publics, f.h.natives, 0);
    amx_table(&f, out, "natives", f.h.natives, f.h.libraries, 1);
    amx_table(&f, out, "libraries", f.h.libraries, f.h.pubvars, 1);
    amx_table(&f, out, "public variables", f.h.pubvars, f.h.tags, 0);
    amx_table(&f, out, "tags", f.h.tags, f.h.file_version >= 10 ? f.h.overlays : f.h.nametable, 2);
    if (f.h.file_version >= 10) {
        uint32_t n = (f.h.nametable - f.h.overlays) / 8u;
        xx_buf_appendf(out, "; overlays: %u\n", (unsigned)n);
        for (i = 0; i < n; ++i)
            xx_buf_appendf(out, ";   %4u  offset 0x%08X  size 0x%X\n", (unsigned)i, (unsigned)rd32(data + f.h.overlays + 8u * i),
                           (unsigned)rd32(data + f.h.overlays + 8u * i + 4u));
    }
    if (!xx_buf_ok(out)) return XXBYTE_STATUS_OUT_OF_MEMORY;

    /* the memory image of code and data */
    image_size = f.h.hea - f.h.cod;
    if (f.h.file_version <= 10 && (f.h.flags & XXBYTE_AMX_FLAG_COMPACT)) {
        /* every cell of the image takes at least one encoded byte (Pawn's
         * expand() requires the cell count to match exactly): a larger image
         * cannot come from this file and would only allocate up to 4 GiB */
        if ((uint64_t)image_size > (uint64_t)(f.h.size - f.h.cod) * f.h.cell_size) {
            xx_buf_append_str(out, "; compact encoding does not expand\n");
            return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
        image = (uint8_t *)xx_mem_alloc(image_size ? image_size : 1u);
        if (!image) return XXBYTE_STATUS_OUT_OF_MEMORY;
        st = xxbyte_amx_expand(data + f.h.cod, f.h.size - f.h.cod, f.h.cell_size, image, image_size);
        if (st != XXBYTE_STATUS_OK) {
            xx_mem_free(image);
            xx_buf_append_str(out, "; compact encoding does not expand\n");
            return st;
        }
        code = image;
    } else {
        code = data + f.h.cod;
    }
    code_size = f.h.dat - f.h.cod;
    data_size = f.h.hea - f.h.dat;

    f.publics = amx_load(&f, f.h.publics, f.h.natives, &f.public_count);
    f.natives = amx_load(&f, f.h.natives, f.h.libraries, &f.native_count);
    if ((!f.publics && amx_count(&f, f.h.publics, f.h.natives)) || (!f.natives && amx_count(&f, f.h.natives, f.h.libraries))) {
        st = XXBYTE_STATUS_OUT_OF_MEMORY;
        goto done;
    }

    /* function starts: the entry point, publics (code addresses), overlays
     * and every proc of a linear sweep */
#define ADD_START(a)                                                                                         \
    do {                                                                                                     \
        if ((a) < code_size && start_count < AMX_MAX_STARTS) {                                               \
            if (start_count == start_cap) {                                                                  \
                uint32_t cap = start_cap ? start_cap * 2u : 64u;                                             \
                uint64_t *q = (uint64_t *)xx_mem_realloc(starts, sizeof(uint64_t) * cap);                    \
                if (!q) {                                                                                    \
                    st = XXBYTE_STATUS_OUT_OF_MEMORY;                                                        \
                    goto done;                                                                               \
                }                                                                                            \
                starts = q;                                                                                  \
                start_cap = cap;                                                                             \
            }                                                                                                \
            starts[start_count++] = (a);                                                                     \
        }                                                                                                    \
    } while (0)
    ADD_START((uint64_t)0);
    if (!overlay_mode) {
        if (f.h.cip != 0xFFFFFFFFu) ADD_START((uint64_t)f.h.cip);
        for (i = 0; i < f.public_count; ++i) ADD_START(f.publics[i].address);
    } else {
        uint32_t n = (f.h.nametable - f.h.overlays) / 8u;
        for (i = 0; i < n; ++i) ADD_START((uint64_t)rd32(data + f.h.overlays + 8u * i));
    }
    if (xxbyte_check_mode(XXBYTE_FAMILY_AMX, f.mode) == XXBYTE_STATUS_OK) {
        for (pos = 0; pos + c <= code_size;) {
            xxbyte_instruction insn;
            if (xxbyte_decode(XXBYTE_FAMILY_AMX, f.mode, code + pos, code_size - pos, pos, &insn) != XXBYTE_STATUS_OK) {
                pos += c;
                continue;
            }
            if (insn.mnemonic && strcmp(insn.mnemonic, "proc") == 0) ADD_START((uint64_t)pos);
            pos += insn.size;
        }
    }
#undef ADD_START
    if (start_count) qsort(starts, start_count, sizeof(uint64_t), cmp_u64); /* starts is NULL when the code is empty */

    xx_buf_appendf(out, "\n; code: 0x%llX bytes\n", (unsigned long long)code_size);
    for (i = 0; i < start_count; ++i) {
        uint64_t from = starts[i], to = code_size;
        uint32_t j = i + 1;
        while (j < start_count && starts[j] == from) ++j;
        if (j < start_count) to = starts[j];
        if (from != 0 || to != 0) amx_function_header(&f, out, from, overlay_mode);
        st = xxbyte_disasm_buf_ex(XXBYTE_FAMILY_AMX, f.mode, NULL, code + from, (size_t)(to - from), from, listing_flags, amx_resolve, &f, out);
        if (st != XXBYTE_STATUS_OK) goto done;
        i = j - 1;
    }
    if (code_size % c) {
        xx_buf_append_str(out, "; code size is not a multiple of the cell size\n");
    }

    xx_buf_appendf(out, "\n; data: 0x%llX bytes\n", (unsigned long long)data_size);
    for (pos = 0; pos < data_size; pos += 16) {
        size_t k, n = data_size - pos < 16 ? data_size - pos : 16;
        const uint8_t *d = code + code_size + pos;
        if (!(listing_flags & XXBYTE_LISTING_NO_ADDRESS)) xx_buf_appendf(out, "%08llX  ", (unsigned long long)pos);
        for (k = 0; k < 16; ++k) {
            if (k < n) xx_buf_appendf(out, "%02X ", (unsigned)d[k]);
            else xx_buf_append_str(out, "   ");
        }
        xx_buf_append_char(out, ' ');
        for (k = 0; k < n; ++k) xx_buf_append_char(out, d[k] >= 0x20u && d[k] < 0x7Fu ? (char)d[k] : '.');
        xx_buf_append_char(out, '\n');
        if (!xx_buf_ok(out)) break;
    }
    st = xx_buf_ok(out) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
done:
    xx_mem_free(starts);
    xx_mem_free(f.publics);
    xx_mem_free(f.natives);
    xx_mem_free(image);
    return st;
}

#endif
