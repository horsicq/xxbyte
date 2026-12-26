/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * ACPI Machine Language: the walk over a term list. It follows the grammar
 * of ACPI 6.5 chapter 20 with an explicit stack (one frame per opcode that
 * still expects operands and one per list), and keeps a namespace of the
 * declared names so that method calls get their argument counts.
 */

#include "xxbyte_aml_internal.h"

#if XXBYTE_USE_AML

#include <xxfclib/memory/xx_memory.h>

#define AML_NOT_METHOD 0xFFu
#define AML_PATH_BYTES (XXBYTE_AML_MAX_PATH * 4u)
#define AML_MAX_FRAMES (2u * XXBYTE_AML_MAX_DEPTH + 4u)
#define AML_MAX_COLLECT_PASSES 4u
#define AML_BYTELIST_CHUNK 16u

typedef struct aml_def {
    uint64_t hash;
    uint32_t key;  /* offset of the path in keys */
    uint16_t segments;
    uint8_t argc;  /* 0..7, or AML_NOT_METHOD */
    uint8_t strong; /* a Method declaration (not External, not an Alias, not an option) */
} aml_def;

typedef struct aml_scope {
    int32_t segments; /* -1: not tracked (too deep, or above the root) */
    uint8_t path[AML_PATH_BYTES];
} aml_scope;

typedef struct aml_frame {
    const char *args; /* operands still expected */
    size_t end;       /* nothing of this frame lies at or after end */
    uint32_t depth;   /* of the instructions read in this frame */
    uint8_t list;     /* 0, or 'L', 'P', 'F': a list that runs to end */
    uint8_t scope;    /* leaving the frame restores the saved scope */
} aml_frame;

typedef struct aml_walk {
    const uint8_t *aml;
    size_t size;
    uint64_t address;
    uint32_t flags;
    xxbyte_aml_visitor visitor;
    void *user;
    xxbyte_aml_stats *stats;
    int collecting;
    int uncertain; /* a name was looked up and not found */
    int changed;   /* a declaration was added or changed */
    int oom;
    int stop;

    aml_def *defs;
    size_t def_count, def_capacity;
    uint32_t *slots; /* def index + 1, 0 = empty */
    size_t slot_count;
    uint8_t *keys;
    size_t keys_size, keys_capacity;

    aml_scope scope;
    uint64_t scope_hash[XXBYTE_AML_MAX_PATH + 1u];
    aml_scope *saved;
    size_t saved_count, saved_capacity;

    aml_frame *frames;
    size_t frame_count, frame_capacity;
} aml_walk;

/* --- Namespace --------------------------------------------------------- */

#define AML_HASH_SEED UINT64_C(0xCBF29CE484222325)

static uint64_t aml_hash_step(uint64_t h, const uint8_t *segment)
{
    h = (h ^ xxbyte_u32le(segment)) * UINT64_C(0x9E3779B97F4A7C15);
    return h ^ (h >> 29);
}

/* The distance between the probes of a hash: odd, so that the probes visit
 * every slot of the table (a power of two), and taken from all the bits of
 * the hash, so that names that share a first slot part ways after it. With
 * a step of one, a table whose names were chosen to hash next to each other
 * cost a walk of the whole run for every name (quadratic time). */
static size_t aml_probe_step(uint64_t h)
{
    return (size_t)((h * UINT64_C(0xD6E8FEB86659FD93)) >> 32) | 1u;
}

static void aml_scope_rehash(aml_walk *w)
{
    int32_t i;

    w->scope_hash[0] = AML_HASH_SEED;
    for (i = 0; i < w->scope.segments; ++i) {
        w->scope_hash[i + 1] = aml_hash_step(w->scope_hash[i], w->scope.path + 4 * i);
    }
}

/* The declaration of prefix[0..prefix_segments) + tail[0..tail_segments), with hash h. */
static aml_def *aml_find(aml_walk *w, uint64_t h, const uint8_t *prefix, size_t prefix_segments, const uint8_t *tail, size_t tail_segments)
{
    size_t mask, at, step = aml_probe_step(h);

    if (w->slot_count == 0) {
        return NULL;
    }
    mask = w->slot_count - 1;
    for (at = (size_t)h & mask;; at = (at + step) & mask) {
        aml_def *d;
        if (w->slots[at] == 0) {
            return NULL;
        }
        d = &w->defs[w->slots[at] - 1];
        if (d->hash == h && d->segments == prefix_segments + tail_segments && memcmp(w->keys + d->key, prefix, prefix_segments * 4) == 0 &&
            memcmp(w->keys + d->key + prefix_segments * 4, tail, tail_segments * 4) == 0) {
            return d;
        }
    }
}

static int aml_rehash(aml_walk *w, size_t slot_count)
{
    uint32_t *slots = (uint32_t *)xx_mem_alloc(slot_count * sizeof(*slots));
    size_t i;

    if (slots == NULL) {
        return 0;
    }
    memset(slots, 0, slot_count * sizeof(*slots));
    for (i = 0; i < w->def_count; ++i) {
        size_t at = (size_t)w->defs[i].hash & (slot_count - 1), step = aml_probe_step(w->defs[i].hash);
        while (slots[at] != 0) {
            at = (at + step) & (slot_count - 1);
        }
        slots[at] = (uint32_t)(i + 1);
    }
    xx_mem_free(w->slots);
    w->slots = slots;
    w->slot_count = slot_count;
    return 1;
}

static void aml_define(aml_walk *w, const uint8_t *path, size_t segments, uint8_t argc, int strong)
{
    uint64_t h = AML_HASH_SEED;
    size_t i;
    aml_def *d;

    if (segments == 0 || segments > XXBYTE_AML_MAX_PATH) {
        return;
    }
    for (i = 0; i < segments; ++i) {
        h = aml_hash_step(h, path + 4 * i);
    }
    d = aml_find(w, h, path, segments, path, 0);
    if (d != NULL) {
        /* a Method wins over anything; an Alias follows its source from pass to pass */
        if ((strong == 1 && (!d->strong || d->argc != argc)) || (strong == 2 && !d->strong && d->argc != argc)) {
            d->argc = argc;
            d->strong = (uint8_t)(strong == 1);
            w->changed = 1;
        }
        return;
    }
    if (w->def_count == w->def_capacity) {
        size_t capacity = w->def_capacity != 0 ? w->def_capacity * 2 : 64;
        aml_def *defs = (aml_def *)xx_mem_realloc(w->defs, capacity * sizeof(*defs));
        if (defs == NULL) {
            w->oom = 1;
            return;
        }
        w->defs = defs;
        w->def_capacity = capacity;
    }
    if (w->keys_size + segments * 4 > w->keys_capacity) {
        size_t capacity = w->keys_capacity != 0 ? w->keys_capacity * 2 : 1024;
        uint8_t *keys;
        while (capacity < w->keys_size + segments * 4) {
            capacity *= 2;
        }
        keys = (uint8_t *)xx_mem_realloc(w->keys, capacity);
        if (keys == NULL) {
            w->oom = 1;
            return;
        }
        w->keys = keys;
        w->keys_capacity = capacity;
    }
    if ((w->def_count + 1) * 2 > w->slot_count && !aml_rehash(w, w->slot_count != 0 ? w->slot_count * 2 : 128)) {
        w->oom = 1;
        return;
    }
    d = &w->defs[w->def_count];
    d->hash = h;
    d->key = (uint32_t)w->keys_size;
    d->segments = (uint16_t)segments;
    d->argc = argc;
    d->strong = (uint8_t)(strong == 1);
    memcpy(w->keys + w->keys_size, path, segments * 4);
    w->keys_size += segments * 4;
    {
        size_t at = (size_t)h & (w->slot_count - 1), step = aml_probe_step(h);
        while (w->slots[at] != 0) {
            at = (at + step) & (w->slot_count - 1);
        }
        w->slots[at] = (uint32_t)(w->def_count + 1);
    }
    ++w->def_count;
    w->changed = 1;
}

/* The absolute path of the name at code, seen from the current scope.
 * Returns the segment count, or -1 when it cannot be tracked. */
static int32_t aml_resolve(const aml_walk *w, const uint8_t *code, const xxbyte_aml_name *name, uint8_t *path)
{
    int32_t base = 0;

    if (!name->root) {
        if (w->scope.segments < 0 || name->prefixes > (uint32_t)w->scope.segments) {
            return -1;
        }
        base = w->scope.segments - (int32_t)name->prefixes;
        memcpy(path, w->scope.path, (size_t)base * 4);
    }
    if ((uint32_t)base + name->segments > XXBYTE_AML_MAX_PATH) {
        return -1;
    }
    memcpy(path + (size_t)base * 4, code + name->seg_offset, (size_t)name->segments * 4);
    return base + (int32_t)name->segments;
}

/* The declaration a name refers to: a single segment is searched upwards
 * from the current scope, any other name is looked up where it points. */
static const aml_def *aml_lookup(aml_walk *w, const uint8_t *code, const xxbyte_aml_name *name)
{
    uint8_t path[AML_PATH_BYTES];
    int32_t segments, i;
    uint64_t h = AML_HASH_SEED;

    if (!name->root && name->prefixes == 0 && name->segments == 1) {
        const uint8_t *segment = code + name->seg_offset;
        if (w->scope.segments < 0) {
            return NULL;
        }
        for (i = w->scope.segments; i >= 0; --i) {
            const aml_def *d = aml_find(w, aml_hash_step(w->scope_hash[i], segment), w->scope.path, (size_t)i, segment, 1);
            if (d != NULL) {
                return d;
            }
        }
        return NULL;
    }
    segments = aml_resolve(w, code, name, path);
    if (segments <= 0) {
        return NULL;
    }
    for (i = 0; i < segments; ++i) {
        h = aml_hash_step(h, path + 4 * i);
    }
    return aml_find(w, h, path, (size_t)segments, path, 0);
}

static void aml_define_name(aml_walk *w, const uint8_t *code, size_t size, uint8_t argc, int strong)
{
    xxbyte_aml_name name;
    uint8_t path[AML_PATH_BYTES];
    int32_t segments;

    if (xxbyte_aml_name_read(code, size, &name) != XXBYTE_STATUS_OK) {
        return;
    }
    segments = aml_resolve(w, code, &name, path);
    if (segments > 0) {
        aml_define(w, path, (size_t)segments, argc, strong);
    }
}

static const xxbyte_operand *aml_name_operand(const xxbyte_instruction *insn, uint32_t nth)
{
    uint32_t i;

    for (i = 0; i < insn->operand_count; ++i) {
        if (insn->operands[i].type == XXBYTE_OPERAND_BYTES && insn->operands[i].kind == XXBYTE_AML_BYTES_NAME && nth-- == 0) {
            return &insn->operands[i];
        }
    }
    return NULL;
}

static int aml_opens_scope(uint32_t opcode)
{
    return opcode == 0x10 || opcode == 0x14 || opcode == 0x5B82 || opcode == 0x5B83 || opcode == 0x5B84 || opcode == 0x5B85;
}

static void aml_collect(aml_walk *w, const xxbyte_instruction *insn)
{
    const xxbyte_operand *name = aml_name_operand(insn, 0);
    const uint8_t *p;

    if (name == NULL) {
        return;
    }
    p = insn->code + (size_t)name->value;
    switch (insn->id) {
        case 0x14 + 1: /* Method: pkg, name, flags */
            aml_define_name(w, p, name->size, (uint8_t)(insn->operands[2].value & 7), 1);
            break;
        case 0x15 + 1: /* External: name, type, argument count */
            aml_define_name(w, p, name->size, insn->operands[1].value == 8 ? (uint8_t)(insn->operands[2].value & 7) : AML_NOT_METHOD, 0);
            break;
        case 0x06 + 1: { /* Alias: source, new name */
            const xxbyte_operand *alias = aml_name_operand(insn, 1);
            xxbyte_aml_name source;
            const aml_def *d;
            if (alias != NULL && xxbyte_aml_name_read(p, name->size, &source) == XXBYTE_STATUS_OK) {
                d = aml_lookup(w, p, &source);
                if (d != NULL) {
                    uint8_t argc = d->argc; /* aml_define may move the table */
                    aml_define_name(w, insn->code + (size_t)alias->value, alias->size, argc, 2);
                } else {
                    w->uncertain = 1; /* the source may be declared further on */
                }
            }
            break;
        }
        case 0x08 + 1:
        case 0x5B01 + 1:
        case 0x5B02 + 1:
        case 0x5B80 + 1:
        case 0x5B82 + 1:
        case 0x5B83 + 1:
        case 0x5B84 + 1:
        case 0x5B85 + 1:
        case 0x5B88 + 1:
        case XXBYTE_AML_ID_DEFNAME:
        case XXBYTE_AML_ID_NAMEDFIELD:
            aml_define_name(w, p, name->size, AML_NOT_METHOD, 0);
            break;
        default:
            break;
    }
}

/* Predefined methods that take arguments (ACPI 6.5, 5.6.8 and the sections
 * that define them): what an undeclared name ending in one of them is
 * called with. Returns 0 for any other segment. */
static uint32_t aml_predefined_arguments(const uint8_t *segment)
{
    static const char names[][6] = {
        "_BCM1", "_BCT1", "_BLT3", "_BMC1", "_BTM1", "_BTP1", "_CWS1", "_DCK1", "_DDC1", "_DOS1", "_DSM4", "_DSS1", "_DSW3", "_DTI1", "_EJ01", "_EJ11",
        "_EJ21", "_EJ31", "_EJ41", "_EVT1", "_FDM1", "_FSL1", "_GWS1", "_LCK1", "_LSR2", "_LSW3", "_MSG1", "_MSM4", "_OSC4", "_OSI1", "_OST3", "_PAI1",
        "_PDC1", "_PIC1", "_PSE1", "_PSW1", "_PTP2", "_PTS1", "_REG2", "_ROM2", "_SCP3", "_SDD1", "_SHL1", "_SPD1", "_SRS1", "_SRT1", "_SST1", "_STM3",
        "_STP2", "_STV2", "_TIP1", "_TIV1", "_TPT1", "_TTS1", "_WAK1",
    };
    size_t i;

    for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        if (memcmp(segment, names[i], 4) == 0) {
            return (uint32_t)(names[i][4] - '0');
        }
    }
    return 0;
}

/* --- The walk ---------------------------------------------------------- */

static int aml_push(aml_walk *w, const char *args, size_t end, uint32_t depth, uint8_t list)
{
    aml_frame *f;

    if (w->frame_count == w->frame_capacity) {
        size_t capacity = w->frame_capacity != 0 ? w->frame_capacity * 2 : 32;
        aml_frame *frames = (aml_frame *)xx_mem_realloc(w->frames, capacity * sizeof(*frames));
        if (frames == NULL) {
            w->oom = 1;
            return 0;
        }
        w->frames = frames;
        w->frame_capacity = capacity;
    }
    f = &w->frames[w->frame_count++];
    f->args = args;
    f->end = end;
    f->depth = depth;
    f->list = list;
    f->scope = 0;
    return 1;
}

static void aml_pop(aml_walk *w)
{
    aml_frame *f = &w->frames[--w->frame_count];

    if (f->scope && w->saved_count != 0) {
        w->scope = w->saved[--w->saved_count];
        aml_scope_rehash(w);
    }
}

static int aml_enter_scope(aml_walk *w, const xxbyte_instruction *insn)
{
    const xxbyte_operand *name = aml_name_operand(insn, 0);
    xxbyte_aml_name parsed;
    uint8_t path[AML_PATH_BYTES];
    int32_t segments = -1;

    if (w->saved_count == w->saved_capacity) {
        size_t capacity = w->saved_capacity != 0 ? w->saved_capacity * 2 : 8;
        aml_scope *saved = (aml_scope *)xx_mem_realloc(w->saved, capacity * sizeof(*saved));
        if (saved == NULL) {
            w->oom = 1;
            return 0;
        }
        w->saved = saved;
        w->saved_capacity = capacity;
    }
    w->saved[w->saved_count++] = w->scope;
    if (name != NULL && xxbyte_aml_name_read(insn->code + (size_t)name->value, name->size, &parsed) == XXBYTE_STATUS_OK) {
        const uint8_t *code = insn->code + (size_t)name->value;
        const aml_def *d = insn->opcode == 0x10 ? aml_lookup(w, code, &parsed) : NULL;
        if (d != NULL) { /* Scope reopens an object found by the search rules */
            segments = d->segments;
            memcpy(path, w->keys + d->key, (size_t)segments * 4);
        } else {
            segments = aml_resolve(w, code, &parsed, path);
        }
    }
    w->scope.segments = segments;
    if (segments > 0) {
        memcpy(w->scope.path, path, (size_t)segments * 4);
    }
    aml_scope_rehash(w);
    return 1;
}

static void aml_emit(aml_walk *w, const xxbyte_instruction *insn, xxbyte_aml_item *item)
{
    if (w->collecting) {
        if (insn != NULL) {
            aml_collect(w, insn);
        }
        return;
    }
    if (w->stats != NULL) {
        xxbyte_aml_stats *s = w->stats;
        if (item->kind == XXBYTE_AML_ITEM_INSTRUCTION) {
            ++s->instructions;
            if (insn->id == XXBYTE_AML_ID_CALL) {
                ++s->calls;
            }
            if ((item->flags & XXBYTE_AML_ITEM_GUESSED) != 0) {
                ++s->guessed;
            }
            if ((item->flags & XXBYTE_AML_ITEM_UNRESOLVED) != 0) {
                ++s->unresolved;
            }
        } else if (item->kind == XXBYTE_AML_ITEM_RAW) {
            s->raw_bytes += item->size;
            ++s->raw_runs;
        } else {
            ++s->missing;
        }
        if (item->depth > s->max_depth) {
            s->max_depth = item->depth;
        }
    }
    if (w->visitor != NULL && !w->stop && w->visitor(w->user, insn, item) != 0) {
        w->stop = 1;
    }
}

/* How many of the terms at [at, end) look like the arguments of a call to
 * an undeclared method: constants, locals, arguments, buffers, packages. */
static uint32_t aml_guess_arguments(const aml_walk *w, size_t at, size_t end)
{
    uint32_t n = 0;

    while (n < 7 && at < end) {
        uint8_t b = w->aml[at];
        size_t next;
        if (b == 0x00 || b == 0x01 || b == 0xFF || (b >= 0x60 && b <= 0x6E)) {
            next = at + 1;
        } else if (b == 0x0A) {
            next = at + 2;
        } else if (b == 0x0B) {
            next = at + 3;
        } else if (b == 0x0C) {
            next = at + 5;
        } else if (b == 0x0E) {
            next = at + 9;
        } else if (b == 0x0D) {
            const uint8_t *nul = (const uint8_t *)memchr(w->aml + at + 1, 0, end - at - 1);
            if (nul == NULL) {
                break;
            }
            next = (size_t)(nul - w->aml) + 1;
        } else if (b == 0x11 || b == 0x12 || b == 0x13) {
            uint32_t value = 0, bytes = 0;
            if (xxbyte_aml_read_pkglength(w->aml + at + 1, end - at - 1, &value, &bytes, NULL) != XXBYTE_STATUS_OK || value < bytes || value > end - at - 1) {
                break;
            }
            next = at + 1 + value;
        } else {
            break;
        }
        if (next > end) {
            break;
        }
        at = next;
        ++n;
    }
    return n;
}

static void aml_pass(aml_walk *w)
{
    static const char seven_terms[] = "ttttttt";
    size_t pos = 0;

    w->frame_count = 0;
    w->saved_count = 0;
    w->scope.segments = 0;
    aml_scope_rehash(w);
    if (!aml_push(w, "", w->size, 0, 'L')) {
        return;
    }
    while (w->frame_count != 0 && !w->oom && !w->stop) {
        aml_frame *f = &w->frames[w->frame_count - 1];
        xxbyte_instruction insn;
        xxbyte_aml_item item;
        xxbyte_status status;
        const xxbyte_aml_opcode_info *info = NULL;
        const char *args = "";
        size_t end = f->end, child_end = f->end;
        uint32_t depth = f->depth;
        char c;

        memset(&item, 0, sizeof(item));
        item.depth = depth;
        item.offset = pos;
        if (f->list != 0) {
            if (pos >= f->end) {
                aml_pop(w);
                continue;
            }
            c = f->list == 'L' ? 's' : f->list == 'P' ? 'e' : 'F';
            item.flags |= f->list == 'L' ? XXBYTE_AML_ITEM_STATEMENT : XXBYTE_AML_ITEM_ELEMENT;
        } else {
            c = *f->args;
            if (c == '\0') {
                aml_pop(w);
                continue;
            }
            ++f->args;
            if (c == 'B') {
                while (pos < end && !w->stop) {
                    item.kind = XXBYTE_AML_ITEM_INSTRUCTION;
                    item.context.kind = XXBYTE_AML_CONTEXT_BYTELIST;
                    item.context.size = (uint32_t)(end - pos < AML_BYTELIST_CHUNK ? end - pos : AML_BYTELIST_CHUNK);
                    item.offset = pos;
                    item.size = item.context.size;
                    if (!w->collecting) {
                        if (xxbyte_decode_ex(XXBYTE_FAMILY_AML, XXBYTE_AML_MODE_DEFAULT, &item.context, w->aml + pos, end - pos, w->address + pos, &insn) != XXBYTE_STATUS_OK) {
                            break; /* cannot happen */
                        }
                        aml_emit(w, &insn, &item);
                    }
                    pos += item.context.size;
                }
                pos = end;
                continue;
            }
            if (c == 'L' || c == 'P' || c == 'F') {
                (void)aml_push(w, "", end, depth, (uint8_t)c);
                continue;
            }
            if (pos >= end) {
                item.kind = XXBYTE_AML_ITEM_MISSING;
                f->args = "";
                aml_emit(w, NULL, &item);
                continue;
            }
        }

        /* what stands here */
        item.context.kind = XXBYTE_AML_CONTEXT_TERM;
        status = XXBYTE_STATUS_OK;
        switch (c) {
            case 'D':
                item.context.kind = XXBYTE_AML_CONTEXT_DEFNAME;
                break;
            case 'M':
                item.context.kind = XXBYTE_AML_CONTEXT_MATCHOP;
                break;
            case 'f':
                item.context.kind = XXBYTE_AML_CONTEXT_FIELDFLAGS;
                break;
            case 'o':
                item.context.kind = XXBYTE_AML_CONTEXT_TIMEOUT;
                break;
            case 'F':
                item.context.kind = XXBYTE_AML_CONTEXT_FIELD;
                break;
            default: {
                uint8_t b = w->aml[pos];
                if (c == 'T' && b == 0x00) {
                    item.context.kind = XXBYTE_AML_CONTEXT_TARGET;
                } else if (XXBYTE_AML_NAME_START(b) && (c == 's' || c == 't' || c == 'S' || c == 'T')) {
                    xxbyte_aml_name name;
                    status = xxbyte_aml_name_read(w->aml + pos, end - pos, &name);
                    if (status == XXBYTE_STATUS_OK) {
                        const aml_def *d = aml_lookup(w, w->aml + pos, &name);
                        if (d == NULL) {
                            uint32_t n = name.segments != 0 ? aml_predefined_arguments(w->aml + pos + name.size - 4) : 0;
                            w->uncertain = 1;
                            if (n != 0) {
                                item.context.kind = XXBYTE_AML_CONTEXT_CALL;
                                item.context.argc = n;
                                item.flags |= XXBYTE_AML_ITEM_UNRESOLVED;
                            } else if (c == 's' && (w->flags & XXBYTE_AML_WALK_NO_GUESS) == 0) {
                                n = aml_guess_arguments(w, pos + name.size, end);
                            }
                            if (item.context.kind == XXBYTE_AML_CONTEXT_CALL) {
                                /* a predefined method */
                            } else if (n != 0) {
                                item.context.kind = XXBYTE_AML_CONTEXT_CALL;
                                item.context.argc = n;
                                item.context.flags = XXBYTE_AML_OPERAND_GUESSED;
                                item.flags |= XXBYTE_AML_ITEM_GUESSED;
                            } else {
                                item.flags |= XXBYTE_AML_ITEM_UNRESOLVED;
                            }
                        } else if (d->argc != AML_NOT_METHOD) {
                            item.context.kind = XXBYTE_AML_CONTEXT_CALL;
                            item.context.argc = d->argc;
                        }
                    }
                }
                break;
            }
        }
        if (status == XXBYTE_STATUS_OK) {
            status = xxbyte_decode_ex(XXBYTE_FAMILY_AML, XXBYTE_AML_MODE_DEFAULT, &item.context, w->aml + pos, end - pos, w->address + pos, &insn);
        }
        if (status == XXBYTE_STATUS_OK) {
            if (insn.id == XXBYTE_AML_ID_CALL) {
                args = seven_terms + (7u - (item.context.argc & 7u));
            } else if (insn.id == XXBYTE_AML_ID_CONNECTFIELD) {
                args = "c";
            } else if (insn.id < XXBYTE_AML_ID_REF) {
                info = xxbyte_aml_opcode_find(insn.opcode);
                args = info->args;
                if (info->fields[0] == 'p') {
                    /* the package starts at its PkgLength, right after the opcode */
                    uint64_t package_end = (uint64_t)pos + (insn.opcode > 0xFF ? 2u : 1u) + (uint64_t)insn.operands[0].value;
                    if (package_end > end) {
                        status = XXBYTE_STATUS_TRUNCATED;
                    } else if (package_end < pos + insn.size) {
                        status = XXBYTE_STATUS_INVALID_INSTRUCTION;
                    } else {
                        child_end = (size_t)package_end;
                    }
                }
            }
            if (status == XXBYTE_STATUS_OK && args[0] != '\0' && depth >= XXBYTE_AML_MAX_DEPTH) {
                status = XXBYTE_STATUS_LIMIT_REACHED;
            }
        }
        if (status != XXBYTE_STATUS_OK) {
            /* give up on the list this is in: its rest is raw bytes */
            size_t i = w->frame_count - 1;
            while (w->frames[i].list == 0) {
                --i;
            }
            item.kind = XXBYTE_AML_ITEM_RAW;
            item.flags = 0;
            item.status = status;
            item.depth = w->frames[i].depth;
            item.size = w->frames[i].end - pos;
            item.context.kind = XXBYTE_AML_CONTEXT_BYTELIST;
            while (w->frame_count - 1 > i) {
                aml_pop(w);
            }
            aml_emit(w, NULL, &item);
            pos = w->frames[i].end;
            continue;
        }
        item.kind = XXBYTE_AML_ITEM_INSTRUCTION;
        item.size = insn.size;
        aml_emit(w, &insn, &item);
        pos += insn.size;
        if (args[0] != '\0') {
            if (!aml_push(w, args, child_end, depth + 1, 0)) {
                break;
            }
            if (info != NULL && aml_opens_scope(insn.opcode)) {
                if (!aml_enter_scope(w, &insn)) {
                    break;
                }
                w->frames[w->frame_count - 1].scope = 1;
            }
        } else if (child_end != end) {
            pos = child_end; /* not reached: every package opcode has operands */
        }
    }
    while (w->frame_count != 0) {
        aml_pop(w);
    }
}

xxbyte_status xxbyte_aml_walk(const uint8_t *aml, size_t size, uint64_t address, const xxbyte_aml_options *options, xxbyte_aml_visitor visitor, void *user, xxbyte_aml_stats *stats)
{
    aml_walk *w;
    xxbyte_status status = XXBYTE_STATUS_OK;
    uint32_t passes = 0;
    size_t i, predefined = 0;

    if (stats != NULL) {
        memset(stats, 0, sizeof(*stats));
    }
    if ((aml == NULL && size != 0) || (options != NULL && options->methods == NULL && options->method_count != 0) ||
        (options != NULL && (options->flags & ~(uint32_t)XXBYTE_AML_WALK_NO_GUESS) != 0)) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    w = (aml_walk *)xx_mem_alloc(sizeof(*w));
    if (w == NULL) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    memset(w, 0, sizeof(*w));
    w->aml = aml;
    w->size = size;
    w->address = address;
    w->flags = options != NULL ? options->flags : 0u;
    /* the predefined root objects (ACPI 6.5, 5.3.1 and 5.7) */
    {
        static const char roots[][6] = {"_GPE-", "_PR_-", "_SB_-", "_SI_-", "_TZ_-", "_GL_-", "_OS_-", "_REV-", "_OSI1"};
        for (i = 0; i < sizeof(roots) / sizeof(roots[0]); ++i) {
            aml_define(w, (const uint8_t *)roots[i], 1, roots[i][4] == '-' ? AML_NOT_METHOD : (uint8_t)(roots[i][4] - '0'), 0);
        }
        predefined = w->def_count;
    }
    for (i = 0; options != NULL && i < options->method_count; ++i) {
        uint8_t encoded[2 + AML_PATH_BYTES];
        size_t n = 0;
        xxbyte_aml_name name;
        const char *path = options->methods[i].path;
        if (path == NULL || options->methods[i].argc > 7 || xxbyte_aml_encode_name(path, strlen(path), encoded, sizeof(encoded), &n) != XXBYTE_STATUS_OK ||
            xxbyte_aml_name_read(encoded, n, &name) != XXBYTE_STATUS_OK || name.prefixes != 0) {
            status = XXBYTE_STATUS_INVALID_ARGUMENT;
            break;
        }
        aml_define(w, encoded + name.seg_offset, name.segments, (uint8_t)options->methods[i].argc, 0);
    }
    if (status == XXBYTE_STATUS_OK && size != 0) {
        w->collecting = 1;
        do {
            w->uncertain = 0;
            w->changed = 0;
            aml_pass(w);
            ++passes;
        } while (!w->oom && w->uncertain && w->changed && passes < AML_MAX_COLLECT_PASSES);
        w->collecting = 0;
        w->visitor = visitor;
        w->user = user;
        w->stats = stats;
        if (!w->oom) {
            aml_pass(w);
        }
    }
    if (w->oom) {
        status = XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    if (stats != NULL) {
        stats->passes = passes;
        for (i = predefined; i < w->def_count; ++i) {
            if (w->defs[i].argc == AML_NOT_METHOD) {
                ++stats->names;
            } else {
                ++stats->methods;
            }
        }
    }
    xx_mem_free(w->defs);
    xx_mem_free(w->slots);
    xx_mem_free(w->keys);
    xx_mem_free(w->saved);
    xx_mem_free(w->frames);
    xx_mem_free(w);
    return status;
}

#endif
