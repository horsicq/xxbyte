/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Solana sBPF containers (xxbyte_disasm_file, XXBYTE_FAMILY_SBPF): ELF
 * programs as the solana-sbpf 0.32 loader and static analysis show them
 * (elf.rs Executable::load with symbol and section labels, static_analysis.rs
 * Analysis::from_executable and Analysis::disassemble; read for facts),
 * and raw programs one instruction per slot. Every read is bounds-checked.
 */

#include "xxbyte_sbpf_internal.h"

#if XXBYTE_USE_SBPF

#include "xxbyte/xxbyte_xxfc.h"

#include <xxfclib/memory/xx_memory.h>

#include <stdio.h>
#include <stdlib.h>

#define SLOT XXBYTE_SBPF_SLOT_SIZE
#define SB_NONE 0xFFFFFFFFu

/* ------------------------------------------------------------------ */
/* ELF64 little-endian reading. */

#define ELF_SHT_SYMTAB 2u
#define ELF_SHT_STRTAB 3u
#define ELF_SHT_DYNAMIC 6u
#define ELF_SHT_NOBITS 8u
#define ELF_SHT_DYNSYM 11u
#define ELF_PT_LOAD 1u
#define ELF_PT_DYNAMIC 2u
#define ELF_PF_R 4u
#define ELF_STT_FUNC 2u
#define ELF_DT_SYMTAB 6
#define ELF_DT_REL 17
#define ELF_DT_RELSZ 18
#define ELF_DT_RELENT 19
#define R_BPF_64_64 1u
#define R_BPF_64_RELATIVE 8u
#define R_BPF_64_32 10u

typedef struct elf_file {
    const uint8_t *data;
    size_t size;
    uint64_t entry;
    uint64_t phoff;
    uint64_t shoff;
    uint32_t phentsize;
    uint32_t phnum;
    uint32_t shentsize;
    uint32_t shnum;
    uint32_t shstrndx;
} elf_file;

typedef struct elf_shdr {
    uint32_t name;
    uint32_t type;
    uint64_t flags;
    uint64_t addr;
    uint64_t offset;
    uint64_t size;
    uint32_t link;
    uint32_t info;
} elf_shdr;

typedef struct elf_phdr {
    uint32_t type;
    uint32_t flags;
    uint64_t offset;
    uint64_t vaddr;
    uint64_t filesz;
    uint64_t memsz;
} elf_phdr;

typedef struct elf_sym {
    uint32_t name;
    uint32_t info;
    uint32_t shndx;
    uint64_t value;
} elf_sym;

static int elf_has(const elf_file *e, uint64_t offset, uint64_t length)
{
    return offset <= e->size && length <= e->size - offset;
}

static uint64_t elf_get(const elf_file *e, uint64_t offset, unsigned bytes)
{
    const uint8_t *p = e->data + offset;
    uint64_t value = 0;
    unsigned i;

    for (i = 0; i < bytes; ++i) {
        value |= (uint64_t)p[i] << (8u * i);
    }
    return value;
}

static void elf_open(const uint8_t *data, size_t size, elf_file *e)
{
    memset(e, 0, sizeof(*e));
    e->data = data;
    e->size = size;
    e->entry = elf_get(e, 24, 8);
    e->phoff = elf_get(e, 32, 8);
    e->shoff = elf_get(e, 40, 8);
    e->phentsize = (uint32_t)elf_get(e, 54, 2);
    e->phnum = (uint32_t)elf_get(e, 56, 2);
    e->shentsize = (uint32_t)elf_get(e, 58, 2);
    e->shnum = (uint32_t)elf_get(e, 60, 2);
    e->shstrndx = (uint32_t)elf_get(e, 62, 2);
    if (e->shentsize < 64u) {
        e->shnum = 0;
    }
    if (e->phentsize < 56u) {
        e->phnum = 0;
    }
}

static int elf_section(const elf_file *e, uint32_t index, elf_shdr *s)
{
    uint64_t at;

    memset(s, 0, sizeof(*s));
    if (index >= e->shnum || e->shoff > e->size || (uint64_t)index > (e->size - e->shoff) / e->shentsize) {
        return 0;
    }
    at = e->shoff + (uint64_t)index * e->shentsize;
    if (!elf_has(e, at, 64u)) {
        return 0;
    }
    s->name = (uint32_t)elf_get(e, at, 4);
    s->type = (uint32_t)elf_get(e, at + 4, 4);
    s->flags = elf_get(e, at + 8, 8);
    s->addr = elf_get(e, at + 16, 8);
    s->offset = elf_get(e, at + 24, 8);
    s->size = elf_get(e, at + 32, 8);
    s->link = (uint32_t)elf_get(e, at + 40, 4);
    s->info = (uint32_t)elf_get(e, at + 44, 4);
    return 1;
}

static const uint8_t *elf_section_data(const elf_file *e, const elf_shdr *s)
{
    if (s->type == ELF_SHT_NOBITS || !elf_has(e, s->offset, s->size)) {
        return NULL;
    }
    return e->data + s->offset;
}

static int elf_segment(const elf_file *e, uint32_t index, elf_phdr *p)
{
    uint64_t at;

    memset(p, 0, sizeof(*p));
    if (index >= e->phnum || e->phoff > e->size || (uint64_t)index > (e->size - e->phoff) / e->phentsize) {
        return 0;
    }
    at = e->phoff + (uint64_t)index * e->phentsize;
    if (!elf_has(e, at, 56u)) {
        return 0;
    }
    p->type = (uint32_t)elf_get(e, at, 4);
    p->flags = (uint32_t)elf_get(e, at + 4, 4);
    p->offset = elf_get(e, at + 8, 8);
    p->vaddr = elf_get(e, at + 16, 8);
    p->filesz = elf_get(e, at + 32, 8);
    p->memsz = elf_get(e, at + 40, 8);
    return 1;
}

/* Elf64::get_string_in_section: the NUL must come within
 * [offset, min(section end, offset + maximum)) of a STRTAB section, and
 * that range must lie in the file. */
static const char *elf_str_in(const elf_file *e, const elf_shdr *s, uint64_t offset, uint64_t maximum)
{
    uint64_t start;
    uint64_t end;

    if (s->type != ELF_SHT_STRTAB || s->offset > UINT64_MAX - offset || s->offset > UINT64_MAX - s->size) {
        return NULL;
    }
    start = s->offset + offset;
    if (start > UINT64_MAX - maximum) {
        return NULL;
    }
    end = s->offset + s->size;
    if (end > start + maximum) {
        end = start + maximum;
    }
    if (start > end || end > e->size || memchr(e->data + start, 0, (size_t)(end - start)) == NULL) {
        return NULL;
    }
    return (const char *)e->data + start;
}

static const char *elf_str_at(const elf_file *e, uint32_t index, uint64_t offset, uint64_t maximum)
{
    elf_shdr s;
    return elf_section(e, index, &s) ? elf_str_in(e, &s, offset, maximum) : NULL;
}

#define SB_SECTION_NAME_MAX 16u
#define SB_SYMBOL_NAME_MAX 64u
#define SB_DEBUG_NAME_MAX 255u

static uint32_t elf_find_section(const elf_file *e, const char *name, elf_shdr *s)
{
    uint32_t i;

    for (i = 1; i < e->shnum; ++i) {
        const char *n;
        if (elf_section(e, i, s) && (n = elf_str_at(e, e->shstrndx, s->name, SB_SECTION_NAME_MAX)) != NULL && strcmp(n, name) == 0) {
            return i;
        }
    }
    memset(s, 0, sizeof(*s));
    return 0;
}

static uint64_t elf_sym_count(const elf_file *e, const elf_shdr *symtab)
{
    if ((symtab->type != ELF_SHT_SYMTAB && symtab->type != ELF_SHT_DYNSYM) || elf_section_data(e, symtab) == NULL) {
        return 0;
    }
    return symtab->size / 24u;
}

static int elf_symbol(const elf_file *e, const elf_shdr *symtab, uint64_t index, elf_sym *sym)
{
    uint64_t at;

    memset(sym, 0, sizeof(*sym));
    if (index >= elf_sym_count(e, symtab)) {
        return 0;
    }
    at = symtab->offset + index * 24u;
    sym->name = (uint32_t)elf_get(e, at, 4);
    sym->info = (uint32_t)elf_get(e, at + 4, 1);
    sym->shndx = (uint32_t)elf_get(e, at + 6, 2);
    sym->value = elf_get(e, at + 8, 8);
    return 1;
}

/* ------------------------------------------------------------------ */
/* Text output helpers (the demangler writes through these). */

typedef struct name_out {
    char *buffer;
    size_t size;
    size_t length;
} name_out;

static void name_str(name_out *o, const char *text)
{
    for (; *text != '\0'; ++text) {
        if (o->length + 1u < o->size) {
            o->buffer[o->length] = *text;
        }
        ++o->length;
    }
}

static size_t name_done(name_out *o)
{
    if (o->size == 0) {
        return 0;
    }
    o->buffer[o->length < o->size ? o->length : o->size - 1u] = '\0';
    return o->length;
}

/*
 * Rust legacy symbol demangling as rustc-demangle's Display shows it (the
 * hash element kept): "_ZN13relative_call12function_sum17h0123456789abcdefE"
 * is "relative_call::function_sum::h0123456789abcdef". Returns 0, writing
 * nothing, when name is not such a symbol.
 */
static int sol_demangle(const char *name, name_out *o)
{
    static const struct {
        const char *escape;
        char c;
    } escapes[] = {
        {"$SP$", '@'}, {"$BP$", '*'}, {"$RF$", '&'}, {"$LT$", '<'}, {"$GT$", '>'}, {"$LP$", '('}, {"$RP$", ')'}, {"$C$", ','},
    };
    const char *p = name;
    const char *end;
    size_t length = strlen(name);
    name_out check;
    int pass;

    if (strncmp(p, "__ZN", 4) == 0) {
        p += 4;
    } else if (strncmp(p, "_ZN", 3) == 0) {
        p += 3;
    } else if (strncmp(p, "ZN", 2) == 0) {
        p += 2;
    } else {
        return 0;
    }
    end = name + length;
    if (end == p || end[-1] != 'E') {
        return 0;
    }
    --end;
    /* The first pass validates, the second writes. */
    for (pass = 0; pass < 2; ++pass) {
        const char *q = p;
        name_out *out = o;
        char dummy[1];
        int first = 1;
        if (pass == 0) {
            check.buffer = dummy;
            check.size = 0;
            check.length = 0;
            out = &check;
        }
        while (q < end) {
            size_t n = 0;
            const char *ident;
            const char *ident_end;
            if (*q < '0' || *q > '9') {
                return 0;
            }
            while (q < end && *q >= '0' && *q <= '9') {
                n = n * 10u + (size_t)(*q - '0');
                if (n > length) {
                    return 0;
                }
                ++q;
            }
            if (n == 0 || n > (size_t)(end - q)) {
                return 0;
            }
            ident = q;
            ident_end = q + n;
            q = ident_end;
            if (!first) {
                name_str(out, "::");
            }
            first = 0;
            if (ident_end - ident >= 2 && ident[0] == '_' && ident[1] == '$') {
                ++ident;
            }
            while (ident < ident_end) {
                char one[2] = {0, 0};
                if (*ident == '.') {
                    if (ident + 1 < ident_end && ident[1] == '.') {
                        name_str(out, "::");
                        ident += 2;
                    } else {
                        name_str(out, ".");
                        ++ident;
                    }
                    continue;
                }
                if (*ident == '$') {
                    size_t k;
                    int matched = 0;
                    for (k = 0; k < sizeof(escapes) / sizeof(escapes[0]); ++k) {
                        size_t e = strlen(escapes[k].escape);
                        if ((size_t)(ident_end - ident) >= e && strncmp(ident, escapes[k].escape, e) == 0) {
                            one[0] = escapes[k].c;
                            name_str(out, one);
                            ident += e;
                            matched = 1;
                            break;
                        }
                    }
                    if (!matched && ident_end - ident >= 5 && ident[1] == 'u') {
                        const char *close = ident + 2;
                        unsigned value = 0;
                        while (close < ident_end && *close != '$' && close - ident < 10) {
                            char h = *close;
                            unsigned digit = h >= '0' && h <= '9' ? (unsigned)(h - '0') : h >= 'a' && h <= 'f' ? (unsigned)(h - 'a' + 10) : 16u;
                            if (digit == 16u) {
                                return 0;
                            }
                            value = value * 16u + digit;
                            ++close;
                        }
                        if (close < ident_end && *close == '$' && value >= 0x20 && value < 0x7F) {
                            one[0] = (char)value;
                            name_str(out, one);
                            ident = close + 1;
                            matched = 1;
                        }
                    }
                    if (!matched) {
                        return 0;
                    }
                    continue;
                }
                one[0] = *ident++;
                name_str(out, one);
            }
        }
    }
    return 1;
}


/* ------------------------------------------------------------------ */
/* The function registry (FunctionRegistry: key -> name, pc). */

typedef struct sb_fn {
    uint32_t key;
    uint32_t used;
    uint64_t pc;
    const char *name; /* NULL: "function_<pc>" */
} sb_fn;

typedef struct sb_ctx {
    uint32_t version;
    uint64_t slots;
    uint8_t *code;
    uint8_t *full;     /* v0..v2: the relocated copy of the whole file */
    uint64_t full_size;
    sb_fn *table; /* open addressing by key */
    size_t capacity;
    size_t count;
    /* analysis */
    uint8_t *flags;          /* per slot: 1 instruction start, 2 block start, 4 function */
    uint32_t *node_of;       /* per slot: node index or SB_NONE */
    const char **fn_name;    /* per slot with flag 4: the function name (NULL: function_<pc>) */
    uint32_t *src_count;     /* per node */
    uint32_t *src_first;     /* per node: the first source's pc */
    uint8_t *node_last_ja;   /* per node: its last instruction is ja */
    size_t node_count;
    uint64_t super_root;
    int super_root_node;     /* the analysis made the super_root node */
} sb_ctx;

static uint32_t sb_pc_key(uint64_t pc)
{
    uint8_t bytes[8];
    unsigned i;

    for (i = 0; i < 8; ++i) {
        bytes[i] = (uint8_t)(pc >> (8u * i));
    }
    return xxbyte_sbpf_hash(bytes, sizeof(bytes));
}

static uint32_t sb_entry_key(void)
{
    return xxbyte_sbpf_hash("entrypoint", 10);
}

static sb_fn *sb_find(const sb_ctx *c, uint32_t key)
{
    size_t i;

    if (c->capacity == 0) {
        return NULL;
    }
    for (i = (key * 2654435761u) & (c->capacity - 1u);; i = (i + 1u) & (c->capacity - 1u)) {
        if (!c->table[i].used) {
            return NULL;
        }
        if (c->table[i].key == key) {
            return &c->table[i];
        }
    }
}

static int sb_grow(sb_ctx *c)
{
    size_t capacity = c->capacity == 0 ? 64u : c->capacity * 2u;
    sb_fn *table = (sb_fn *)xx_mem_calloc(capacity, sizeof(sb_fn));
    size_t i;

    if (table == NULL) {
        return 0;
    }
    for (i = 0; i < c->capacity; ++i) {
        if (c->table[i].used) {
            size_t j = (c->table[i].key * 2654435761u) & (capacity - 1u);
            while (table[j].used) {
                j = (j + 1u) & (capacity - 1u);
            }
            table[j] = c->table[i];
        }
    }
    xx_mem_free(c->table);
    c->table = table;
    c->capacity = capacity;
    return 1;
}

/* register_function: the first name of a key stays (a key naming another
 * pc is a collision the loader rejects; the file is listed anyway). */
static int sb_register(sb_ctx *c, uint32_t key, const char *name, uint64_t pc)
{
    size_t i;

    if (sb_find(c, key) != NULL) {
        return 1;
    }
    if ((c->count + 1u) * 2u > c->capacity && !sb_grow(c)) {
        return 0;
    }
    for (i = (key * 2654435761u) & (c->capacity - 1u); c->table[i].used; i = (i + 1u) & (c->capacity - 1u)) {
    }
    c->table[i].used = 1;
    c->table[i].key = key;
    c->table[i].pc = pc;
    c->table[i].name = name;
    ++c->count;
    return 1;
}

/* register_function_hashed_legacy: "entrypoint" by its name's hash, every
 * other function by the hash of its pc. */
static int sb_register_legacy(sb_ctx *c, const char *name, uint64_t pc)
{
    uint32_t key = name != NULL && strcmp(name, "entrypoint") == 0 ? sb_entry_key() : sb_pc_key(pc);
    return sb_register(c, key, name, pc);
}

static void sb_unregister(sb_ctx *c, uint32_t key)
{
    sb_fn *f = sb_find(c, key);
    size_t i;
    size_t j;

    if (f == NULL) {
        return;
    }
    i = (size_t)(f - c->table);
    c->table[i].used = 0;
    --c->count;
    for (j = (i + 1u) & (c->capacity - 1u); c->table[j].used; j = (j + 1u) & (c->capacity - 1u)) {
        sb_fn moved = c->table[j];
        c->table[j].used = 0;
        --c->count;
        (void)sb_register(c, moved.key, moved.name, moved.pc);
    }
}

/* Writes into the relocated file copy (a write outside fails the crate's
 * load; here it is skipped). */
static void sb_put32(sb_ctx *c, uint64_t offset, uint32_t value)
{
    unsigned i;

    if (offset > c->full_size || c->full_size - offset < 4) {
        return;
    }
    for (i = 0; i < 4; ++i) {
        c->full[offset + i] = (uint8_t)(value >> (8u * i));
    }
}

static int sb_get32(const sb_ctx *c, uint64_t offset, uint32_t *value)
{
    if (offset > c->full_size || c->full_size - offset < 4) {
        return 0;
    }
    *value = xxbyte_u32le(c->full + offset);
    return 1;
}

static uint64_t sb_dynamic(const elf_file *e, uint64_t table_offset, uint64_t table_size, int64_t tag)
{
    uint64_t k;

    for (k = 0; k + 16u <= table_size; k += 16u) {
        int64_t t = (int64_t)elf_get(e, table_offset + k, 8);
        if (t == 0) {
            break;
        }
        if (t == tag) {
            return elf_get(e, table_offset + k + 8u, 8);
        }
    }
    return 0;
}

/* Executable::relocate on the file copy, filling the registry (v0..v2). */
static int sb_relocate(sb_ctx *c, const elf_file *e, const elf_shdr *text)
{
    uint64_t i;
    uint64_t dyn_offset = 0;
    uint64_t dyn_size = 0;
    uint32_t k;
    elf_shdr s;
    elf_phdr p;

    /* Program-counter-relative calls: "function_<target>". */
    for (i = 0; i < c->slots; ++i) {
        const uint8_t *insn = c->full + text->offset + i * SLOT;
        int32_t imm = (int32_t)xxbyte_u32le(insn + 4);
        if (insn[0] == 0x85 && imm != -1) {
            int64_t target = (int64_t)i + 1 + imm;
            if (target >= 0 && (uint64_t)target < c->slots) {
                if (!sb_register(c, sb_pc_key((uint64_t)target), NULL, (uint64_t)target)) {
                    return 0;
                }
                sb_put32(c, text->offset + i * SLOT + 4, sb_pc_key((uint64_t)target));
            }
        }
    }

    /* The dynamic relocations: DT_REL of PT_DYNAMIC, else SHT_DYNAMIC. */
    for (k = 0; k < e->phnum; ++k) {
        if (elf_segment(e, k, &p) && p.type == ELF_PT_DYNAMIC && elf_has(e, p.offset, p.filesz)) {
            dyn_offset = p.offset;
            dyn_size = p.filesz;
            break;
        }
    }
    if (dyn_size == 0) {
        for (k = 1; k < e->shnum; ++k) {
            if (elf_section(e, k, &s) && s.type == ELF_SHT_DYNAMIC && elf_section_data(e, &s) != NULL) {
                dyn_offset = s.offset;
                dyn_size = s.size;
                break;
            }
        }
    }
    if (dyn_size != 0) {
        uint64_t rel = sb_dynamic(e, dyn_offset, dyn_size, ELF_DT_REL);
        uint64_t relsz = sb_dynamic(e, dyn_offset, dyn_size, ELF_DT_RELSZ);
        uint64_t relent = sb_dynamic(e, dyn_offset, dyn_size, ELF_DT_RELENT);
        uint64_t symtab_vaddr = sb_dynamic(e, dyn_offset, dyn_size, ELF_DT_SYMTAB);
        uint64_t rel_offset = 0;
        int have_rel = 0;
        elf_shdr dynsym;
        elf_shdr dynstr;
        uint32_t dynstr_index = elf_find_section(e, ".dynstr", &dynstr);

        memset(&dynsym, 0, sizeof(dynsym));
        if (symtab_vaddr != 0) {
            for (k = 1; k < e->shnum; ++k) {
                if (elf_section(e, k, &s) && s.addr == symtab_vaddr) {
                    dynsym = s;
                    break;
                }
            }
        }
        if (rel != 0 && relent == 16u && relsz != 0) {
            for (k = 0; k < e->phnum; ++k) {
                if (elf_segment(e, k, &p) && rel >= p.vaddr && rel - p.vaddr < p.memsz) {
                    rel_offset = rel - p.vaddr + p.offset;
                    have_rel = 1;
                    break;
                }
            }
            for (k = 1; !have_rel && k < e->shnum; ++k) {
                if (elf_section(e, k, &s) && s.addr == rel) {
                    rel_offset = s.offset;
                    have_rel = 1;
                }
            }
        }
        if (have_rel && elf_has(e, rel_offset, relsz)) {
            uint64_t n = relsz / relent;
            uint64_t text_end = text->offset + text->size;
            for (i = 0; i < n; ++i) {
                uint64_t at = rel_offset + i * relent;
                uint64_t r_offset = elf_get(e, at, 8);
                uint64_t info = elf_get(e, at + 8u, 8);
                uint32_t type = (uint32_t)(info & 0xFFFFFFFFu);
                uint32_t symbol = (uint32_t)(info >> 32);
                uint64_t imm = r_offset + 4u;
                elf_sym sym;
                int in_text = r_offset >= text->offset && r_offset < text_end;

                if (type == R_BPF_64_64 && elf_symbol(e, &dynsym, symbol, &sym)) {
                    uint32_t low = 0;
                    uint64_t address;
                    if (!sb_get32(c, imm, &low)) {
                        continue;
                    }
                    address = sym.value + low;
                    if (address < (UINT64_C(1) << 32)) {
                        address += UINT64_C(1) << 32;
                    }
                    sb_put32(c, imm, (uint32_t)address);
                    sb_put32(c, imm + SLOT, (uint32_t)(address >> 32));
                } else if (type == R_BPF_64_RELATIVE && in_text) {
                    uint32_t low = 0;
                    uint32_t high = 0;
                    uint64_t address;
                    if (!sb_get32(c, imm, &low) || !sb_get32(c, imm + SLOT, &high)) {
                        continue;
                    }
                    address = ((uint64_t)high << 32) | low;
                    if (address != 0) {
                        if (address < (UINT64_C(1) << 32)) {
                            address += UINT64_C(1) << 32;
                        }
                        sb_put32(c, imm, (uint32_t)address);
                        sb_put32(c, imm + SLOT, (uint32_t)(address >> 32));
                    }
                } else if (type == R_BPF_64_RELATIVE) {
                    /* outside .text: the legacy 64-bit form */
                    uint32_t low = 0;
                    uint64_t address;
                    if (!sb_get32(c, imm, &low)) {
                        continue;
                    }
                    address = (UINT64_C(1) << 32) + low;
                    if (r_offset <= c->full_size && c->full_size - r_offset >= 8) {
                        sb_put32(c, r_offset, (uint32_t)address);
                        sb_put32(c, r_offset + 4, (uint32_t)(address >> 32));
                    }
                } else if (type == R_BPF_64_32 && elf_symbol(e, &dynsym, symbol, &sym)) {
                    const char *name = dynstr_index != 0 ? elf_str_at(e, dynstr_index, sym.name, SB_SYMBOL_NAME_MAX) : NULL;
                    uint32_t key;
                    if (name == NULL) {
                        continue;
                    }
                    if ((sym.info & 0xFu) == ELF_STT_FUNC && sym.value != 0) {
                        uint64_t pc;
                        if (sym.value < text->addr || sym.value - text->addr >= text->size) {
                            continue;
                        }
                        pc = (sym.value - text->addr) / SLOT;
                        if (!sb_register_legacy(c, name, pc)) {
                            return 0;
                        }
                        key = strcmp(name, "entrypoint") == 0 ? sb_entry_key() : sb_pc_key(pc);
                    } else {
                        key = xxbyte_sbpf_hash(name, strlen(name));
                    }
                    sb_put32(c, imm, key);
                }
            }
        }
    }

    /* The function symbols of the symbol table (labels enabled). */
    {
        elf_shdr symtab;
        elf_shdr strtab;
        uint32_t strtab_index = elf_find_section(e, ".strtab", &strtab);
        uint64_t n;

        if (elf_find_section(e, ".symtab", &symtab) != 0 && strtab_index != 0) {
            n = elf_sym_count(e, &symtab);
            for (i = 0; i < n; ++i) {
                elf_sym sym;
                const char *name;
                if (!elf_symbol(e, &symtab, i, &sym) || (sym.info & 0xEFu) != 0x02u || sym.value < text->addr || sym.value - text->addr >= text->size) {
                    continue;
                }
                name = elf_str_at(e, strtab_index, sym.name, SB_DEBUG_NAME_MAX);
                if (name != NULL && !sb_register_legacy(c, name, (sym.value - text->addr) / SLOT)) {
                    return 0;
                }
            }
        }
    }

    /* The entrypoint. */
    if (e->entry >= text->addr && (e->entry - text->addr) % SLOT == 0) {
        uint32_t key = sb_entry_key();
        sb_unregister(c, key);
        if (!sb_register(c, key, "entrypoint", (e->entry - text->addr) / SLOT)) {
            return 0;
        }
    }
    return 1;
}

/* SBPFv3 and later: Executable::parse_debug_labels, labels from .symtab
 * keyed by pc; anything wrong with the tables means no labels at all. */
static int sb_range_ok(uint64_t a_start, uint64_t a_end, uint64_t b_start, uint64_t b_end)
{
    return a_end <= b_start || b_end <= a_start;
}

static int sb_debug_labels(sb_ctx *c, const elf_file *e, uint64_t vaddr)
{
    uint64_t shoff = elf_get(e, 40, 8);
    uint64_t shnum = elf_get(e, 60, 2);
    uint64_t phnum = elf_get(e, 56, 2);
    uint64_t shstrndx = elf_get(e, 62, 2);
    uint64_t table_end;
    elf_shdr names;
    elf_shdr symtab;
    elf_shdr strtab;
    int have_symtab = 0;
    int have_strtab = 0;
    uint64_t i;

    memset(&symtab, 0, sizeof(symtab));
    memset(&strtab, 0, sizeof(strtab));

    if (shoff > UINT64_MAX - 64u * shnum) {
        return 1;
    }
    table_end = shoff + 64u * shnum;
    if (!sb_range_ok(0, 64, shoff, table_end) || !sb_range_ok(64, 64 + 56u * phnum, shoff, table_end) || table_end > e->size || shoff % 8u != 0) {
        return 1;
    }
    if (shstrndx == 0 || shstrndx >= shnum) {
        return 1;
    }
    {
        elf_file whole = *e;
        whole.shoff = shoff;
        whole.shnum = (uint32_t)shnum;
        whole.shentsize = 64;
        if (!elf_section(&whole, (uint32_t)shstrndx, &names)) {
            return 1;
        }
        for (i = 0; i < shnum; ++i) {
            elf_shdr s;
            const char *n;
            if (!elf_section(&whole, (uint32_t)i, &s) || (n = elf_str_in(&whole, &names, s.name, SB_SECTION_NAME_MAX)) == NULL) {
                continue;
            }
            if (strcmp(n, ".strtab") == 0) {
                strtab = s;
                have_strtab = 1;
            }
            if (strcmp(n, ".symtab") == 0) {
                symtab = s;
                have_symtab = 1;
            }
        }
    }
    if (!have_symtab || !have_strtab || symtab.offset > UINT64_MAX - symtab.size || symtab.size % 24u != 0 || symtab.offset + symtab.size > e->size ||
        symtab.offset % 8u != 0) {
        return 1;
    }
    for (i = 0; i < symtab.size / 24u; ++i) {
        uint64_t at = symtab.offset + i * 24u;
        uint32_t st_name = (uint32_t)elf_get(e, at, 4);
        uint32_t st_info = (uint32_t)elf_get(e, at + 4, 1);
        uint64_t st_value = elf_get(e, at + 8, 8);
        uint64_t pc;
        const char *name;
        if ((st_info & ELF_STT_FUNC) == 0) {
            continue;
        }
        pc = (st_value > vaddr ? st_value - vaddr : 0) / SLOT;
        name = elf_str_in(e, &strtab, st_name, SB_DEBUG_NAME_MAX);
        if (name != NULL && !sb_register(c, (uint32_t)pc, name, pc)) {
            return 0;
        }
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/* Names as String::from_utf8_lossy shows them. */

static size_t sb_utf8_valid(const uint8_t *p, size_t n)
{
    /* the length of the valid sequence at p, or 0 */
    uint8_t c = p[0];
    size_t length;
    size_t i;
    uint8_t low = 0x80;
    uint8_t high = 0xBF;

    if (c < 0x80) {
        return 1;
    }
    if (c >= 0xC2 && c <= 0xDF) {
        length = 2;
    } else if (c >= 0xE0 && c <= 0xEF) {
        length = 3;
        if (c == 0xE0) {
            low = 0xA0;
        } else if (c == 0xED) {
            high = 0x9F;
        }
    } else if (c >= 0xF0 && c <= 0xF4) {
        length = 4;
        if (c == 0xF0) {
            low = 0x90;
        } else if (c == 0xF4) {
            high = 0x8F;
        }
    } else {
        return 0;
    }
    for (i = 1; i < length; ++i) {
        uint8_t lo = i == 1 ? low : 0x80;
        uint8_t hi = i == 1 ? high : 0xBF;
        if (i >= n || p[i] < lo || p[i] > hi) {
            return 0;
        }
    }
    return length;
}

/* The length of the maximal invalid prefix at p (at least 1). */
static size_t sb_utf8_bad(const uint8_t *p, size_t n)
{
    uint8_t c = p[0];
    size_t length = c >= 0xC2 && c <= 0xDF ? 2 : c >= 0xE0 && c <= 0xEF ? 3 : c >= 0xF0 && c <= 0xF4 ? 4 : 1;
    size_t i;

    for (i = 1; i < length && i < n; ++i) {
        uint8_t lo = 0x80;
        uint8_t hi = 0xBF;
        if (i == 1) {
            lo = c == 0xE0 ? 0xA0 : c == 0xF0 ? 0x90 : 0x80;
            hi = c == 0xED ? 0x9F : c == 0xF4 ? 0x8F : 0xBF;
        }
        if (p[i] < lo || p[i] > hi) {
            break;
        }
    }
    return i;
}

static void sb_lossy(const char *name, name_out *o)
{
    const uint8_t *p = (const uint8_t *)name;
    size_t n = strlen(name);

    while (n != 0) {
        size_t k = sb_utf8_valid(p, n);
        if (k == 0) {
            k = sb_utf8_bad(p, n);
            name_str(o, "\xEF\xBF\xBD");
        } else {
            char one[5];
            memcpy(one, p, k);
            one[k] = '\0';
            name_str(o, one);
        }
        p += k;
        n -= k;
    }
}

static void sb_dec(name_out *o, uint64_t value)
{
    char digits[24];
    snprintf(digits, sizeof(digits), "%llu", (unsigned long long)value);
    name_str(o, digits);
}

/* ------------------------------------------------------------------ */
/* Static analysis (Analysis::from_executable, without the data flow). */

#define SB_INSN 1u
#define SB_NODE 2u
#define SB_FUNC 4u

typedef struct sb_node {
    uint64_t pc;
    uint64_t end;         /* the last instruction's pc */
    uint32_t dest[2];
    uint32_t dest_count;
    uint32_t sources;     /* count, duplicates included */
    uint64_t first_source;
    uint32_t discovery;
    uint32_t lowlink;
    uint32_t scc;
    uint8_t on_stack;
    uint8_t external;
} sb_node;

typedef struct sb_analysis {
    uint8_t *flags;       /* per slot */
    uint32_t *node_of;    /* per slot */
    const char **names;   /* per slot: the function's registry name (NULL: function_<pc>) */
    sb_node *nodes;
    size_t node_count;
    uint64_t last;        /* the last instruction's pc */
    uint64_t super_root;
    int empty;
} sb_analysis;

static void sb_analysis_free(sb_analysis *a)
{
    xx_mem_free(a->flags);
    xx_mem_free(a->node_of);
    xx_mem_free((void *)a->names);
    xx_mem_free(a->nodes);
}

static void sb_add_source(sb_analysis *a, uint32_t node, uint64_t source)
{
    if (a->nodes[node].sources++ == 0) {
        a->nodes[node].first_source = source;
    }
}

static int sb_analyze(sb_ctx *c, sb_analysis *a, uint64_t text_size)
{
    uint64_t slots = c->slots;
    uint64_t *edge_dest = NULL;
    uint8_t *edge_count = NULL;
    uint32_t *stack = NULL;
    uint32_t *scc_stack = NULL;
    uint32_t *root_of = NULL;
    uint64_t p;
    size_t i;
    int ok = 0;
    int have = 0;

    memset(a, 0, sizeof(*a));
    a->super_root = slots + (text_size % SLOT != 0);
    if (slots == 0) {
        a->empty = 1;
        return 1;
    }
    if (slots > SIZE_MAX / 16u) {
        return 0;
    }
    a->flags = (uint8_t *)xx_mem_calloc((size_t)slots + 1u, 1);
    a->node_of = (uint32_t *)xx_mem_alloc(((size_t)slots + 1u) * sizeof(uint32_t));
    a->names = (const char **)xx_mem_calloc((size_t)slots + 1u, sizeof(const char *));
    edge_dest = (uint64_t *)xx_mem_alloc((size_t)slots * 2u * sizeof(uint64_t));
    edge_count = (uint8_t *)xx_mem_alloc((size_t)slots);
    if (a->flags == NULL || a->node_of == NULL || a->names == NULL || edge_dest == NULL || edge_count == NULL) {
        goto done;
    }
    memset(edge_count, 0xFF, (size_t)slots);
    for (p = 0; p < slots; ++p) {
        if (c->code[p * SLOT] == 0x18) {
            if (p + 1u >= slots) {
                break;
            }
            a->flags[p] |= SB_INSN;
            a->last = p;
            have = 1;
            ++p;
            continue;
        }
        a->flags[p] |= SB_INSN;
        a->last = p;
        have = 1;
    }
    if (!have) {
        a->empty = 1;
        ok = 1;
        goto done;
    }
    a->flags[0] |= SB_NODE;
    /* The functions: one per pc (two keys of one pc: the pc's own name
     * rather than "entrypoint"'s). */
    for (i = 0; i < c->capacity; ++i) {
        const sb_fn *f = &c->table[i];
        if (f->used && f->pc < slots) {
            int natural = c->version >= 3u ? f->key == (uint32_t)f->pc : f->key != sb_entry_key();
            if ((a->flags[f->pc] & SB_FUNC) == 0 || natural) {
                a->names[f->pc] = f->name;
            }
            a->flags[f->pc] |= SB_FUNC | SB_NODE;
        }
    }
    for (p = 0; p < slots; ++p) {
        sbpf_insn insn;
        const sbpf_op *op;
        uint64_t next = p + 1u;
        uint64_t target;

        if ((a->flags[p] & SB_INSN) == 0) {
            continue;
        }
        xxbyte_sbpf_read(c->code, p, &insn);
        target = (uint64_t)((int64_t)p + 1 + insn.off);
#define SB_MARK(pc)                    \
    do {                               \
        if ((pc) < slots) {            \
            a->flags[(pc)] |= SB_NODE; \
        }                              \
    } while (0)
        op = xxbyte_sbpf_lookup(c->version, insn.opc);
        if (insn.opc == 0x85) {
            uint32_t key = xxbyte_sbpf_call_key(c->version, p, insn.imm);
            uint64_t callee = 0;
            int known = 0;
            if (c->version >= 3u) {
                known = insn.src == 1;
                callee = key;
            } else {
                const sb_fn *f = sb_find(c, key);
                if (f != NULL) {
                    known = 1;
                    callee = f->pc;
                }
            }
            if (known) {
                SB_MARK(next);
                SB_MARK(callee);
                edge_count[p] = 1;
                edge_dest[2u * p] = next;
            }
        } else if (insn.opc == 0x8D) {
            SB_MARK(next);
            edge_count[p] = 1;
            edge_dest[2u * p] = next;
        } else if (insn.opc == 0x95) {
            SB_MARK(next);
            edge_count[p] = 0;
        } else if (insn.opc == 0x05) {
            SB_MARK(next);
            SB_MARK(target);
            edge_count[p] = 1;
            edge_dest[2u * p] = target;
        } else if (op != NULL && (op->format == XXBYTE_SBPF_FMT_JCC_K || op->format == XXBYTE_SBPF_FMT_JCC_X)) {
            SB_MARK(next);
            SB_MARK(target);
            edge_count[p] = 2;
            edge_dest[2u * p] = next;
            edge_dest[2u * p + 1u] = target;
        }
#undef SB_MARK
    }
    /* Nodes: block starts that are instruction starts. */
    for (p = 0; p < slots; ++p) {
        if ((a->flags[p] & (SB_INSN | SB_NODE)) != (SB_INSN | SB_NODE)) {
            a->flags[p] &= (uint8_t)~(SB_NODE | SB_FUNC);
        } else {
            ++a->node_count;
        }
    }
    a->nodes = (sb_node *)xx_mem_calloc(a->node_count + 1u, sizeof(sb_node));
    stack = (uint32_t *)xx_mem_alloc((a->node_count * 4u + 4u) * sizeof(uint32_t));
    scc_stack = (uint32_t *)xx_mem_alloc((a->node_count + 1u) * sizeof(uint32_t));
    root_of = (uint32_t *)xx_mem_alloc((a->node_count + 1u) * sizeof(uint32_t));
    if (a->nodes == NULL || stack == NULL || scc_stack == NULL || root_of == NULL) {
        goto done;
    }
    {
        size_t n = 0;
        for (p = 0; p <= slots; ++p) {
            a->node_of[p] = SB_NONE;
            if (p < slots && (a->flags[p] & SB_NODE) != 0) {
                a->node_of[p] = (uint32_t)n;
                a->nodes[n].pc = p;
                ++n;
            }
        }
    }
    /* Destinations: the block's edge, else the fall-through unless the next
     * block starts a function. */
    {
        uint64_t edge = 0;
        for (i = 0; i < a->node_count; ++i) {
            sb_node *node = &a->nodes[i];
            uint64_t end = i + 1u < a->node_count ? a->nodes[i + 1u].pc - 1u : a->last;
            uint64_t q;
            node->end = node->pc;
            for (q = node->pc; q <= end && q < slots; ++q) {
                if ((a->flags[q] & SB_INSN) != 0) {
                    node->end = q;
                }
            }
            while (edge < slots && edge_count[edge] == 0xFF) {
                ++edge;
            }
            if (edge < slots && edge <= end) {
                uint32_t k;
                for (k = 0; k < edge_count[edge]; ++k) {
                    uint64_t d = edge_dest[2u * edge + k];
                    if (d < slots && a->node_of[d] != SB_NONE) {
                        node->dest[node->dest_count++] = a->node_of[d];
                    }
                }
                ++edge;
                continue;
            }
            if (i + 1u < a->node_count && (a->flags[a->nodes[i + 1u].pc] & SB_FUNC) == 0) {
                node->dest[node->dest_count++] = (uint32_t)(i + 1u);
            }
        }
    }
    for (i = 0; i < a->node_count; ++i) {
        uint32_t k;
        for (k = 0; k < a->nodes[i].dest_count; ++k) {
            sb_add_source(a, a->nodes[i].dest[k], a->nodes[i].pc);
        }
    }
    /* Tarjan, iterative, in the crate's visiting order. */
    {
        sb_node *nodes = a->nodes;
        size_t depth = 0;
        uint32_t discovered = 0;
        uint32_t scc_id = 0;
        size_t scc_depth = 0;
        size_t next_v = 1;

        for (i = 0; i < a->node_count; ++i) {
            nodes[i].discovery = SB_NONE;
            nodes[i].lowlink = SB_NONE;
            nodes[i].scc = SB_NONE;
        }
        stack[depth++] = 0;
        stack[depth++] = 0;
        while (depth != 0) {
            uint32_t edge_index = stack[--depth];
            uint32_t v = stack[--depth];
            sb_node *node = &nodes[v];
            uint32_t j;
            int descended = 0;

            if (edge_index == 0) {
                node->discovery = discovered;
                node->lowlink = discovered;
                node->on_stack = 1;
                scc_stack[scc_depth++] = v;
                ++discovered;
            }
            for (j = edge_index; j < node->dest_count; ++j) {
                uint32_t w = node->dest[j];
                if (nodes[w].discovery == SB_NONE) {
                    stack[depth++] = v;
                    stack[depth++] = j + 1u;
                    stack[depth++] = w;
                    stack[depth++] = 0;
                    descended = 1;
                    break;
                }
                if (nodes[w].on_stack && nodes[w].discovery < node->lowlink) {
                    node->lowlink = nodes[w].discovery;
                }
            }
            if (descended) {
                continue;
            }
            if (node->discovery == node->lowlink) {
                uint32_t in_scc = 0;
                while (scc_depth != 0) {
                    uint32_t w = scc_stack[--scc_depth];
                    nodes[w].on_stack = 0;
                    nodes[w].scc = scc_id;
                    nodes[w].discovery = in_scc++;
                    if (w == v) {
                        break;
                    }
                }
                ++scc_id;
            }
            if (depth != 0) {
                uint32_t parent = stack[depth - 2u];
                if (node->lowlink < nodes[parent].lowlink) {
                    nodes[parent].lowlink = node->lowlink;
                }
            } else {
                while (next_v < a->node_count && nodes[next_v].discovery != SB_NONE) {
                    ++next_v;
                }
                if (next_v < a->node_count) {
                    stack[depth++] = (uint32_t)next_v;
                    stack[depth++] = 0;
                    ++next_v;
                }
            }
        }
        /* Components without sources outside them start functions: the
         * root is the member with the highest discovery index. */
        for (i = 0; i < scc_id; ++i) {
            root_of[i] = SB_NONE;
        }
        for (i = 0; i < a->node_count; ++i) {
            uint32_t *root = &root_of[nodes[i].scc];
            uint32_t k;
            if (*root == SB_NONE || nodes[i].discovery > nodes[*root].discovery) {
                *root = (uint32_t)i;
            }
            for (k = 0; k < nodes[i].dest_count; ++k) {
                if (nodes[nodes[i].dest[k]].scc != nodes[i].scc) {
                    nodes[nodes[i].dest[k]].external = 1;
                }
            }
        }
        for (i = 0; i < a->node_count; ++i) {
            if (nodes[i].external) {
                nodes[root_of[nodes[i].scc]].on_stack = 2;
            }
        }
        for (i = 0; i < scc_id; ++i) {
            uint32_t root = root_of[i];
            if (root != SB_NONE && nodes[root].on_stack != 2) {
                sb_add_source(a, root, a->super_root);
                if ((a->flags[nodes[root].pc] & SB_FUNC) == 0) {
                    a->flags[nodes[root].pc] |= SB_FUNC;
                    a->names[nodes[root].pc] = NULL;
                }
            }
        }
    }
    ok = 1;
done:
    xx_mem_free(edge_dest);
    xx_mem_free(edge_count);
    xx_mem_free(stack);
    xx_mem_free(scc_stack);
    xx_mem_free(root_of);
    return ok;
}

/* ------------------------------------------------------------------ */
/* Labels and names for the printer. */

typedef struct sb_print {
    const sb_ctx *c;
    const sb_analysis *a;
    uint64_t raw_slots; /* raw listing: every slot below this is lbb_<pc> */
    int raw;
} sb_print;

static void sb_function_label(const sb_analysis *a, uint64_t pc, name_out *o)
{
    const char *name = a->names[pc];
    char text[1024];
    name_out lossy;

    if (name == NULL) {
        name_str(o, "function_");
        sb_dec(o, pc);
        return;
    }
    lossy.buffer = text;
    lossy.size = sizeof(text);
    lossy.length = 0;
    sb_lossy(name, &lossy);
    name_done(&lossy);
    if (lossy.length >= sizeof(text) || !sol_demangle(text, o)) {
        sb_lossy(name, o);
    }
}

static const char *sb_block_label(void *user, uint64_t pc, char *buffer, size_t size)
{
    const sb_print *s = (const sb_print *)user;
    name_out o;

    o.buffer = buffer;
    o.size = size;
    o.length = 0;
    if (s->raw) {
        if (pc >= s->raw_slots) {
            return NULL;
        }
        name_str(&o, "lbb_");
        sb_dec(&o, pc);
        name_done(&o);
        return buffer;
    }
    if (s->a->empty) {
        return NULL;
    }
    if (pc == s->a->super_root) {
        name_str(&o, "super_root");
    } else if (pc < s->c->slots && s->a->node_of[pc] != SB_NONE) {
        if ((s->a->flags[pc] & SB_FUNC) != 0) {
            sb_function_label(s->a, pc, &o);
        } else {
            name_str(&o, "lbb_");
            sb_dec(&o, pc);
        }
    } else {
        return NULL;
    }
    name_done(&o);
    return buffer;
}

static const char *sb_function_name(void *user, uint32_t key, char *buffer, size_t size)
{
    const sb_print *s = (const sb_print *)user;
    const sb_fn *f;
    name_out o;

    if (s->raw || (f = sb_find(s->c, key)) == NULL) {
        return NULL;
    }
    o.buffer = buffer;
    o.size = size;
    o.length = 0;
    if (f->name == NULL) {
        name_str(&o, "function_");
        sb_dec(&o, f->pc);
    } else {
        sb_lossy(f->name, &o);
    }
    name_done(&o);
    return buffer;
}

/* ------------------------------------------------------------------ */
/* Listings. */

static xxbyte_status sb_print_insn(xx_buf_t *out, uint32_t version, const sbpf_insn *insn, sb_print *s, const char *prefix)
{
    sbpf_names names;

    names.user = s;
    names.block_label = sb_block_label;
    names.function_name = sb_function_name;
    if (!xx_buf_append_str(out, prefix) || !xxbyte_sbpf_print(out, version, insn, &names) || !xx_buf_append_char(out, '\n')) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    return XXBYTE_STATUS_OK;
}

static xxbyte_status sb_list_raw(uint32_t version, const uint8_t *data, size_t size, xx_buf_t *out)
{
    uint64_t n = size / SLOT;
    uint64_t pc = 0;
    sb_print s;
    sb_ctx c;
    sb_analysis a;

    memset(&s, 0, sizeof(s));
    memset(&c, 0, sizeof(c));
    memset(&a, 0, sizeof(a));
    s.c = &c;
    s.a = &a;
    s.raw = 1;
    s.raw_slots = n;
    while (pc < n) {
        sbpf_insn insn;
        uint64_t start = pc;
        char prefix[32];
        const sbpf_op *op;

        xxbyte_sbpf_read(data, pc, &insn);
        op = xxbyte_sbpf_lookup(version, insn.opc);
        if (op != NULL && op->format == XXBYTE_SBPF_FMT_LDDW) {
            if (pc + 1u >= n) {
                return xx_buf_appendf(out, "%llu: <truncated lddw>\n", (unsigned long long)pc) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
            }
            insn.imm = (int64_t)(((uint64_t)insn.imm & 0xFFFFFFFFu) | ((uint64_t)xxbyte_u32le(data + (pc + 1u) * SLOT + 4) << 32));
            ++pc;
        }
        ++pc;
        snprintf(prefix, sizeof(prefix), "%llu: ", (unsigned long long)start);
        if (sb_print_insn(out, version, &insn, &s, prefix) != XXBYTE_STATUS_OK) {
            return XXBYTE_STATUS_OUT_OF_MEMORY;
        }
    }
    return XXBYTE_STATUS_OK;
}

/* v0..v2: the text as the loader maps it (parse_ro_sections): .text,
 * .rodata, .data.rel.ro and .eh_frame of the relocated file placed at their
 * addresses in section order, a later one over an earlier one. */
static void sb_text_from_sections(sb_ctx *c, const elf_file *e, const elf_shdr *text)
{
    static const char *const names[4] = {".text", ".rodata", ".data.rel.ro", ".eh_frame"};
    uint64_t lo_text = text->addr;
    uint64_t hi_text = text->addr + text->size;
    uint32_t k;

    for (k = 0; k < e->shnum; ++k) {
        elf_shdr s;
        const char *name;
        uint64_t lo, hi;
        int wanted = 0;
        unsigned j;
        if (!elf_section(e, k, &s) || (name = elf_str_at(e, e->shstrndx, s.name, SB_SECTION_NAME_MAX)) == NULL) {
            continue;
        }
        for (j = 0; j < 4; ++j) {
            wanted |= strcmp(name, names[j]) == 0;
        }
        if (!wanted || s.type == ELF_SHT_NOBITS || !elf_has(e, s.offset, s.size) || s.addr > UINT64_MAX - s.size) {
            continue;
        }
        lo = s.addr > lo_text ? s.addr : lo_text;
        hi = s.addr + s.size < hi_text ? s.addr + s.size : hi_text;
        if (lo < hi) {
            memcpy(c->code + (lo - lo_text), c->full + s.offset + (lo - s.addr), (size_t)(hi - lo));
        }
    }
}

static int sb_error(xx_buf_t *out, const char *text)
{
    return xx_buf_appendf(out, "; error: %s\n", text) ? 1 : 0;
}

static xxbyte_status sb_list_elf(const uint8_t *data, size_t size, xx_buf_t *out)
{
    static const char *const version_names[5] = {"V0", "V1", "V2", "V3", "V4"};
    elf_file e;
    elf_shdr text;
    sb_ctx c;
    sb_analysis a;
    sb_print s;
    uint64_t text_offset;
    uint64_t text_size;
    uint64_t text_vaddr;
    uint32_t flags;
    xxbyte_status status = XXBYTE_STATUS_OK;
    uint64_t pc;
    uint64_t last_block = UINT64_MAX;
    int first = 1;
    int ok;

    if (size < 64u || data[4] != 2 || data[5] != 1) {
        return sb_error(out, "not a 64-bit little-endian ELF") ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    flags = xxbyte_u32le(data + 48);
    if (flags > XXBYTE_SBPF_VERSION_MAX) {
        return sb_error(out, "UnsupportedSBPFVersion") ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    elf_open(data, size, &e);
    memset(&c, 0, sizeof(c));
    memset(&text, 0, sizeof(text));
    c.version = flags;
    if (c.version >= 3u) {
        /* The bytecode segment: the second program header after a PF_R one,
         * else the first. */
        elf_phdr p;
        uint32_t which = elf_segment(&e, 0, &p) && p.flags == ELF_PF_R ? 1u : 0u;
        if (!elf_segment(&e, which, &p) || p.type != ELF_PT_LOAD || !elf_has(&e, p.offset, p.filesz)) {
            return sb_error(out, "InvalidProgramHeader") ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
        }
        text_offset = p.offset;
        text_size = p.filesz;
        text_vaddr = p.vaddr;
    } else {
        if (elf_find_section(&e, ".text", &text) == 0 || elf_section_data(&e, &text) == NULL) {
            return sb_error(out, "SectionNotFound(\".text\")") ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
        }
        text_offset = text.offset;
        text_size = text.size;
        text_vaddr = text.addr;
    }
    c.slots = text_size / SLOT;
    c.code = (uint8_t *)xx_mem_calloc((size_t)text_size + 1u, 1);
    if (c.code == NULL) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    text.offset = text_offset;
    text.size = text_size;
    text.addr = text_vaddr;
    if (c.version >= 3u) {
        memcpy(c.code, data + text_offset, (size_t)text_size);
        ok = sb_debug_labels(&c, &e, text_vaddr);
    } else {
        c.full = (uint8_t *)xx_mem_alloc(size);
        ok = c.full != NULL;
        if (ok) {
            memcpy(c.full, data, size);
            c.full_size = size;
            ok = sb_relocate(&c, &e, &text);
        }
        if (ok) {
            sb_text_from_sections(&c, &e, &text);
        }
    }
    if (!ok || !sb_analyze(&c, &a, text_size)) {
        xx_mem_free(c.code);
        xx_mem_free(c.full);
        xx_mem_free(c.table);
        sb_analysis_free(&a);
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    memset(&s, 0, sizeof(s));
    s.c = &c;
    s.a = &a;
    if (!xx_buf_appendf(out, "; version %s\n", version_names[c.version])) {
        status = XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    for (pc = 0; status == XXBYTE_STATUS_OK && !a.empty && pc < c.slots; ++pc) {
        sbpf_insn insn;
        if ((a.flags[pc] & SB_INSN) == 0) {
            continue;
        }
        if ((a.flags[pc] & SB_NODE) != 0) {
            const sb_node *node = &a.nodes[a.node_of[pc]];
            int is_function = (a.flags[pc] & SB_FUNC) != 0;
            if (is_function || node->sources != 1 || node->first_source != last_block) {
                char label[1100];
                if (is_function && !first && !xx_buf_append_char(out, '\n')) {
                    status = XXBYTE_STATUS_OUT_OF_MEMORY;
                    break;
                }
                if (sb_block_label(&s, pc, label, sizeof(label)) == NULL || !xx_buf_appendf(out, "%s:\n", label)) {
                    status = XXBYTE_STATUS_OUT_OF_MEMORY;
                    break;
                }
            }
            last_block = c.code[node->end * SLOT] == 0x05 ? UINT64_MAX : pc;
        }
        first = 0;
        xxbyte_sbpf_read(c.code, pc, &insn);
        if (insn.opc == 0x18) {
            insn.imm = (int64_t)(((uint64_t)insn.imm & 0xFFFFFFFFu) | ((uint64_t)xxbyte_u32le(c.code + (pc + 1u) * SLOT + 4) << 32));
        }
        status = sb_print_insn(out, c.version, &insn, &s, "    ");
    }
    xx_mem_free(c.code);
    xx_mem_free(c.full);
    xx_mem_free(c.table);
    sb_analysis_free(&a);
    return status;
}

xxbyte_status xxbyte_sbpf_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    (void)listing_flags;
    if (data == NULL && size != 0) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    if (size >= 4 && data[0] == 0x7F && data[1] == 'E' && data[2] == 'L' && data[3] == 'F') {
        return sb_list_elf(data, size, out);
    }
    if (mode == XXBYTE_MODE_AUTO) {
        mode = XXBYTE_SBPF_MODE_DEFAULT;
    }
    if ((mode & ~(XXBYTE_SBPF_MODE_VERSION_MASK | XXBYTE_SBPF_MODE_STRICT)) != 0 || (mode & XXBYTE_SBPF_MODE_VERSION_MASK) > XXBYTE_SBPF_VERSION_MAX) {
        return XXBYTE_STATUS_UNSUPPORTED_MODE;
    }
    return sb_list_raw(mode & XXBYTE_SBPF_MODE_VERSION_MASK, data, size, out);
}

#else
typedef int xxbyte_sbpf_elf_disabled;
#endif
