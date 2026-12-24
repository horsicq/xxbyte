/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Pickle file listing: raw pickle files (one or more pickles back to back)
 * and the ".pkl" members of ZIP archives (PyTorch). Each pickle is listed
 * with the checks of pickletools.dis (CPython 3.14): a crude stack and memo
 * emulation that reports the memo index of MEMOIZE, the MARK that a mark
 * opcode pops, and the errors dis raises. The listing goes on after such
 * an error, because the unpickler itself does not make those checks. Strings
 * on the emulated stack let STACK_GLOBAL, REDUCE, NEWOBJ, OBJ and BUILD name
 * what they import and call.
 */

#include "xxbyte_pickle_internal.h"
#include "xxbyte/xxbyte_xxfc.h"

#include <xxfclib/memory/xx_memory.h>

#if XXBYTE_USE_PICKLE

#define LISTING_BYTES 8u
#define LISTING_BYTES_WIDTH (LISTING_BYTES * 3u - 1u)
#define LONG_ARGUMENT 1024u
#define TAG_LIMIT 200u
#define MAX_IMPORTS 1000u
#define MAX_STACK_REPR 10000u
#define ZIP_MEMBER_LIMIT (1024u * 1024u * 1024u)

/* Stack object kinds (pickletools StackObject names). */
enum {
    ST_ANY,
    ST_INT,
    ST_INT_OR_BOOL,
    ST_BOOL,
    ST_FLOAT,
    ST_BYTES,
    ST_BYTEARRAY,
    ST_BYTES_OR_STR,
    ST_STR,
    ST_LIST,
    ST_TUPLE,
    ST_DICT,
    ST_SET,
    ST_FROZENSET,
    ST_NONE,
    ST_BUFFER,
    ST_MARK,
    ST_SLICE
};

static const char *const st_names[] = {"any",  "int",   "int_or_bool", "bool", "float",     "bytes", "bytearray", "bytes_or_str", "str",
                                       "list", "tuple", "dict",        "set",  "frozenset", "None",  "buffer",    "mark"};

/* stack_before / stack_after as letters:
 * a any, i int, I int_or_bool, b bool, f float, y bytes, Y bytearray,
 * B bytes_or_str, s str, l list, t tuple, d dict, S set, F frozenset,
 * N None, u buffer, m mark, * stackslice */
typedef struct pk_effect {
    const char *before;
    const char *after;
} pk_effect;

static const pk_effect effects[256] = {
    ['('] = {"", "m"},     [')'] = {"", "t"},     ['.'] = {"a", ""},      ['0'] = {"a", ""},      ['1'] = {"m*", ""},     ['2'] = {"a", "aa"},
    ['B'] = {"", "y"},     ['C'] = {"", "y"},     ['F'] = {"", "f"},      ['G'] = {"", "f"},      ['I'] = {"", "I"},      ['J'] = {"", "i"},
    ['K'] = {"", "i"},     ['L'] = {"", "i"},     ['M'] = {"", "i"},      ['N'] = {"", "N"},      ['P'] = {"", "a"},      ['Q'] = {"a", "a"},
    ['R'] = {"aa", "a"},   ['S'] = {"", "B"},     ['T'] = {"", "B"},      ['U'] = {"", "B"},      ['V'] = {"", "s"},      ['X'] = {"", "s"},
    [']'] = {"", "l"},     ['a'] = {"la", "l"},   ['b'] = {"aa", "a"},    ['c'] = {"", "a"},      ['d'] = {"m*", "d"},    ['e'] = {"lm*", "l"},
    ['g'] = {"", "a"},     ['h'] = {"", "a"},     ['i'] = {"m*", "a"},    ['j'] = {"", "a"},      ['l'] = {"m*", "l"},    ['o'] = {"ma*", "a"},
    ['p'] = {"", ""},      ['q'] = {"", ""},      ['r'] = {"", ""},       ['s'] = {"daa", "d"},   ['t'] = {"m*", "t"},    ['u'] = {"dm*", "d"},
    ['}'] = {"", "d"},     [0x80] = {"", ""},     [0x81] = {"aa", "a"},   [0x82] = {"", "a"},     [0x83] = {"", "a"},     [0x84] = {"", "a"},
    [0x85] = {"a", "t"},   [0x86] = {"aa", "t"},  [0x87] = {"aaa", "t"},  [0x88] = {"", "b"},     [0x89] = {"", "b"},     [0x8A] = {"", "i"},
    [0x8B] = {"", "i"},    [0x8C] = {"", "s"},    [0x8D] = {"", "s"},     [0x8E] = {"", "y"},     [0x8F] = {"", "S"},     [0x90] = {"Sm*", "S"},
    [0x91] = {"m*", "F"},  [0x92] = {"aaa", "a"}, [0x93] = {"ss", "a"},   [0x94] = {"a", "a"},    [0x95] = {"", ""},      [0x96] = {"", "Y"},
    [0x97] = {"", "u"},    [0x98] = {"u", "u"},
};

static uint8_t st_of(char c)
{
    switch (c) {
        case 'i': return ST_INT;
        case 'I': return ST_INT_OR_BOOL;
        case 'b': return ST_BOOL;
        case 'f': return ST_FLOAT;
        case 'y': return ST_BYTES;
        case 'Y': return ST_BYTEARRAY;
        case 'B': return ST_BYTES_OR_STR;
        case 's': return ST_STR;
        case 'l': return ST_LIST;
        case 't': return ST_TUPLE;
        case 'd': return ST_DICT;
        case 'S': return ST_SET;
        case 'F': return ST_FROZENSET;
        case 'N': return ST_NONE;
        case 'u': return ST_BUFFER;
        case 'm': return ST_MARK;
        case '*': return ST_SLICE;
        default: return ST_ANY;
    }
}

typedef struct pk_elem {
    uint8_t type; /* the kind pickletools.dis tracks */
    uint8_t str;  /* the object is a str (also after MEMOIZE and DUP, which dis types "any") */
    int32_t tag;  /* offset + 1 into the tag text, 0 = none */
} pk_elem;

typedef struct pk_memo {
    int64_t key;
    int32_t big; /* offset + 1 of a decimal key too wide for key, 0 = none */
    pk_elem value;
} pk_memo;

typedef struct pk_list {
    const uint8_t *data;
    size_t size;
    uint32_t flags;
    uint32_t mode;
    xx_buf_t *out;
    /* emulation */
    pk_elem *stack;
    size_t depth, stack_cap;
    uint64_t *marks;
    size_t mark_count, mark_cap;
    pk_memo *memo;
    size_t memo_count, memo_cap;
    xx_buf_t tags; /* NUL-terminated strings */
    int32_t *imports;
    size_t import_count;
    unsigned calls;
    int errors;
    int oom;
} pk_list;

static int grow(void **p, size_t *cap, size_t need, size_t item)
{
    void *q;
    size_t c = *cap ? *cap : 16;
    if (need <= *cap) return 1;
    while (c < need) c *= 2;
    q = xx_mem_realloc(*p, c * item);
    if (q == NULL) return 0;
    *p = q;
    *cap = c;
    return 1;
}

static void reset(pk_list *l)
{
    l->depth = 0;
    l->mark_count = 0;
    l->memo_count = 0;
    xx_buf_clear(&l->tags);
    xx_buf_append_char(&l->tags, 0);
    l->import_count = 0;
    l->calls = 0;
    l->errors = 0;
}

static void push(pk_list *l, const pk_elem *e)
{
    if (!grow((void **)&l->stack, &l->stack_cap, l->depth + 1, sizeof(pk_elem))) {
        l->oom = 1;
        return;
    }
    l->stack[l->depth] = *e;
    ++l->depth;
}

/* A tag from text, printable ASCII kept, other bytes as \xNN. */
static int32_t make_tag(pk_list *l, const char *prefix, const uint8_t *p, size_t n, const char *suffix)
{
    size_t at = l->tags.size, i, shown = 0;
    if (at > (size_t)INT32_MAX - 4096u) return 0;
    if (prefix) xx_buf_append_str(&l->tags, prefix);
    for (i = 0; i < n && shown < TAG_LIMIT; ++i, ++shown) {
        if (p[i] >= 0x20 && p[i] < 0x7F && p[i] != '\\') xx_buf_append_char(&l->tags, (char)p[i]);
        else xx_buf_appendf(&l->tags, "\\x%02X", (unsigned)p[i]);
    }
    if (i < n) xx_buf_append_str(&l->tags, "...");
    if (suffix) xx_buf_append_str(&l->tags, suffix);
    xx_buf_append_char(&l->tags, 0);
    if (!xx_buf_ok(&l->tags)) {
        l->oom = 1;
        return 0;
    }
    return (int32_t)at + 1;
}

static const char *tag_text(const pk_list *l, int32_t tag)
{
    return tag > 0 ? l->tags.data + (tag - 1) : NULL;
}

/* tag_text for printing: "?" when there is no tag (out of memory). */
static const char *tag_shown(const pk_list *l, int32_t tag)
{
    const char *s = tag_text(l, tag);
    return s ? s : "?";
}

/* A tag for the decoded value of a string operand. */
static int32_t string_tag(pk_list *l, const xxbyte_instruction *insn, uint32_t index)
{
    xx_buf_t b;
    int32_t tag = 0;
    const xxbyte_operand *o = &insn->operands[index];
    xx_buf_init(&b);
    if (xxbyte_pickle_text_utf8(&b, o->kind, insn->code + o->value, o->size < 4096u ? o->size : 4096u) || b.size)
        tag = make_tag(l, NULL, (const uint8_t *)(b.data ? b.data : ""), b.size, NULL);
    xx_buf_free(&b);
    return tag;
}

static int32_t join_tag(pk_list *l, int32_t a, const char *sep, int32_t b, const char *suffix)
{
    size_t at = l->tags.size;
    const char *ta = tag_text(l, a), *tb = tag_text(l, b);
    xx_buf_t tmp;
    xx_buf_init(&tmp);
    xx_buf_append_str(&tmp, ta ? ta : "?");
    if (sep) {
        xx_buf_append_str(&tmp, sep);
        xx_buf_append_str(&tmp, tb ? tb : "?");
    }
    if (suffix) xx_buf_append_str(&tmp, suffix);
    if (!xx_buf_ok(&tmp) || at > (size_t)INT32_MAX - 4096u) {
        xx_buf_free(&tmp);
        return 0;
    }
    xx_buf_append(&l->tags, tmp.data, tmp.size);
    xx_buf_append_char(&l->tags, 0);
    xx_buf_free(&tmp);
    if (!xx_buf_ok(&l->tags)) {
        l->oom = 1;
        return 0;
    }
    return (int32_t)at + 1;
}

static void add_import(pk_list *l, int32_t tag)
{
    size_t i;
    const char *t = tag_text(l, tag);
    if (t == NULL || l->import_count >= MAX_IMPORTS) return;
    for (i = 0; i < l->import_count; ++i)
        if (strcmp(tag_text(l, l->imports[i]), t) == 0) return;
    l->imports[l->import_count++] = tag;
}

/* memo keys: int64, or the normalized decimal of a wider text key */
typedef struct pk_key {
    int none;      /* MEMOIZE: printed as None */
    int boolean;   /* printed as False/True */
    int64_t value;
    const char *big;
} pk_key;

static pk_memo *memo_find(pk_list *l, const pk_key *k)
{
    size_t i;
    for (i = l->memo_count; i-- > 0;) {
        pk_memo *m = &l->memo[i];
        if (k->big) {
            if (m->big && strcmp(tag_text(l, m->big), k->big) == 0) return m;
        } else if (!m->big && m->key == k->value) {
            return m;
        }
    }
    return NULL;
}

static void key_repr(xx_buf_t *out, const pk_key *k)
{
    if (k->none) xx_buf_append_str(out, "None");
    else if (k->boolean) xx_buf_append_str(out, k->value ? "True" : "False");
    else if (k->big) xx_buf_append_str(out, k->big);
    else xx_buf_appendf(out, "%lld", (long long)k->value);
}

/* ------------------------------------------------------------------------ */

static int prefix(pk_list *l, uint64_t address, const uint8_t *bytes, size_t size)
{
    size_t i, shown = size < LISTING_BYTES ? size : LISTING_BYTES, width = 0;
    xx_buf_t *out = l->out;
    if ((l->flags & XXBYTE_LISTING_NO_ADDRESS) == 0) xx_buf_appendf(out, "%08llX  ", (unsigned long long)address);
    if ((l->flags & XXBYTE_LISTING_NO_BYTES) != 0) return 1;
    for (i = 0; i < shown; ++i) {
        if (i + 1 == LISTING_BYTES && size > LISTING_BYTES) {
            xx_buf_append_str(out, "..");
            width += 2;
            break;
        }
        xx_buf_appendf(out, i == 0 ? "%02X" : " %02X", bytes[i]);
        width += i == 0 ? 2 : 3;
    }
    while (width < LISTING_BYTES_WIDTH + 2) {
        xx_buf_append_char(out, ' ');
        ++width;
    }
    return 1;
}

static void error_line(pk_list *l, const char *text)
{
    xx_buf_appendf(l->out, "; error: %s%s\n", text, l->errors == 0 ? " (pickletools.dis stops here)" : "");
    ++l->errors;
}

/* One stack/memo step as pickletools.dis makes it. comment receives the
 * line's notes, errors the error (both appended). Returns 0 for the
 * IndexError dis raises before it prints the line. */
static int emulate(pk_list *l, uint64_t pos, const xxbyte_instruction *insn, xx_buf_t *comment, xx_buf_t *error)
{
    uint8_t op = (uint8_t)insn->opcode;
    const pk_effect *e = &effects[op];
    size_t numtopop = strlen(e->before), i;
    const char *mark_in_before = strchr(e->before, 'm');
    pk_elem after[3];
    size_t nafter = strlen(e->after);
    int err = 0, index_error = 0;
    for (i = 0; i < nafter; ++i) {
        after[i].type = st_of(e->after[i]);
        after[i].str = after[i].type == ST_STR;
        after[i].tag = 0;
    }
    if (mark_in_before || (op == '0' && l->depth && l->stack[l->depth - 1].type == ST_MARK)) {
        if (l->mark_count) {
            uint64_t markpos = l->marks[--l->mark_count];
            xx_buf_appendf(comment, "  ; MARK at %08llX", (unsigned long long)markpos);
            for (;;) {
                if (l->depth == 0) {
                    index_error = 1; /* IndexError: list index out of range */
                    break;
                }
                if (l->stack[l->depth - 1].type == ST_MARK) break;
                --l->depth;
            }
            if (!index_error) --l->depth;
            numtopop = mark_in_before ? (size_t)(mark_in_before - e->before) : 0;
        } else {
            xx_buf_append_str(error, "no MARK exists on stack");
            err = 1;
        }
    }
    if (op == 'p' || op == 'q' || op == 'r' || op == 0x94) {
        pk_key k;
        xx_buf_t big;
        memset(&k, 0, sizeof(k));
        xx_buf_init(&big);
        if (op == 0x94) {
            k.none = 1;
            k.value = (int64_t)l->memo_count;
            xx_buf_appendf(comment, "  ; memo[%llu]", (unsigned long long)l->memo_count);
        } else if (insn->operands[0].type == XXBYTE_OPERAND_BYTES) {
            xxbyte_pickle_decimal_text(&big, insn->code + insn->operands[0].value, insn->operands[0].size);
            xx_buf_append_char(&big, 0);
            k.big = big.data;
        } else {
            k.value = insn->operands[0].value;
            k.boolean = (insn->operands[0].flags & XXBYTE_PICKLE_OPERAND_FLAG_BOOL) != 0;
        }
        if (!err) {
            pk_memo *old = memo_find(l, &k);
            if (old) {
                /* pickletools 3.13 and older stop here ("memo key %r
                 * already defined"); 3.14 and the unpickler overwrite */
                xx_buf_append_str(comment, "  ; memo key ");
                key_repr(comment, &k);
                xx_buf_append_str(comment, " redefined");
            }
            if (l->depth == 0) {
                xx_buf_append_str(error, "stack is empty -- can't store into memo");
                err = 1;
            } else if (l->stack[l->depth - 1].type == ST_MARK) {
                xx_buf_append_str(error, "can't store markobject in the memo");
                err = 1;
            } else if (old) {
                old->value = l->stack[l->depth - 1];
            } else if (grow((void **)&l->memo, &l->memo_cap, l->memo_count + 1, sizeof(pk_memo))) {
                pk_memo *m = &l->memo[l->memo_count++];
                m->key = k.value;
                m->big = k.big ? make_tag(l, NULL, (const uint8_t *)k.big, strlen(k.big), NULL) : 0;
                m->value = l->stack[l->depth - 1];
            } else {
                l->oom = 1;
            }
        }
        xx_buf_free(&big);
    } else if (op == 'g' || op == 'h' || op == 'j') {
        pk_key k;
        pk_memo *m;
        xx_buf_t big;
        memset(&k, 0, sizeof(k));
        xx_buf_init(&big);
        if (insn->operands[0].type == XXBYTE_OPERAND_BYTES) {
            xxbyte_pickle_decimal_text(&big, insn->code + insn->operands[0].value, insn->operands[0].size);
            xx_buf_append_char(&big, 0);
            k.big = big.data;
        } else {
            k.value = insn->operands[0].value;
            k.boolean = (insn->operands[0].flags & XXBYTE_PICKLE_OPERAND_FLAG_BOOL) != 0;
        }
        m = memo_find(l, &k);
        if (m) after[0] = m->value;
        else if (!err) {
            xx_buf_append_str(error, "memo key ");
            key_repr(error, &k);
            xx_buf_append_str(error, " has never been stored into");
            err = 1;
        }
        xx_buf_free(&big);
    }
    if (err) {
        /* dis stops here; carry on as gently as possible */
        if (numtopop > l->depth) numtopop = l->depth;
    } else if (l->depth < numtopop) {
        xx_buf_appendf(error, "tries to pop %u items from stack with only %u items", (unsigned)numtopop, (unsigned)l->depth);
        numtopop = l->depth;
    }
    /* tags: values the import notes follow */
    /* MEMOIZE leaves the object in place and DUP copies it: keep its type
     * and tag (a memoized module string still names a STACK_GLOBAL) */
    if (op == 0x94 && l->depth) {
        after[0].tag = l->stack[l->depth - 1].tag;
        after[0].str = l->stack[l->depth - 1].str;
    }
    if (op == '2' && l->depth) {
        after[0].tag = after[1].tag = l->stack[l->depth - 1].tag;
        after[0].str = after[1].str = l->stack[l->depth - 1].str;
    }
    l->depth -= numtopop;
    if (strchr(e->after, 'm')) {
        if (!grow((void **)&l->marks, &l->mark_cap, l->mark_count + 1, sizeof(uint64_t))) l->oom = 1;
        else l->marks[l->mark_count++] = pos;
    }
    for (i = 0; i < nafter; ++i) push(l, &after[i]);
    return !index_error;
}

/* The import and call notes, from the stack before the opcode runs. */
static int32_t notes(pk_list *l, const xxbyte_instruction *insn, xx_buf_t *comment)
{
    uint8_t op = (uint8_t)insn->opcode;
    size_t d = l->depth;
    int32_t result = 0;
    const char *t;
    switch (op) {
        case 'c':
        case 'i': {
            int32_t m = make_tag(l, NULL, insn->code + insn->operands[0].value, insn->operands[0].size, NULL);
            int32_t n = make_tag(l, NULL, insn->code + insn->operands[1].value, insn->operands[1].size, NULL);
            result = join_tag(l, m, ".", n, NULL);
            add_import(l, result);
            xx_buf_appendf(comment, "  ; import %s", tag_shown(l, result));
            if (op == 'i') {
                ++l->calls;
                xx_buf_appendf(comment, ", call %s", tag_shown(l, result));
                result = join_tag(l, result, NULL, 0, "()");
            }
            break;
        }
        case 0x93:
            if (d >= 2 && l->stack[d - 1].tag && l->stack[d - 2].tag && l->stack[d - 1].str && l->stack[d - 2].str) {
                result = join_tag(l, l->stack[d - 2].tag, ".", l->stack[d - 1].tag, NULL);
                add_import(l, result);
                xx_buf_appendf(comment, "  ; import %s", tag_shown(l, result));
            } else {
                result = make_tag(l, "<dynamic import>", NULL, 0, NULL);
                add_import(l, result);
                xx_buf_append_str(comment, "  ; import ? (module and name not constant)");
            }
            break;
        case 'R':
        case 0x81:
        case 0x92: {
            size_t at = op == 0x92 ? 3 : 2;
            t = d >= at ? tag_text(l, l->stack[d - at].tag) : NULL;
            ++l->calls;
            xx_buf_appendf(comment, "  ; %s %s", op == 'R' ? "call" : "new", t ? t : "?");
            if (t) result = join_tag(l, l->stack[d - at].tag, NULL, 0, "()");
            break;
        }
        case 'o': {
            size_t i = d;
            while (i > 0 && l->stack[i - 1].type != ST_MARK) --i;
            t = (i > 0 && i < d) ? tag_text(l, l->stack[i].tag) : NULL;
            ++l->calls;
            xx_buf_appendf(comment, "  ; call %s", t ? t : "?");
            if (t) result = join_tag(l, l->stack[i].tag, NULL, 0, "()");
            break;
        }
        case 'b':
            t = d >= 2 ? tag_text(l, l->stack[d - 2].tag) : NULL;
            ++l->calls;
            xx_buf_appendf(comment, "  ; setstate %s", t ? t : "?");
            if (d >= 2) result = l->stack[d - 2].tag;
            break;
        case 0x82:
        case 0x83:
        case 0x84:
            xx_buf_appendf(comment, "  ; extension code %lld (copyreg)", (long long)insn->operands[0].value);
            result = make_tag(l, "<extension>", NULL, 0, NULL);
            add_import(l, result);
            break;
        case 'P':
        case 'Q':
            ++l->calls;
            xx_buf_append_str(comment, "  ; persistent_load");
            break;
        case 'S':
        case 'T':
        case 'U':
        case 'V':
        case 'X':
        case 0x8C:
        case 0x8D:
            result = string_tag(l, insn, 0);
            break;
        default: break;
    }
    return result;
}

static void put_opcode_repr(xx_buf_t *out, uint8_t op)
{
    xxbyte_pickle_put_literal(out, XXBYTE_PICKLE_TEXT_BINARY, &op, 1, 0);
}

/* Lists one pickle at data[start..]; *end receives the offset after STOP.
 * Returns 1 when a STOP ended it, 0 otherwise, -1 when not even the first
 * opcode decodes. */
static int list_pickle(pk_list *l, size_t start, size_t *end, unsigned number)
{
    size_t pos = start;
    int maxproto = -1, decoded = 0;
    uint64_t frame_end = 0;
    xx_buf_t comment, error, text;
    xxbyte_fmt fmt;
    int result = 0;
    xx_buf_init(&comment);
    xx_buf_init(&error);
    xx_buf_init(&text);
    reset(l);
    xx_buf_appendf(l->out, "; pickle %u at %08llX\n", number, (unsigned long long)start);
    for (;;) {
        xxbyte_instruction insn;
        uint64_t full = 0;
        xxbyte_status st;
        int32_t tag;
        size_t i;
        if (pos >= l->size) {
            error_line(l, "pickle exhausted before seeing STOP");
            break;
        }
        memset(&insn, 0, sizeof(insn));
        insn.family = XXBYTE_FAMILY_PICKLE;
        insn.mode = l->mode;
        insn.address = pos;
        insn.code = l->data + pos;
        st = xxbyte_pickle_decode_one(l->mode, l->data + pos, l->size - pos, pos, &insn, &full);
        if (st == XXBYTE_STATUS_LIMIT_REACHED) {
            /* longer than an instruction can be: list it, skip it */
            prefix(l, pos, l->data + pos, (size_t)(full < 16 ? full : 16));
            xx_buf_appendf(l->out, "%s ...(%llu bytes)\n", insn.mnemonic ? insn.mnemonic : "?", (unsigned long long)full);
            reset(l);
            ++l->errors;
            pos += (size_t)full;
            continue;
        }
        if (st != XXBYTE_STATUS_OK) {
            xx_buf_clear(&error);
            if (xxbyte_pickle_ops_table[l->data[pos]].name == NULL) {
                xx_buf_appendf(&error, "at position %llu, opcode ", (unsigned long long)pos);
                put_opcode_repr(&error, l->data[pos]);
                xx_buf_append_str(&error, " unknown");
            } else if (xxbyte_pickle_ops_table[l->data[pos]].proto > l->mode) {
                xx_buf_appendf(&error, "at position %llu, opcode %s is not in protocol %u", (unsigned long long)pos, xxbyte_pickle_ops_table[l->data[pos]].name,
                               (unsigned)l->mode);
            } else {
                xx_buf_appendf(&error, "at position %llu, %s of %s", (unsigned long long)pos,
                               st == XXBYTE_STATUS_TRUNCATED ? "truncated argument" : "invalid argument", xxbyte_pickle_ops_table[l->data[pos]].name);
            }
            xx_buf_append_char(&error, 0);
            error_line(l, error.data ? error.data : "?");
            if (!decoded) result = -1;
            break;
        }
        decoded = 1;
        if (xxbyte_pickle_ops_table[insn.opcode].proto > maxproto) maxproto = xxbyte_pickle_ops_table[insn.opcode].proto;
        xx_buf_clear(&comment);
        xx_buf_clear(&error);
        tag = notes(l, &insn, &comment);
        {
            size_t indent = l->mark_count;
            /* dis raises the IndexError before it prints the line */
            if (!emulate(l, pos, &insn, &comment, &error)) error_line(l, "list index out of range");
            if (insn.opcode == 0x95) {
                uint64_t fe = pos + 9u + (uint64_t)insn.operands[0].value;
                if (frame_end > pos) xx_buf_appendf(&comment, "  ; warning: FRAME inside the frame that ends at %08llX", (unsigned long long)frame_end);
                if ((uint64_t)insn.operands[0].value > (uint64_t)l->size || fe > l->size) xx_buf_append_str(&comment, "  ; frame runs past the end of the data");
                else xx_buf_appendf(&comment, "  ; frame ends at %08llX", (unsigned long long)fe);
                frame_end = fe < (uint64_t)insn.operands[0].value ? UINT64_MAX : fe;
            } else if (frame_end > pos && pos + insn.size > frame_end) {
                xx_buf_appendf(&comment, "  ; warning: crosses the frame end at %08llX", (unsigned long long)frame_end);
            }
            prefix(l, pos, l->data + pos, insn.size);
            for (i = 0; i < indent; ++i) xx_buf_append_str(l->out, "    ");
        }
        xx_buf_clear(&text);
        memset(&fmt, 0, sizeof(fmt));
        fmt.out = &text;
        xx_buf_append_str(&text, insn.mnemonic);
        xxbyte_pickle_put_operands(&insn, &fmt, (l->flags & XXBYTE_LISTING_EXACT) ? 0 : LONG_ARGUMENT);
        if (text.size) xx_buf_append(l->out, text.data, text.size);
        if (comment.size) xx_buf_append(l->out, comment.data, comment.size);
        xx_buf_append_char(l->out, '\n');
        if (error.size) {
            xx_buf_append_char(&error, 0);
            error_line(l, error.data);
        }
        if (tag && l->depth && insn.opcode != 0x94 && insn.opcode != '2') l->stack[l->depth - 1].tag = tag;
        pos += insn.size;
        if (insn.opcode == '.') {
            result = 1;
            break;
        }
        if (l->oom) break;
    }
    if (result == 1) {
        xx_buf_appendf(l->out, "; highest protocol among opcodes = %d\n", maxproto);
        if (l->depth) {
            size_t i;
            xx_buf_clear(&error);
            xx_buf_append_str(&error, "stack not empty after STOP: [");
            for (i = 0; i < l->depth && i < MAX_STACK_REPR; ++i) xx_buf_appendf(&error, "%s%s", i ? ", " : "", st_names[l->stack[i].type]);
            if (i < l->depth) xx_buf_append_str(&error, ", ...");
            xx_buf_append_str(&error, "]");
            xx_buf_append_char(&error, 0);
            error_line(l, error.data);
        }
    }
    if (l->import_count) {
        size_t i;
        xx_buf_append_str(l->out, "; imports:");
        for (i = 0; i < l->import_count; ++i) xx_buf_appendf(l->out, "%s %s", i ? "," : "", tag_shown(l, l->imports[i]));
        xx_buf_append_char(l->out, '\n');
    }
    if (l->calls) xx_buf_appendf(l->out, "; calls: %u\n", l->calls);
    xx_buf_free(&comment);
    xx_buf_free(&error);
    xx_buf_free(&text);
    *end = pos;
    return result;
}

static int next_is_pickle(const uint8_t *p, size_t n)
{
    return n >= 2 && p[0] == 0x80 && p[1] <= 5;
}

static xxbyte_status list_raw(pk_list *l, const uint8_t *data, size_t size)
{
    size_t start = 0, end = 0;
    unsigned number = 1;
    int r;
    l->data = data;
    l->size = size;
    for (;;) {
        r = list_pickle(l, start, &end, number);
        if (l->oom || !xx_buf_ok(l->out)) return XXBYTE_STATUS_OUT_OF_MEMORY;
        if (r < 0 && number == 1) return XXBYTE_STATUS_INVALID_INSTRUCTION;
        if (r != 1) break;
        if (end < size && next_is_pickle(data + end, size - end)) {
            start = end;
            ++number;
            xx_buf_append_char(l->out, '\n');
            continue;
        }
        if (end < size) xx_buf_appendf(l->out, "; %llu bytes after the pickle\n", (unsigned long long)(size - end));
        break;
    }
    return XXBYTE_STATUS_OK;
}

/* ------------------------------------------------------------------------ */
/* ZIP (PyTorch torch.save archives, TorchScript) */

static uint32_t rd16(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

static uint32_t rd32(const uint8_t *p)
{
    return rd16(p) | (rd16(p + 2) << 16);
}

static uint64_t rd64(const uint8_t *p)
{
    return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32);
}

static int find_eocd(const uint8_t *d, size_t n, size_t *at)
{
    size_t i, low;
    if (n < 22) return 0;
    low = n - 22 > 65535u ? n - 22 - 65535u : 0;
    for (i = n - 22 + 1; i-- > low;)
        if (rd32(d + i) == 0x06054B50u) {
            *at = i;
            return 1;
        }
    return 0;
}

static int ends_with(const uint8_t *name, size_t n, const char *suffix)
{
    size_t k = strlen(suffix);
    return n >= k && memcmp(name + n - k, suffix, k) == 0;
}

static void put_name(xx_buf_t *out, const uint8_t *p, size_t n)
{
    size_t i;
    for (i = 0; i < n; ++i) {
        if (p[i] >= 0x20 && p[i] < 0x7F && p[i] != '"' && p[i] != '\\') xx_buf_append_char(out, (char)p[i]);
        else xx_buf_appendf(out, "\\x%02X", (unsigned)p[i]);
    }
}

static xxbyte_status list_zip(pk_list *l, const uint8_t *d, size_t n, size_t eocd)
{
    uint64_t entries = rd16(d + eocd + 10), cd_size = rd32(d + eocd + 12), cd_off = rd32(d + eocd + 16), i;
    size_t at;
    unsigned listed = 0, others = 0, number = 1;
    if ((entries == 0xFFFF || cd_size == 0xFFFFFFFFu || cd_off == 0xFFFFFFFFu) && eocd >= 20 && rd32(d + eocd - 20) == 0x07064B50u) {
        uint64_t z = rd64(d + eocd - 20 + 8);
        if (z <= n && n - z >= 56 && rd32(d + z) == 0x06064B50u) {
            entries = rd64(d + z + 32);
            cd_size = rd64(d + z + 40);
            cd_off = rd64(d + z + 48);
        }
    }
    if (cd_off > n || cd_size > n - cd_off) return XXBYTE_STATUS_TRUNCATED;
    xx_buf_appendf(l->out, "; ZIP archive, %llu members\n", (unsigned long long)entries);
    at = (size_t)cd_off;
    for (i = 0; i < entries; ++i) {
        uint32_t flags, method, name_len, extra_len, comment_len;
        uint64_t csize, usize, loff;
        const uint8_t *name, *extra;
        if (at > n || n - at < 46 || rd32(d + at) != 0x02014B50u) {
            xx_buf_append_str(l->out, "; damaged central directory\n");
            break;
        }
        flags = rd16(d + at + 8);
        method = rd16(d + at + 10);
        csize = rd32(d + at + 20);
        usize = rd32(d + at + 24);
        name_len = rd16(d + at + 28);
        extra_len = rd16(d + at + 30);
        comment_len = rd16(d + at + 32);
        loff = rd32(d + at + 42);
        if (n - at - 46 < (size_t)name_len + extra_len + comment_len) {
            xx_buf_append_str(l->out, "; damaged central directory\n");
            break;
        }
        name = d + at + 46;
        extra = name + name_len;
        /* ZIP64 extended information */
        {
            size_t e = 0;
            while (e + 4 <= extra_len) {
                uint32_t id = rd16(extra + e), len = rd16(extra + e + 2);
                if (e + 4 + len > extra_len) break;
                if (id == 1) {
                    size_t f = e + 4, fe = e + 4 + len;
                    if (usize == 0xFFFFFFFFu && f + 8 <= fe) {
                        usize = rd64(extra + f);
                        f += 8;
                    }
                    if (csize == 0xFFFFFFFFu && f + 8 <= fe) {
                        csize = rd64(extra + f);
                        f += 8;
                    }
                    if (loff == 0xFFFFFFFFu && f + 8 <= fe) loff = rd64(extra + f);
                }
                e += 4 + len;
            }
        }
        at += 46u + name_len + extra_len + comment_len;
        if (!ends_with(name, name_len, ".pkl") && !ends_with(name, name_len, ".debug_pkl")) {
            ++others;
            continue;
        }
        if (listed++) xx_buf_append_char(l->out, '\n');
        xx_buf_append_str(l->out, "; member \"");
        put_name(l->out, name, name_len);
        xx_buf_appendf(l->out, "\", %llu bytes, %s\n", (unsigned long long)usize, method == 0 ? "stored" : method == 8 ? "deflated" : "other method");
        {
            const uint8_t *body;
            uint64_t data_at;
            if (loff > n || n - loff < 30 || rd32(d + loff) != 0x04034B50u) {
                xx_buf_append_str(l->out, "; damaged local header\n");
                continue;
            }
            data_at = loff + 30u + rd16(d + loff + 26) + rd16(d + loff + 28);
            if (flags & 1u) {
                xx_buf_append_str(l->out, "; encrypted, not listed\n");
                continue;
            }
            if (data_at > n || csize > n - data_at) {
                xx_buf_append_str(l->out, "; member runs past the end of the archive\n");
                continue;
            }
            body = d + data_at;
            if (method == 0) {
                size_t end = 0;
                l->data = body;
                l->size = (size_t)csize;
                list_pickle(l, 0, &end, number++);
                if (end < csize) xx_buf_appendf(l->out, "; %llu bytes after the pickle\n", (unsigned long long)(csize - end));
            } else if (method == 8) {
                uint8_t *buf;
                size_t got = 0, end = 0;
                xxbyte_status st;
                if (usize > ZIP_MEMBER_LIMIT) {
                    xx_buf_append_str(l->out, "; member too large to inflate\n");
                    continue;
                }
                buf = (uint8_t *)xx_mem_alloc(usize ? (size_t)usize : 1u);
                if (buf == NULL) return XXBYTE_STATUS_OUT_OF_MEMORY;
                st = xxbyte_inflate(body, (size_t)csize, 0, buf, (size_t)usize, &got, NULL);
                if (st != XXBYTE_STATUS_OK) {
                    xx_buf_appendf(l->out, "; inflate failed: %s\n", xxbyte_status_string(st));
                } else {
                    l->data = buf;
                    l->size = got;
                    list_pickle(l, 0, &end, number++);
                    if (end < got) xx_buf_appendf(l->out, "; %llu bytes after the pickle\n", (unsigned long long)(got - end));
                }
                xx_mem_free(buf);
            } else {
                xx_buf_appendf(l->out, "; compression method %u, not listed\n", (unsigned)method);
            }
            if (l->oom || !xx_buf_ok(l->out)) return XXBYTE_STATUS_OUT_OF_MEMORY;
        }
    }
    if (others) xx_buf_appendf(l->out, "; %u other members\n", others);
    return XXBYTE_STATUS_OK;
}

xxbyte_status xxbyte_pickle_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    pk_list l;
    xxbyte_status st;
    size_t eocd = 0;
    if (data == NULL && size != 0) return XXBYTE_STATUS_INVALID_ARGUMENT;
    if (size == 0) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    memset(&l, 0, sizeof(l));
    l.flags = listing_flags;
    l.mode = mode == XXBYTE_MODE_AUTO ? XXBYTE_PICKLE_MODE_DEFAULT : mode;
    l.out = out;
    xx_buf_init(&l.tags);
    l.imports = (int32_t *)xx_mem_alloc(MAX_IMPORTS * sizeof(int32_t));
    if (l.imports == NULL) return XXBYTE_STATUS_OUT_OF_MEMORY;
    if (size >= 4 && rd32(data) == 0x04034B50u && find_eocd(data, size, &eocd)) st = list_zip(&l, data, size, eocd);
    else st = list_raw(&l, data, size);
    xx_mem_free(l.stack);
    xx_mem_free(l.marks);
    xx_mem_free(l.memo);
    xx_mem_free(l.imports);
    xx_buf_free(&l.tags);
    if (st == XXBYTE_STATUS_OK && !xx_buf_ok(out)) st = XXBYTE_STATUS_OUT_OF_MEMORY;
    return st;
}

#endif
