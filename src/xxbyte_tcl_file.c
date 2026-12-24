/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * The xxbyte "TclBC" container (tools/tcl/tcl_dump.tcl) and the listing of
 * a unit in the layout of tcl::unsupported::disassemble.
 */

#include "xxbyte_tcl_internal.h"

#include <xxfclib/memory/xx_memory.h>

#include <string.h>

#if XXBYTE_USE_TCL

#define TCL_SOURCE_LIMIT 55u
/*
 * The listing prints an aux item at every instruction that names it, as
 * the disassembler does. Tcl's compiler names one at most twice
 * (foreach_start/step, dictUpdateStart/End), but a damaged unit can name a
 * large one from every instruction: so a unit prints at most this many
 * times its aux elements (plus a floor), then "..." in place of an item.
 */
#define TCL_AUX_PRINT_FACTOR 4u
#define TCL_AUX_PRINT_MIN 4096u

typedef struct tcl_block {
    struct tcl_block *next;
} tcl_block;

struct xxbyte_tcl_file {
    uint32_t mode;
    uint32_t unit_count;
    xxbyte_tcl_unit *units;
    tcl_block *blocks;
};

typedef struct tcl_reader {
    const uint8_t *p;
    size_t left;
    int truncated;
    xxbyte_tcl_file *file;
    int oom;
} tcl_reader;

static void *file_alloc(tcl_reader *r, size_t count, size_t size)
{
    tcl_block *b;

    if (count == 0) {
        return NULL;
    }
    if (count > (SIZE_MAX - sizeof(tcl_block) - 16) / size) {
        r->oom = 1;
        return NULL;
    }
    b = (tcl_block *)xx_mem_alloc(sizeof(tcl_block) + 16 + count * size);
    if (b == NULL) {
        r->oom = 1;
        return NULL;
    }
    memset(b, 0, sizeof(tcl_block) + 16 + count * size);
    b->next = r->file->blocks;
    r->file->blocks = b;
    return (uint8_t *)b + ((sizeof(tcl_block) + 15) & ~(size_t)15);
}

static uint32_t rd_u32(tcl_reader *r)
{
    uint32_t v;

    if (r->left < 4) {
        r->truncated = 1;
        r->left = 0;
        return 0;
    }
    v = (uint32_t)r->p[0] | ((uint32_t)r->p[1] << 8) | ((uint32_t)r->p[2] << 16) | ((uint32_t)r->p[3] << 24);
    r->p += 4;
    r->left -= 4;
    return v;
}

static const uint8_t *rd_bytes(tcl_reader *r, uint32_t n)
{
    const uint8_t *p = r->p;

    if (r->left < n) {
        r->truncated = 1;
        r->left = 0;
        return NULL;
    }
    r->p += n;
    r->left -= n;
    return p;
}

static void rd_str(tcl_reader *r, xxbyte_tcl_string *s)
{
    uint32_t n = rd_u32(r);
    const uint8_t *p = rd_bytes(r, n);

    s->data = p != NULL ? (const char *)p : "";
    s->size = p != NULL ? n : 0;
}

/* A count of elements of at least min_size bytes each that can still follow. */
static uint32_t rd_count(tcl_reader *r, size_t min_size)
{
    uint32_t n = rd_u32(r);

    if ((size_t)n > r->left / min_size) {
        r->truncated = 1;
        r->left = 0;
        return 0;
    }
    return n;
}

static int read_aux(tcl_reader *r, xxbyte_tcl_aux *aux)
{
    const uint8_t *head = rd_bytes(r, 4);
    uint32_t i, j, total = 0;

    if (head == NULL) {
        return 0;
    }
    aux->type = head[0];
    if (head[1] != 0 || head[2] != 0 || head[3] != 0) {
        return -1;
    }
    switch (aux->type) {
        case XXBYTE_TCL_AUX_JUMPTABLE: {
            xxbyte_tcl_jump_entry *entries;
            aux->count = rd_count(r, 8);
            entries = (xxbyte_tcl_jump_entry *)file_alloc(r, aux->count, sizeof(*entries));
            for (i = 0; i < aux->count && !r->truncated && !r->oom; ++i) {
                rd_str(r, &entries[i].key);
                entries[i].offset = (int32_t)rd_u32(r);
            }
            aux->entries = entries;
            return !r->truncated && !r->oom;
        }
        case XXBYTE_TCL_AUX_FOREACH: {
            uint32_t *sizes;
            uint32_t *slots;
            const uint8_t *start;
            size_t left;
            aux->jump_offset = (int32_t)rd_u32(r);
            aux->count = rd_count(r, 4);
            sizes = (uint32_t *)file_alloc(r, aux->count, sizeof(uint32_t));
            /* first pass for the sizes, then the slots */
            start = r->p;
            left = r->left;
            for (i = 0; i < aux->count && !r->truncated && !r->oom; ++i) {
                uint32_t n = rd_count(r, 4);
                sizes[i] = n;
                if (n > UINT32_MAX - total) {
                    return -1;
                }
                total += n;
                (void)rd_bytes(r, n * 4u);
            }
            if (r->truncated || r->oom) {
                return 0;
            }
            r->p = start;
            r->left = left;
            slots = (uint32_t *)file_alloc(r, total, sizeof(uint32_t));
            total = 0;
            for (i = 0; i < aux->count && !r->oom; ++i) {
                (void)rd_u32(r);
                for (j = 0; j < sizes[i]; ++j) {
                    slots[total++] = rd_u32(r);
                }
            }
            aux->list_sizes = sizes;
            aux->slots = slots;
            return !r->truncated && !r->oom;
        }
        case XXBYTE_TCL_AUX_DICT_UPDATE: {
            uint32_t *slots;
            aux->count = rd_count(r, 4);
            slots = (uint32_t *)file_alloc(r, aux->count, sizeof(uint32_t));
            for (i = 0; i < aux->count && !r->oom; ++i) {
                slots[i] = rd_u32(r);
            }
            aux->slots = slots;
            return !r->truncated && !r->oom;
        }
        default: return -1;
    }
}

/* 1 ok, 0 truncated / out of memory, -1 malformed. */
static int read_unit(tcl_reader *r, xxbyte_tcl_unit *u)
{
    const uint8_t *head = rd_bytes(r, 4);
    uint32_t i;
    xxbyte_tcl_string *literals;
    xxbyte_tcl_local *locals;
    xxbyte_tcl_range *ranges;
    xxbyte_tcl_aux *aux;
    xxbyte_tcl_command *commands;

    if (head == NULL) {
        return 0;
    }
    u->kind = head[0];
    if (u->kind > XXBYTE_TCL_UNIT_METHOD || head[1] != 0 || head[2] != 0 || head[3] != 0) {
        return -1;
    }
    rd_str(r, &u->name);
    rd_str(r, &u->name_space);
    u->code_size = rd_u32(r);
    u->code = rd_bytes(r, u->code_size);
    if (u->code == NULL) {
        u->code_size = 0;
    }
    u->context.literal_count = rd_count(r, 4);
    literals = (xxbyte_tcl_string *)file_alloc(r, u->context.literal_count, sizeof(*literals));
    for (i = 0; i < u->context.literal_count && !r->oom; ++i) {
        rd_str(r, &literals[i]);
    }
    u->context.literals = literals;
    u->context.local_count = rd_count(r, 8);
    locals = (xxbyte_tcl_local *)file_alloc(r, u->context.local_count, sizeof(*locals));
    for (i = 0; i < u->context.local_count && !r->oom; ++i) {
        rd_str(r, &locals[i].flags);
        rd_str(r, &locals[i].name);
    }
    u->context.locals = locals;
    u->range_count = rd_count(r, 24);
    ranges = (xxbyte_tcl_range *)file_alloc(r, u->range_count, sizeof(*ranges));
    for (i = 0; i < u->range_count && !r->oom; ++i) {
        const uint8_t *t = rd_bytes(r, 4);
        if (t == NULL) {
            break;
        }
        if (t[0] > 1 || t[1] != 0 || t[2] != 0 || t[3] != 0) {
            return -1;
        }
        ranges[i].type = t[0];
        ranges[i].level = rd_u32(r);
        ranges[i].from = rd_u32(r);
        ranges[i].to = rd_u32(r);
        ranges[i].continue_target = rd_u32(r);
        ranges[i].target = rd_u32(r);
    }
    u->ranges = ranges;
    u->context.aux_count = rd_count(r, 8);
    aux = (xxbyte_tcl_aux *)file_alloc(r, u->context.aux_count, sizeof(*aux));
    for (i = 0; i < u->context.aux_count && !r->oom && !r->truncated; ++i) {
        int status = read_aux(r, &aux[i]);
        if (status <= 0) {
            return status;
        }
    }
    u->context.aux = aux;
    u->command_count = rd_count(r, 20);
    commands = (xxbyte_tcl_command *)file_alloc(r, u->command_count, sizeof(*commands));
    for (i = 0; i < u->command_count && !r->oom && !r->truncated; ++i) {
        commands[i].code_from = rd_u32(r);
        commands[i].code_to = rd_u32(r);
        commands[i].source_from = rd_u32(r);
        commands[i].source_to = rd_u32(r);
        rd_str(r, &commands[i].text);
    }
    u->commands = commands;
    rd_str(r, &u->source);
    u->stack_depth = rd_u32(r);
    u->except_depth = rd_u32(r);
    return !r->truncated && !r->oom;
}

void xxbyte_tcl_free_file(xxbyte_tcl_file *file)
{
    tcl_block *b;

    if (file == NULL) {
        return;
    }
    b = file->blocks;
    while (b != NULL) {
        tcl_block *next = b->next;
        xx_mem_free(b);
        b = next;
    }
    xx_mem_free(file);
}

xxbyte_status xxbyte_tcl_parse_file(const uint8_t *data, size_t size, xxbyte_tcl_file **out)
{
    static const uint8_t magic[8] = {'T', 'c', 'l', 'B', 'C', '\r', '\n', 0x1A};
    xxbyte_tcl_file *file;
    tcl_reader r;
    uint32_t i, version, mode;

    if (out == NULL || (data == NULL && size != 0)) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    *out = NULL;
    if (size < 16) {
        return size >= 8 && memcmp(data, magic, 8) == 0 ? XXBYTE_STATUS_TRUNCATED : XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    if (memcmp(data, magic, 8) != 0) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    version = (uint32_t)data[8] | ((uint32_t)data[9] << 8);
    mode = (uint32_t)data[10] | ((uint32_t)data[11] << 8);
    if (version != 1) {
        return XXBYTE_STATUS_UNSUPPORTED_FORMAT;
    }
    if (!xxbyte_tcl_mode_ok(mode)) {
        return XXBYTE_STATUS_UNSUPPORTED_MODE;
    }
    file = (xxbyte_tcl_file *)xx_mem_alloc(sizeof(*file));
    if (file == NULL) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    memset(file, 0, sizeof(*file));
    file->mode = mode;
    memset(&r, 0, sizeof(r));
    r.p = data + 12;
    r.left = size - 12;
    r.file = file;
    /* a unit takes at least its u32 size and 48 bytes (11 u32 fields, 4 header bytes) */
    file->unit_count = rd_count(&r, 52);
    file->units = (xxbyte_tcl_unit *)file_alloc(&r, file->unit_count, sizeof(xxbyte_tcl_unit));
    for (i = 0; i < file->unit_count && !r.oom; ++i) {
        uint32_t unit_size = rd_u32(&r);
        tcl_reader sub;
        int status;
        if (r.truncated || unit_size > r.left) {
            xxbyte_tcl_free_file(file);
            return XXBYTE_STATUS_TRUNCATED;
        }
        sub = r;
        sub.left = unit_size;
        status = read_unit(&sub, &file->units[i]);
        if (sub.oom) {
            xxbyte_tcl_free_file(file);
            return XXBYTE_STATUS_OUT_OF_MEMORY;
        }
        if (status < 0 || sub.left != 0) {
            xxbyte_tcl_free_file(file);
            return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
        if (status == 0) {
            xxbyte_tcl_free_file(file);
            return XXBYTE_STATUS_TRUNCATED;
        }
        file->blocks = sub.file->blocks;
        r.p += unit_size;
        r.left -= unit_size;
    }
    if (r.oom) {
        xxbyte_tcl_free_file(file);
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    if (r.truncated) {
        xxbyte_tcl_free_file(file);
        return XXBYTE_STATUS_TRUNCATED;
    }
    *out = file;
    return XXBYTE_STATUS_OK;
}

uint32_t xxbyte_tcl_file_mode(const xxbyte_tcl_file *file)
{
    return file != NULL ? file->mode : 0;
}

uint32_t xxbyte_tcl_file_unit_count(const xxbyte_tcl_file *file)
{
    return file != NULL ? file->unit_count : 0;
}

const xxbyte_tcl_unit *xxbyte_tcl_file_unit(const xxbyte_tcl_file *file, uint32_t index)
{
    return file != NULL && index < file->unit_count ? &file->units[index] : NULL;
}

/* ---- listing ---- */

static int put_local(xx_buf_t *out, uint32_t slot)
{
    return xx_buf_append_str(out, "%v") && xx_buf_appendf(out, "%u", (unsigned)slot);
}

/* Elements of an aux item, for the print budget. */
static size_t aux_elements(const xxbyte_tcl_aux *aux)
{
    size_t n = aux->count;
    uint32_t i;

    if (aux->type == XXBYTE_TCL_AUX_FOREACH) {
        for (i = 0; i < aux->count; ++i) {
            n += aux->list_sizes[i];
        }
    }
    return n + 1u;
}

static int list_aux(xx_buf_t *out, uint32_t mode, const xxbyte_tcl_aux *aux, uint32_t pc, size_t *budget)
{
    uint32_t i, j, at = 0;
    size_t elements = aux_elements(aux);

    if (!xx_buf_append_str(out, "\t\t[")) {
        return 0;
    }
    if (elements > *budget) {
        return xx_buf_append_str(out, "...]\n") ? 1 : 0;
    }
    *budget -= elements;
    switch (aux->type) {
        case XXBYTE_TCL_AUX_JUMPTABLE:
            for (i = 0; i < aux->count; ++i) {
                const xxbyte_tcl_jump_entry *e = &aux->entries[i];
                /* keys print raw; the first line has three cases, the others four */
                if ((i != 0 && !xx_buf_append_str(out, i % 4 == 3 ? ", \n\t\t" : ", ")) || !xx_buf_append_char(out, '"') ||
                    !xx_buf_append(out, e->key.data, e->key.size) || !xx_buf_appendf(out, "\"->pc %u", (unsigned)(pc + (uint32_t)e->offset))) {
                    return 0;
                }
            }
            break;
        case XXBYTE_TCL_AUX_FOREACH:
            if (!xx_buf_appendf(out, "jumpOffset=%d, vars=", (int)aux->jump_offset)) {
                return 0;
            }
            for (i = 0; i < aux->count; ++i) {
                if ((i != 0 && !xx_buf_append_char(out, ',')) || !xx_buf_append_char(out, '[')) {
                    return 0;
                }
                for (j = 0; j < aux->list_sizes[i]; ++j) {
                    if ((j != 0 && !xx_buf_append_char(out, ',')) || !put_local(out, aux->slots[at++])) {
                        return 0;
                    }
                }
                if (!xx_buf_append_char(out, ']')) {
                    return 0;
                }
            }
            break;
        case XXBYTE_TCL_AUX_DICT_UPDATE:
            for (i = 0; i < aux->count; ++i) {
                if ((i != 0 && !xx_buf_append_str(out, ", ")) || !put_local(out, aux->slots[i])) {
                    return 0;
                }
            }
            break;
        default: break;
    }
    (void)mode;
    return xx_buf_append_str(out, "]\n") ? 1 : 0;
}

static const char *unit_kind_name(uint32_t kind)
{
    switch (kind) {
        case XXBYTE_TCL_UNIT_PROC: return "proc";
        case XXBYTE_TCL_UNIT_LAMBDA: return "lambda";
        case XXBYTE_TCL_UNIT_METHOD: return "method";
        default: return "script";
    }
}

static int command_header(xx_buf_t *out, uint32_t mode, const xxbyte_tcl_unit *unit, uint32_t index)
{
    const xxbyte_tcl_command *c = &unit->commands[index];
    size_t start = xxbyte_tcl_internal_offset(mode, unit->source.data, unit->source.size, c->source_from);
    size_t length = (size_t)c->source_to + 1u - (size_t)c->source_from;

    if (c->source_to + 1u < c->source_from) {
        length = 0;
    }
    if (length > TCL_SOURCE_LIMIT) {
        length = TCL_SOURCE_LIMIT;
    }
    return xx_buf_appendf(out, "  Command %u: ", (unsigned)(index + 1)) &&
           xxbyte_tcl_print_source(out, mode, unit->source.data + start, unit->source.size - start, length, 1) && xx_buf_append_char(out, '\n');
}

xxbyte_status xxbyte_tcl_list_unit(uint32_t mode, const xxbyte_tcl_unit *unit, const uint8_t *code, size_t code_size, xx_buf_t *out)
{
    uint32_t i, args = 0, next_command = 0;
    size_t pc = 0, source_bytes, aux_budget = 0;

    if (unit == NULL || out == NULL || (code == NULL && code_size != 0)) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    if (!xxbyte_tcl_mode_ok(mode)) {
        return XXBYTE_STATUS_UNSUPPORTED_MODE;
    }
    source_bytes = xxbyte_tcl_internal_length(mode, unit->source.data, unit->source.size);
    for (i = 0; i < unit->context.aux_count; ++i) {
        size_t n = aux_elements(&unit->context.aux[i]);
        aux_budget = n > (SIZE_MAX - aux_budget) / TCL_AUX_PRINT_FACTOR ? SIZE_MAX : aux_budget + n * TCL_AUX_PRINT_FACTOR;
    }
    aux_budget = aux_budget > SIZE_MAX - TCL_AUX_PRINT_MIN ? SIZE_MAX : aux_budget + TCL_AUX_PRINT_MIN;
    xx_buf_appendf(out, "ByteCode %s ", unit_kind_name(unit->kind));
    xxbyte_tcl_print_source(out, mode, unit->name.data, unit->name.size, unit->name.size + 64u, 0);
    xx_buf_appendf(out, ", Tcl %s\n  Source ", xxbyte_tcl_mode_name(mode));
    xxbyte_tcl_print_source(out, mode, unit->source.data, unit->source.size, TCL_SOURCE_LIMIT, 0);
    xx_buf_appendf(out, "\n  Cmds %u, src %u, inst %u, litObjs %u, aux %u, stkDepth %u\n", (unsigned)unit->command_count, (unsigned)source_bytes,
                   (unsigned)code_size, (unsigned)unit->context.literal_count, (unsigned)unit->context.aux_count, (unsigned)unit->stack_depth);
    if (unit->kind != XXBYTE_TCL_UNIT_SCRIPT) {
        for (i = 0; i < unit->context.local_count; ++i) {
            const xxbyte_tcl_string *f = &unit->context.locals[i].flags;
            size_t k;
            for (k = 0; k + 3 <= f->size; ++k) {
                if (memcmp(f->data + k, "arg", 3) == 0 && (k + 3 == f->size || f->data[k + 3] == ',') && (k == 0 || f->data[k - 1] == ' ')) {
                    ++args;
                    break;
                }
            }
        }
        xx_buf_append_str(out, "  Proc ");
        xxbyte_tcl_print_source(out, mode, unit->name.data, unit->name.size, unit->name.size + 64u, 0);
        xx_buf_appendf(out, ", args %u, compiled locals %u\n", (unsigned)args, (unsigned)unit->context.local_count);
        for (i = 0; i < unit->context.local_count; ++i) {
            const xxbyte_tcl_local *l = &unit->context.locals[i];
            xx_buf_appendf(out, "      slot %u, ", (unsigned)i);
            xx_buf_append(out, l->flags.data, l->flags.size);
            if (l->name.size != 0) {
                xx_buf_append_str(out, ", \"");
                xx_buf_append(out, l->name.data, l->name.size);
                xx_buf_append_char(out, '"');
            }
            xx_buf_append_char(out, '\n');
        }
    }
    if (unit->range_count != 0) {
        xx_buf_appendf(out, "  Exception ranges %u, depth %u:\n", (unsigned)unit->range_count, (unsigned)unit->except_depth);
        for (i = 0; i < unit->range_count; ++i) {
            const xxbyte_tcl_range *r = &unit->ranges[i];
            xx_buf_appendf(out, "      %u: level %u, %s, pc %u-%u, ", (unsigned)i, (unsigned)r->level, r->type == 0 ? "loop" : "catch", (unsigned)r->from,
                           (unsigned)r->to);
            if (r->type == 0) {
                xx_buf_appendf(out, "continue %d, break %d\n", (int)r->continue_target, (int)r->target);
            } else {
                xx_buf_appendf(out, "catch %d\n", (int)r->target);
            }
        }
    }
    if (unit->command_count != 0) {
        xx_buf_appendf(out, "  Commands %u:", (unsigned)unit->command_count);
        for (i = 0; i < unit->command_count; ++i) {
            const xxbyte_tcl_command *c = &unit->commands[i];
            xx_buf_appendf(out, "%s%4u: pc %d-%d, src %d-%d", (i % 2) ? "     " : "\n   ", (unsigned)(i + 1), (int)c->code_from, (int)c->code_to,
                           (int)c->source_from, (int)c->source_to);
        }
        xx_buf_append_char(out, '\n');
    }
    while (pc < code_size) {
        xxbyte_instruction insn;
        xxbyte_fmt fmt;
        xxbyte_status status;
        while (next_command < unit->command_count && unit->commands[next_command].code_from == pc) {
            if (!command_header(out, mode, unit, next_command)) {
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
            ++next_command;
        }
        memset(&insn, 0, sizeof(insn));
        insn.family = XXBYTE_FAMILY_TCL;
        insn.mode = mode;
        insn.address = pc;
        insn.code = code + pc;
        status = xxbyte_tcl_decode_insn(mode, &unit->context, code + pc, code_size - pc, pc, &insn);
        xx_buf_appendf(out, "    (%u) ", (unsigned)pc);
        if (status != XXBYTE_STATUS_OK) {
            xx_buf_appendf(out, "db 0x%02X\n", code[pc]);
            ++pc;
            continue;
        }
        fmt.out = out;
        fmt.flags = 0;
        fmt.resolver = NULL;
        fmt.context = NULL;
        if (!xx_buf_append_str(out, insn.mnemonic) || !xx_buf_append_char(out, ' ') || !xxbyte_tcl_format_body(&insn, &fmt, 1) ||
            !xx_buf_append_char(out, '\n')) {
            return XXBYTE_STATUS_OUT_OF_MEMORY;
        }
        for (i = 0; i < insn.operand_count; ++i) {
            if (insn.operands[i].type == XXBYTE_OPERAND_INDEX && insn.operands[i].kind == XXBYTE_TCL_INDEX_AUX &&
                !list_aux(out, mode, &unit->context.aux[insn.operands[i].value], (uint32_t)pc, &aux_budget)) {
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
        }
        pc += insn.size;
    }
    return xx_buf_ok(out) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
}

xxbyte_status xxbyte_tcl_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    xxbyte_tcl_file *file;
    xxbyte_status status = xxbyte_tcl_parse_file(data, size, &file);
    uint32_t i;

    (void)listing_flags;
    if (status != XXBYTE_STATUS_OK) {
        return status;
    }
    if (mode == XXBYTE_MODE_AUTO) {
        mode = file->mode;
    }
    for (i = 0; i < file->unit_count && status == XXBYTE_STATUS_OK; ++i) {
        const xxbyte_tcl_unit *u = &file->units[i];
        if (i != 0) {
            xx_buf_append_char(out, '\n');
        }
        status = xxbyte_tcl_list_unit(mode, u, u->code, u->code_size, out);
    }
    xxbyte_tcl_free_file(file);
    return status;
}

#else
typedef int xxbyte_tcl_file_disabled;
#endif
