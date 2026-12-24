/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * .elc file reader and listing: a reader for the printed Lisp objects of
 * compiled Emacs Lisp files (written from the documented read syntax), and
 * the listing of every byte-code function object in them.
 */
#include "xxbyte_internal.h"

#if XXBYTE_USE_ELC

#include "xxbyte_elc_internal.h"
#include "xxbyte/xxbyte_xxfc.h"

#include <xxfclib/memory/xx_memory.h>

#include <string.h>

#define ELC_MAX_DEPTH 400u
#define ELC_TEXT_LIMIT 160u
#define ELC_COMMENT_COLUMN 44u
/* nested character modifiers in one escape (\M-\C-\S-...) */
#define ELC_MAX_ESCAPE_DEPTH 32u

enum {
    N_INT = 1,
    N_FLOAT,
    N_SYMBOL,
    N_STRING,
    N_CHAR,
    N_LIST,
    N_VECTOR,
    N_BYTECODE,
    N_RECORD,
    N_BOOLVEC,
    N_DOLLAR,
    N_REF,
    N_QUOTE,
    N_PSTRING
};

typedef struct enode {
    uint8_t type;
    uint8_t dotted; /* N_LIST: the last child is the cdr */
    uint8_t big;    /* N_INT: the value does not fit */
    uint32_t start, end;
    int64_t ival;   /* N_INT value; N_REF: target node */
    uint32_t child; /* first child + 1 */
    uint32_t last;  /* last child + 1 */
    uint32_t next;  /* next sibling + 1 */
    uint32_t count;
    uint32_t soff, slen; /* N_STRING bytes */
} enode;

typedef struct elabel {
    int64_t label;
    uint32_t node;
} elabel;

typedef struct eroot {
    uint32_t node;
    uint8_t lazy;
} eroot;

typedef struct ereader {
    const uint8_t *d;
    size_t n, pos;
    enode *nodes;
    uint32_t count, cap;
    uint8_t *bytes;
    size_t blen, bcap;
    elabel *labels;
    uint32_t nlabels, labcap;
    eroot *roots;
    uint32_t nroots, rootcap;
    unsigned depth;
    unsigned escape_depth;
    int oom;
    int truncated;
    int bad;
    size_t bad_at;
} ereader;

static int grow(void **p, uint32_t *cap, uint32_t need, size_t elem)
{
    uint32_t c;
    void *q;
    if (need <= *cap) return 1;
    c = *cap ? *cap : 64u;
    while (c < need) {
        if (c > 0x3FFFFFFFu) return 0;
        c *= 2u;
    }
    q = xx_mem_realloc(*p, (size_t)c * elem);
    if (!q) return 0;
    *p = q;
    *cap = c;
    return 1;
}

static uint32_t new_node(ereader *r, uint8_t type, size_t start)
{
    enode *e;
    if (r->oom) return 0;
    if (r->count >= 0x7FFFFFF0u || !grow((void **)&r->nodes, &r->cap, r->count + 1u, sizeof(enode))) {
        r->oom = 1;
        return 0;
    }
    e = &r->nodes[r->count];
    memset(e, 0, sizeof(*e));
    e->type = type;
    e->start = (uint32_t)start;
    e->end = (uint32_t)start;
    return ++r->count;
}

#define NODE(r, i) (&(r)->nodes[(i) - 1u])

static void add_child(ereader *r, uint32_t parent, uint32_t kid)
{
    enode *p = NODE(r, parent);
    if (p->last) NODE(r, p->last)->next = kid;
    else p->child = kid;
    p->last = kid;
    p->count++;
}

static void put_byte(ereader *r, uint8_t b)
{
    if (r->oom) return;
    if (r->blen + 1 > r->bcap) {
        size_t c = r->bcap ? r->bcap * 2 : 256;
        uint8_t *q = (uint8_t *)xx_mem_realloc(r->bytes, c);
        if (!q) {
            r->oom = 1;
            return;
        }
        r->bytes = q;
        r->bcap = c;
    }
    r->bytes[r->blen++] = b;
}

static void put_utf8(ereader *r, uint32_t c)
{
    if (c < 0x80u) put_byte(r, (uint8_t)c);
    else if (c < 0x800u) {
        put_byte(r, (uint8_t)(0xC0u | (c >> 6)));
        put_byte(r, (uint8_t)(0x80u | (c & 0x3Fu)));
    } else if (c < 0x10000u) {
        put_byte(r, (uint8_t)(0xE0u | (c >> 12)));
        put_byte(r, (uint8_t)(0x80u | ((c >> 6) & 0x3Fu)));
        put_byte(r, (uint8_t)(0x80u | (c & 0x3Fu)));
    } else {
        put_byte(r, (uint8_t)(0xF0u | ((c >> 18) & 0x07u)));
        put_byte(r, (uint8_t)(0x80u | ((c >> 12) & 0x3Fu)));
        put_byte(r, (uint8_t)(0x80u | ((c >> 6) & 0x3Fu)));
        put_byte(r, (uint8_t)(0x80u | (c & 0x3Fu)));
    }
}

static int peek(const ereader *r)
{
    return r->pos < r->n ? r->d[r->pos] : -1;
}

static int peek_at(const ereader *r, size_t k)
{
    return r->pos + k < r->n ? r->d[r->pos + k] : -1;
}

static void fail(ereader *r)
{
    if (!r->bad) {
        r->bad = 1;
        r->bad_at = r->pos;
    }
}

static int is_delim(int c)
{
    return c < 0 || c <= ' ' || c == '(' || c == ')' || c == '[' || c == ']' || c == '"' || c == '\'' || c == ';' || c == '`' || c == ',';
}

static uint32_t parse_object(ereader *r);

static void add_root(ereader *r, uint32_t node, int lazy)
{
    if (!grow((void **)&r->roots, &r->rootcap, r->nroots + 1u, sizeof(eroot))) {
        r->oom = 1;
        return;
    }
    r->roots[r->nroots].node = node;
    r->roots[r->nroots].lazy = (uint8_t)lazy;
    r->nroots++;
}

/* "#@N": skip N bytes after the digits (the separator is the first one);
 * "#@00" skips to the end. A block holding "#[" is a lazily loaded
 * function: read it too. */
static void skip_dynamic_block(ereader *r)
{
    uint64_t count = 0;
    unsigned digits = 0;
    size_t start;
    r->pos += 2;
    while (r->pos < r->n && r->d[r->pos] >= '0' && r->d[r->pos] <= '9') {
        count = count * 10u + (uint64_t)(r->d[r->pos] - '0');
        ++digits;
        ++r->pos;
        if (digits == 2 && count == 0) {
            r->pos = r->n;
            return;
        }
        if (count > (uint64_t)r->n) count = (uint64_t)r->n + 1u;
    }
    if (count == 0) return;
    start = r->pos;
    if (count > r->n - start) {
        r->truncated = 1;
        r->pos = r->n;
        return;
    }
    if (count > 3 && r->d[start + 1] == '#' && r->d[start + 2] == '[' && r->depth == 0) {
        size_t saved_n = r->n;
        uint32_t saved_labels = r->nlabels, node;
        int saved_bad = r->bad, saved_truncated = r->truncated;
        r->n = start + (size_t)count;
        r->pos = start + 1;
        r->nlabels = 0;
        node = parse_object(r);
        r->n = saved_n;
        r->nlabels = saved_labels;
        if (node) add_root(r, node, 1);
        r->bad = saved_bad;
        r->truncated = saved_truncated;
    }
    r->pos = start + (size_t)count;
}

static void skip_ws(ereader *r)
{
    while (r->pos < r->n) {
        int c = r->d[r->pos];
        if (c <= ' ' || c == 0x7F) {
            ++r->pos;
        } else if (c == ';') {
            while (r->pos < r->n && r->d[r->pos] != '\n') ++r->pos;
        } else if (c == '#' && peek_at(r, 1) == '@') {
            skip_dynamic_block(r);
        } else if (c == '#' && peek_at(r, 1) == '!') {
            while (r->pos < r->n && r->d[r->pos] != '\n') ++r->pos;
        } else {
            break;
        }
    }
}

static int hexdigit(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/*
 * One escape after a backslash (r->pos is past the backslash). Stores the
 * character in *c; *raw is set for a byte value (octal, \x below 256, meta),
 * which goes into the string as one byte. Returns 0 for an ignored escape
 * (backslash-newline, backslash-space in strings), 1 for a character, -1 on
 * error.
 */
static int read_escape(ereader *r, int in_string, uint32_t *c, int *raw);

/* The escape after a modifier prefix, with a nesting limit. */
static int read_nested_escape(ereader *r, int in_string, uint32_t *c, int *raw)
{
    int k;
    if (r->escape_depth >= ELC_MAX_ESCAPE_DEPTH) return -1;
    ++r->escape_depth;
    k = read_escape(r, in_string, c, raw);
    --r->escape_depth;
    return k;
}

static int read_escape(ereader *r, int in_string, uint32_t *c, int *raw)
{
    int ch = peek(r);
    *raw = 0;
    if (ch < 0) {
        r->truncated = 1;
        return -1;
    }
    ++r->pos;
    switch (ch) {
        case '\n': return in_string ? 0 : (*c = '\n', 1);
        case ' ': return in_string ? 0 : (*c = ' ', 1);
        case 'a': *c = 7; return 1;
        case 'b': *c = 8; return 1;
        case 'd': *c = 127; return 1;
        case 'e': *c = 27; return 1;
        case 'f': *c = 12; return 1;
        case 'n': *c = 10; return 1;
        case 'r': *c = 13; return 1;
        case 't': *c = 9; return 1;
        case 'v': *c = 11; return 1;
        case 's':
            if (!in_string && peek(r) == '-') {
                ++r->pos;
                goto modifier;
            }
            *c = ' ';
            return 1;
        case 'M':
            if (peek(r) == '-') {
                int k;
                ++r->pos;
                if (peek(r) == '\\') {
                    ++r->pos;
                    k = read_nested_escape(r, in_string, c, raw);
                    if (k <= 0) return -1;
                } else if (peek(r) >= 0) {
                    *c = r->d[r->pos++];
                } else {
                    r->truncated = 1;
                    return -1;
                }
                *c |= 0x80u;
                *raw = *c < 0x100u;
                return 1;
            }
            *c = 'M';
            return 1;
        case 'S':
        case 'H':
        case 'A':
            if (peek(r) == '-') {
                ++r->pos;
                goto modifier;
            }
            *c = (uint32_t)ch;
            return 1;
        case 'C':
            if (peek(r) != '-') {
                *c = 'C';
                return 1;
            }
            ++r->pos;
            /* fall through */
        case '^': {
            int k;
            if (peek(r) == '\\') {
                ++r->pos;
                k = read_nested_escape(r, in_string, c, raw);
                if (k <= 0) return -1;
            } else if (peek(r) >= 0) {
                *c = r->d[r->pos++];
            } else {
                r->truncated = 1;
                return -1;
            }
            if (*c == '?') *c = 127;
            else if ((*c >= '@' && *c <= '_') || (*c >= 'a' && *c <= 'z')) *c &= 0x1Fu;
            return 1;
        }
        case 'x': {
            uint32_t v = 0;
            int digits = 0, h;
            while ((h = hexdigit(peek(r))) >= 0) {
                if (v < 0x1000000u) v = v * 16u + (uint32_t)h;
                ++digits;
                ++r->pos;
            }
            *c = v;
            *raw = v < 0x100u;
            return digits ? 1 : -1;
        }
        case 'u':
        case 'U': {
            int need = ch == 'u' ? 4 : 8, i, h;
            uint32_t v = 0;
            for (i = 0; i < need; ++i) {
                h = hexdigit(peek(r));
                if (h < 0) return -1;
                v = v * 16u + (uint32_t)h;
                ++r->pos;
            }
            if (v > 0x10FFFFu) return -1;
            *c = v;
            return 1;
        }
        case 'N':
            if (peek(r) == '{') {
                /* only \N{U+XXXX}; a character name reads as '?' */
                size_t close = r->pos;
                while (close < r->n && r->d[close] != '}') ++close;
                if (close >= r->n) return -1;
                *c = '?';
                if (close - r->pos > 3 && r->d[r->pos + 1] == 'U' && r->d[r->pos + 2] == '+') {
                    size_t k;
                    uint32_t v = 0;
                    for (k = r->pos + 3; k < close; ++k) {
                        int h = hexdigit(r->d[k]);
                        if (h < 0 || v > 0x10FFFFu) break;
                        v = v * 16u + (uint32_t)h;
                    }
                    if (k == close && v <= 0x10FFFFu) *c = v;
                }
                r->pos = close + 1;
                return 1;
            }
            *c = 'N';
            return 1;
        default:
            if (ch >= '0' && ch <= '7') {
                uint32_t v = (uint32_t)(ch - '0');
                int i;
                for (i = 0; i < 2 && peek(r) >= '0' && peek(r) <= '7'; ++i) v = v * 8u + (uint32_t)(r->d[r->pos++] - '0');
                *c = v;
                *raw = 1;
                return 1;
            }
            *c = (uint32_t)ch;
            return 1;
    }
modifier: {
    /* \S- \H- \A- \s- (character modifiers): read the base character */
    int k;
    if (peek(r) == '\\') {
        ++r->pos;
        k = read_nested_escape(r, in_string, c, raw);
        return k <= 0 ? -1 : 1;
    }
    if (peek(r) < 0) {
        r->truncated = 1;
        return -1;
    }
    *c = r->d[r->pos++];
    return 1;
}
}

static uint32_t parse_string(ereader *r)
{
    uint32_t node = new_node(r, N_STRING, r->pos);
    enode *e;
    size_t soff = r->blen;
    if (!node) return 0;
    ++r->pos; /* the quote */
    for (;;) {
        int ch = peek(r);
        if (ch < 0) {
            r->truncated = 1;
            fail(r);
            return 0;
        }
        ++r->pos;
        if (ch == '"') break;
        if (ch == '\\') {
            uint32_t c;
            int raw, k = read_escape(r, 1, &c, &raw);
            if (k < 0) {
                fail(r);
                return 0;
            }
            if (k == 0) continue;
            if (raw) put_byte(r, (uint8_t)c);
            else put_utf8(r, c);
        } else {
            put_byte(r, (uint8_t)ch);
        }
    }
    e = NODE(r, node);
    e->soff = (uint32_t)soff;
    e->slen = (uint32_t)(r->blen - soff);
    e->end = (uint32_t)r->pos;
    return node;
}

/* Integer or float syntax for a symbol-like token; 1 int, 2 float, 0 symbol. */
static int classify_number(const uint8_t *s, size_t n, int64_t *value, int *big)
{
    size_t i = 0, digits = 0, frac = 0;
    int neg = 0, dot = 0, expo = 0;
    uint64_t v = 0;
    *big = 0;
    if (n == 0) return 0;
    if (s[0] == '+' || s[0] == '-') {
        neg = s[0] == '-';
        ++i;
    }
    for (; i < n && s[i] >= '0' && s[i] <= '9'; ++i, ++digits) {
        if (v > (UINT64_MAX - 9u) / 10u) *big = 1;
        else v = v * 10u + (uint64_t)(s[i] - '0');
    }
    if (i == n && digits) goto integer;
    if (i + 1 == n && s[i] == '.' && digits) goto integer;
    if (i < n && s[i] == '.') {
        dot = 1;
        for (++i; i < n && s[i] >= '0' && s[i] <= '9'; ++i) ++frac;
    }
    if (i < n && (s[i] == 'e' || s[i] == 'E') && (digits || frac)) {
        size_t e = i + 1, ed = 0;
        if (e < n && (s[e] == '+' || s[e] == '-')) ++e;
        if (n - e == 3 && (memcmp(s + e, "INF", 3) == 0 || memcmp(s + e, "NaN", 3) == 0)) return 2;
        for (; e < n && s[e] >= '0' && s[e] <= '9'; ++e) ++ed;
        if (e == n && ed) expo = 1;
        else return 0;
        i = n;
    }
    if (i == n && (digits || frac) && (dot || expo)) return 2;
    return 0;
integer:
    if (v > (uint64_t)INT64_MAX) *big = 1;
    *value = *big ? 0 : (neg ? -(int64_t)v : (int64_t)v);
    return 1;
}

/* A symbol or number token starting at r->pos. */
static uint32_t parse_atom(ereader *r)
{
    size_t start = r->pos;
    uint32_t node;
    int has_escape = 0, kind, big;
    int64_t v = 0;
    while (r->pos < r->n) {
        int c = r->d[r->pos];
        if (c == '\\') {
            has_escape = 1;
            r->pos += r->pos + 1 < r->n ? 2 : 1;
            continue;
        }
        if (is_delim(c)) break;
        ++r->pos;
    }
    kind = has_escape ? 0 : classify_number(r->d + start, r->pos - start, &v, &big);
    node = new_node(r, kind == 1 ? N_INT : kind == 2 ? N_FLOAT : N_SYMBOL, start);
    if (!node) return 0;
    NODE(r, node)->end = (uint32_t)r->pos;
    NODE(r, node)->ival = v;
    NODE(r, node)->big = (uint8_t)(kind == 1 && big);
    return node;
}

/* #b, #o, #x, #NrDIGITS */
static uint32_t parse_radix(ereader *r, size_t start, unsigned radix)
{
    uint32_t node;
    uint64_t v = 0;
    int neg = 0, big = 0, digits = 0;
    if (peek(r) == '-' || peek(r) == '+') {
        neg = peek(r) == '-';
        ++r->pos;
    }
    while (r->pos < r->n && !is_delim(r->d[r->pos])) {
        int c = r->d[r->pos], dv = hexdigit(c);
        if (c >= 'g' && c <= 'z') dv = c - 'a' + 10;
        if (c >= 'G' && c <= 'Z') dv = c - 'A' + 10;
        if (dv < 0 || (unsigned)dv >= radix) {
            fail(r);
            return 0;
        }
        if (v > (UINT64_MAX - (unsigned)dv) / radix) big = 1;
        else v = v * radix + (unsigned)dv;
        ++digits;
        ++r->pos;
    }
    if (!digits) {
        fail(r);
        return 0;
    }
    node = new_node(r, N_INT, start);
    if (!node) return 0;
    if (v > (uint64_t)INT64_MAX) big = 1;
    NODE(r, node)->end = (uint32_t)r->pos;
    NODE(r, node)->big = (uint8_t)big;
    NODE(r, node)->ival = big ? 0 : (neg ? -(int64_t)v : (int64_t)v);
    return node;
}

/* Elements up to the closing character. */
static uint32_t parse_seq(ereader *r, uint8_t type, size_t start, int close)
{
    uint32_t node = new_node(r, type, start);
    if (!node) return 0;
    for (;;) {
        uint32_t kid;
        skip_ws(r);
        if (r->pos >= r->n) {
            r->truncated = 1;
            fail(r);
            return 0;
        }
        if (r->d[r->pos] == close) {
            ++r->pos;
            break;
        }
        if (r->d[r->pos] == ')' || r->d[r->pos] == ']') {
            fail(r);
            return 0;
        }
        if (close == ')' && r->d[r->pos] == '.' && is_delim(peek_at(r, 1)) && NODE(r, node)->count > 0) {
            ++r->pos;
            kid = parse_object(r);
            if (!kid) return 0;
            add_child(r, node, kid);
            NODE(r, node)->dotted = 1;
            skip_ws(r);
            if (peek(r) != ')') {
                if (peek(r) < 0) r->truncated = 1;
                fail(r);
                return 0;
            }
            ++r->pos;
            break;
        }
        kid = parse_object(r);
        if (!kid) return 0;
        add_child(r, node, kid);
    }
    NODE(r, node)->end = (uint32_t)r->pos;
    return node;
}

static uint32_t wrap(ereader *r, uint8_t type, size_t start, size_t skip)
{
    uint32_t node = new_node(r, type, start), kid;
    if (!node) return 0;
    r->pos += skip;
    kid = parse_object(r);
    if (!kid) return 0;
    add_child(r, node, kid);
    NODE(r, node)->end = (uint32_t)r->pos;
    return node;
}

static uint32_t parse_char(ereader *r)
{
    size_t start = r->pos;
    uint32_t node, c = 0;
    int raw;
    ++r->pos;
    if (peek(r) < 0) {
        r->truncated = 1;
        fail(r);
        return 0;
    }
    if (peek(r) == '\\') {
        ++r->pos;
        if (read_escape(r, 0, &c, &raw) < 0) {
            fail(r);
            return 0;
        }
    } else {
        c = r->d[r->pos++];
        while (c >= 0xC0u && r->pos < r->n && (r->d[r->pos] & 0xC0u) == 0x80u) ++r->pos;
    }
    node = new_node(r, N_CHAR, start);
    if (!node) return 0;
    NODE(r, node)->end = (uint32_t)r->pos;
    NODE(r, node)->ival = (int64_t)c;
    return node;
}

static uint32_t parse_hash(ereader *r)
{
    size_t start = r->pos;
    int c = peek_at(r, 1);
    if (c < 0) {
        r->truncated = 1;
        fail(r);
        return 0;
    }
    switch (c) {
        case '[': r->pos += 2; return parse_seq(r, N_BYTECODE, start, ']');
        case '(': {
            r->pos += 2;
            return parse_seq(r, N_PSTRING, start, ')');
        }
        case 's':
            if (peek_at(r, 2) == '(') {
                r->pos += 3;
                return parse_seq(r, N_RECORD, start, ')');
            }
            break;
        case '^': {
            r->pos += 2;
            if (peek(r) == '^') ++r->pos;
            if (peek(r) != '[') {
                fail(r);
                return 0;
            }
            ++r->pos;
            return parse_seq(r, N_VECTOR, start, ']');
        }
        case '&': {
            uint32_t node, kid;
            r->pos += 2;
            while (peek(r) >= '0' && peek(r) <= '9') ++r->pos;
            if (peek(r) != '"') {
                fail(r);
                return 0;
            }
            node = new_node(r, N_BOOLVEC, start);
            if (!node) return 0;
            kid = parse_string(r);
            if (!kid) return 0;
            add_child(r, node, kid);
            NODE(r, node)->end = (uint32_t)r->pos;
            return node;
        }
        case '$': {
            uint32_t node = new_node(r, N_DOLLAR, start);
            if (!node) return 0;
            r->pos += 2;
            NODE(r, node)->end = (uint32_t)r->pos;
            return node;
        }
        case '#': {
            uint32_t node = new_node(r, N_SYMBOL, start);
            if (!node) return 0;
            r->pos += 2;
            NODE(r, node)->end = (uint32_t)r->pos;
            return node;
        }
        case ':':
        case '_': {
            uint32_t node;
            r->pos += 2;
            if (is_delim(peek(r))) {
                node = new_node(r, N_SYMBOL, start);
                if (!node) return 0;
                NODE(r, node)->end = (uint32_t)r->pos;
                return node;
            }
            node = parse_atom(r);
            if (!node) return 0;
            NODE(r, node)->type = N_SYMBOL;
            NODE(r, node)->start = (uint32_t)start;
            return node;
        }
        case '\'': return wrap(r, N_QUOTE, start, 2);
        case 'b':
        case 'B': r->pos += 2; return parse_radix(r, start, 2);
        case 'o':
        case 'O': r->pos += 2; return parse_radix(r, start, 8);
        case 'x':
        case 'X': r->pos += 2; return parse_radix(r, start, 16);
        default: break;
    }
    if (c >= '0' && c <= '9') {
        int64_t n = 0;
        size_t p = r->pos + 1;
        while (p < r->n && r->d[p] >= '0' && r->d[p] <= '9') {
            if (n < 100000000) n = n * 10 + (r->d[p] - '0');
            ++p;
        }
        if (p >= r->n) {
            r->truncated = 1;
            fail(r);
            return 0;
        }
        if (r->d[p] == '=') {
            uint32_t node, i;
            r->pos = p + 1;
            node = parse_object(r);
            if (!node) return 0;
            for (i = 0; i < r->nlabels; ++i)
                if (r->labels[i].label == n) break;
            if (i == r->nlabels) {
                if (!grow((void **)&r->labels, &r->labcap, r->nlabels + 1u, sizeof(elabel))) {
                    r->oom = 1;
                    return 0;
                }
                r->nlabels++;
            }
            r->labels[i].label = n;
            r->labels[i].node = node;
            return node;
        }
        if (r->d[p] == '#') {
            uint32_t node = new_node(r, N_REF, start), i;
            if (!node) return 0;
            r->pos = p + 1;
            NODE(r, node)->end = (uint32_t)r->pos;
            NODE(r, node)->ival = 0;
            for (i = 0; i < r->nlabels; ++i)
                if (r->labels[i].label == n) NODE(r, node)->ival = r->labels[i].node;
            return node;
        }
        if (r->d[p] == 'r' || r->d[p] == 'R') {
            if (n < 2 || n > 36) {
                fail(r);
                return 0;
            }
            r->pos = p + 1;
            return parse_radix(r, start, (unsigned)n);
        }
    }
    fail(r);
    return 0;
}

static uint32_t parse_object(ereader *r)
{
    uint32_t node = 0;
    int c;
    if (r->depth >= ELC_MAX_DEPTH) {
        fail(r);
        return 0;
    }
    ++r->depth;
    skip_ws(r);
    c = peek(r);
    if (c < 0) {
        r->truncated = 1;
        fail(r);
    } else if (c == '(') {
        ++r->pos;
        node = parse_seq(r, N_LIST, r->pos - 1, ')');
    } else if (c == '[') {
        ++r->pos;
        node = parse_seq(r, N_VECTOR, r->pos - 1, ']');
    } else if (c == '"') {
        node = parse_string(r);
    } else if (c == '?') {
        node = parse_char(r);
    } else if (c == '\'' || c == '`') {
        node = wrap(r, N_QUOTE, r->pos, 1);
    } else if (c == ',') {
        node = wrap(r, N_QUOTE, r->pos, peek_at(r, 1) == '@' ? 2 : 1);
    } else if (c == '#') {
        node = parse_hash(r);
    } else if (c == ')' || c == ']') {
        fail(r);
    } else {
        node = parse_atom(r);
    }
    --r->depth;
    return r->bad ? 0 : node;
}

/* ---- listing ---- */

typedef struct efunc {
    uint32_t node;
    uint32_t parent;    /* function number of the owner (1-based), 0 at top level */
    uint32_t constant;  /* constant index in the owner */
    uint32_t root;      /* root index */
    uint8_t old_style;  /* (byte-code CODE CONSTANTS DEPTH) */
} efunc;

typedef struct elister {
    ereader *r;
    efunc *funcs;
    uint32_t nfuncs, fcap;
    uint32_t mode;
    uint32_t flags;
    xx_buf_t *out;
    int invalid;
} elister;

static uint32_t resolve(const ereader *r, uint32_t node)
{
    unsigned guard = 0;
    while (node && NODE(r, node)->type == N_REF && guard++ < 64) node = (uint32_t)NODE(r, node)->ival;
    return node && NODE(r, node)->type == N_REF ? 0 : node;
}

static uint32_t nth_child(const ereader *r, uint32_t node, uint32_t index)
{
    uint32_t k;
    if (!node) return 0;
    k = NODE(r, node)->child;
    while (k && index--) k = NODE(r, k)->next;
    return k;
}

static int sym_is(const ereader *r, uint32_t node, const char *name)
{
    size_t n = strlen(name);
    const enode *e;
    if (!node) return 0;
    e = NODE(r, node);
    return e->type == N_SYMBOL && e->end - e->start == n && memcmp(r->d + e->start, name, n) == 0;
}

static void collect(elister *l, uint32_t node, uint32_t parent, uint32_t constant, uint32_t root, unsigned depth)
{
    ereader *r = l->r;
    const enode *e;
    uint32_t k, idx;
    int old_style = 0;
    if (!node || depth > ELC_MAX_DEPTH + 8u || r->oom) return;
    e = NODE(r, node);
    if (e->type == N_LIST && sym_is(r, e->child, "byte-code")) {
        uint32_t code = resolve(r, nth_child(r, node, 1));
        old_style = code && NODE(r, code)->type == N_STRING;
    }
    if (e->type == N_BYTECODE || old_style) {
        uint32_t self, vec;
        if (!grow((void **)&l->funcs, &l->fcap, l->nfuncs + 1u, sizeof(efunc))) {
            r->oom = 1;
            return;
        }
        l->funcs[l->nfuncs].node = node;
        l->funcs[l->nfuncs].parent = parent;
        l->funcs[l->nfuncs].constant = constant;
        l->funcs[l->nfuncs].root = root;
        l->funcs[l->nfuncs].old_style = (uint8_t)old_style;
        self = ++l->nfuncs;
        vec = nth_child(r, node, old_style ? 2u : 2u);
        for (k = NODE(r, node)->child, idx = 0; k; k = NODE(r, k)->next, ++idx) {
            if (k == vec && NODE(r, k)->type == N_VECTOR) {
                uint32_t c, ci = 0;
                for (c = NODE(r, k)->child; c; c = NODE(r, c)->next, ++ci) collect(l, c, self, ci, root, depth + 1);
            } else if (idx != 1) {
                collect(l, k, self, UINT32_MAX, root, depth + 1);
            }
        }
        return;
    }
    for (k = e->child; k; k = NODE(r, k)->next) collect(l, k, parent, constant, root, depth + 1);
}

/* The source text of a node on one line, escaped and shortened. */
static void put_text_span(xx_buf_t *out, const uint8_t *d, size_t start, size_t end, size_t limit)
{
    size_t i, shown = 0;
    int space = 0;
    for (i = start; i < end; ++i) {
        uint8_t c = d[i];
        if (shown >= limit) {
            xx_buf_append_str(out, "...");
            return;
        }
        if (c == '\n' || c == '\t' || c == '\r') {
            if (!space) {
                xx_buf_append_char(out, ' ');
                ++shown;
            }
            space = 1;
            continue;
        }
        space = 0;
        if (c < 0x20u || c == 0x7Fu) {
            xx_buf_appendf(out, "^%c", c == 0x7Fu ? '?' : (char)(c + 0x40u));
            shown += 2;
        } else {
            xx_buf_append_char(out, (char)c);
            if ((c & 0xC0u) != 0x80u) ++shown;
        }
    }
}

static uint32_t func_of_node(const elister *l, uint32_t node)
{
    uint32_t i;
    for (i = 0; i < l->nfuncs; ++i)
        if (l->funcs[i].node == node) return i + 1;
    return 0;
}

static void put_node(const elister *l, uint32_t node, size_t limit)
{
    const ereader *r = l->r;
    uint32_t target = resolve(r, node), f;
    if (!node) {
        xx_buf_append_str(l->out, "?");
        return;
    }
    if (target && NODE(r, target)->type == N_BYTECODE && (f = func_of_node(l, target)) != 0) {
        if (target != node) put_text_span(l->out, r->d, NODE(r, node)->start, NODE(r, node)->end, limit);
        else xx_buf_append_str(l->out, "#[...]");
        xx_buf_appendf(l->out, " (function %u)", (unsigned)f);
        return;
    }
    put_text_span(l->out, r->d, NODE(r, node)->start, NODE(r, node)->end, limit);
    if (target && target != node) {
        xx_buf_append_str(l->out, " = ");
        put_text_span(l->out, r->d, NODE(r, target)->start, NODE(r, target)->end, limit);
    }
}

static void put_prefix(elister *l, uint64_t address, const uint8_t *bytes, size_t size, size_t *column)
{
    size_t i, shown = size < 8 ? size : 8, width = 0;
    size_t before = l->out->size;
    if ((l->flags & XXBYTE_LISTING_NO_ADDRESS) == 0) xx_buf_appendf(l->out, "%08llX  ", (unsigned long long)address);
    if ((l->flags & XXBYTE_LISTING_NO_BYTES) == 0) {
        for (i = 0; i < shown; ++i) {
            if (i + 1 == 8 && size > 8) {
                xx_buf_append_str(l->out, "..");
                width += 2;
                break;
            }
            xx_buf_appendf(l->out, i == 0 ? "%02X" : " %02X", bytes[i]);
            width += i == 0 ? 2 : 3;
        }
        while (width < 25) {
            xx_buf_append_char(l->out, ' ');
            ++width;
        }
    }
    *column = l->out->size - before;
}

static void pad_to(xx_buf_t *out, size_t line_start, size_t column)
{
    size_t n = out->size - line_start;
    if (n < column) {
        while (n++ < column) xx_buf_append_char(out, ' ');
    } else {
        xx_buf_append_char(out, ' ');
    }
}

/* A switch jump table: a hash table record; its data pairs. */
static void put_jump_table(elister *l, uint32_t table)
{
    ereader *r = l->r;
    uint32_t k, data = 0;
    table = resolve(r, table);
    if (!table || NODE(r, table)->type != N_RECORD || !sym_is(r, NODE(r, table)->child, "hash-table")) {
        xx_buf_append_str(l->out, "    ;   (the jump table is not a hash table constant)\n");
        return;
    }
    for (k = NODE(r, NODE(r, table)->child)->next; k; k = NODE(r, k)->next) {
        if (sym_is(r, k, "data")) {
            data = resolve(r, NODE(r, k)->next);
            break;
        }
        k = NODE(r, k)->next;
        if (!k) break;
    }
    if (!data || NODE(r, data)->type != N_LIST) {
        xx_buf_append_str(l->out, "    ;   (empty jump table)\n");
        return;
    }
    for (k = NODE(r, data)->child; k; k = NODE(r, k)->next) {
        uint32_t v = NODE(r, k)->next, tv;
        xx_buf_append_str(l->out, "    ;   ");
        put_node(l, k, 60);
        xx_buf_append_str(l->out, " -> ");
        tv = resolve(r, v);
        if (tv && NODE(r, tv)->type == N_INT) xx_buf_appendf(l->out, "%lld", (long long)NODE(r, tv)->ival);
        else put_node(l, v, 60);
        xx_buf_append_char(l->out, '\n');
        if (!v) break;
        k = v;
    }
}

static void list_code(elister *l, const uint8_t *code, size_t size, uint32_t *consts, uint32_t nconsts)
{
    size_t at = 0;
    uint32_t format_flags = (l->flags & XXBYTE_LISTING_UPPERCASE) ? XXBYTE_FORMAT_UPPERCASE : 0;
    int64_t last_constant = -1;
    while (at < size) {
        xxbyte_instruction insn;
        size_t line = l->out->size, column;
        xxbyte_status st;
        memset(&insn, 0, sizeof(insn));
        insn.family = XXBYTE_FAMILY_ELC;
        insn.mode = l->mode;
        insn.address = at;
        insn.code = code + at;
        st = xxbyte_elc_decode_one(l->mode, code + at, size - at, at, &insn);
        if (st != XXBYTE_STATUS_OK) {
            put_prefix(l, at, code + at, 1, &column);
            xx_buf_appendf(l->out, "db 0x%02X\n", code[at]);
            l->invalid = 1;
            last_constant = -1;
            ++at;
            continue;
        }
        put_prefix(l, at, code + at, insn.size, &column);
        xxbyte_format_to_buf(&insn, format_flags, NULL, NULL, l->out);
        if (insn.operand_count && insn.operands[0].type == XXBYTE_OPERAND_INDEX) {
            uint64_t index = (uint64_t)insn.operands[0].value;
            pad_to(l->out, line, column + 24u);
            xx_buf_append_str(l->out, "; ");
            if (index < nconsts) put_node(l, consts[index], 60);
            else xx_buf_append_str(l->out, "(index past the constants vector)");
        }
        xx_buf_append_char(l->out, '\n');
        if ((insn.group & XXBYTE_GROUP_SWITCH) && last_constant >= 0 && (uint64_t)last_constant < nconsts) put_jump_table(l, consts[last_constant]);
        last_constant = (insn.operand_count && insn.operands[0].kind == XXBYTE_INDEX_CONSTANT && insn.operands[0].type == XXBYTE_OPERAND_INDEX)
                            ? insn.operands[0].value
                            : -1;
        at += insn.size;
    }
}

/* Doc text at a (#$ . POS) position: up to ^_, with ^A escapes undone. */
static void put_doc_at(elister *l, int64_t pos)
{
    const ereader *r = l->r;
    size_t i, shown = 0;
    if (pos < 0) pos = -pos;
    if ((uint64_t)pos >= r->n) {
        xx_buf_append_str(l->out, " (position past the end of the file)");
        return;
    }
    xx_buf_append_str(l->out, " \"");
    for (i = (size_t)pos; i < r->n && r->d[i] != 0x1Fu; ++i) {
        uint8_t c = r->d[i];
        if (shown >= ELC_TEXT_LIMIT) {
            xx_buf_append_str(l->out, "...");
            break;
        }
        if (c == 1 && i + 1 < r->n) {
            uint8_t e = r->d[++i];
            c = e == '0' ? 0 : e == '_' ? 0x1F : 1;
        }
        if (c == '\n') xx_buf_append_str(l->out, "\\n");
        else if (c == '"' || c == '\\') {
            xx_buf_append_char(l->out, '\\');
            xx_buf_append_char(l->out, (char)c);
        } else if (c < 0x20u || c == 0x7Fu) xx_buf_appendf(l->out, "\\%o", c);
        else xx_buf_append_char(l->out, (char)c);
        if ((c & 0xC0u) != 0x80u) ++shown;
    }
    xx_buf_append_char(l->out, '"');
}

static void put_owner(elister *l, const efunc *f)
{
    ereader *r = l->r;
    uint32_t root = r->roots[f->root].node;
    const enode *e = NODE(r, root);
    if (f->parent) {
        if (f->constant != UINT32_MAX) xx_buf_appendf(l->out, "constant %u of function %u", (unsigned)f->constant, (unsigned)f->parent);
        else xx_buf_appendf(l->out, "inside function %u", (unsigned)f->parent);
        return;
    }
    if (r->roots[f->root].lazy) {
        xx_buf_append_str(l->out, "lazily loaded (#@ block)");
        return;
    }
    if (root == f->node) {
        xx_buf_append_str(l->out, f->old_style ? "top-level (byte-code ...) form" : "top-level object");
        return;
    }
    if (e->type == N_LIST && e->child && NODE(r, e->child)->type == N_SYMBOL) {
        uint32_t second = NODE(r, e->child)->next;
        xx_buf_append_char(l->out, '(');
        put_node(l, e->child, 40);
        if (second && (NODE(r, second)->type == N_QUOTE || NODE(r, second)->type == N_SYMBOL)) {
            xx_buf_append_char(l->out, ' ');
            put_node(l, second, 60);
        }
        xx_buf_append_str(l->out, " ...)");
        return;
    }
    xx_buf_append_str(l->out, "top-level form");
}

static void list_function(elister *l, uint32_t number)
{
    ereader *r = l->r;
    const efunc *f = &l->funcs[number - 1];
    uint32_t node = f->node, args, code, vec, depth, k, i;
    uint32_t *consts = NULL, nconsts = 0;
    const enode *cn;

    xx_buf_appendf(l->out, "\nfunction %u at 0x%08X: ", (unsigned)number, (unsigned)NODE(r, node)->start);
    put_owner(l, f);
    xx_buf_append_char(l->out, '\n');
    if (f->old_style) {
        args = 0;
        code = resolve(r, nth_child(r, node, 1));
        vec = resolve(r, nth_child(r, node, 2));
        depth = nth_child(r, node, 3);
        xx_buf_append_str(l->out, "  form: (byte-code CODE CONSTANTS DEPTH)\n");
    } else {
        args = nth_child(r, node, 0);
        code = resolve(r, nth_child(r, node, 1));
        vec = resolve(r, nth_child(r, node, 2));
        depth = nth_child(r, node, 3);
        xx_buf_append_str(l->out, "  args: ");
        if (!args) xx_buf_append_str(l->out, "(missing)\n");
        else {
            uint32_t a = resolve(r, args);
            uint32_t req, tot;
            int rest;
            put_node(l, args, ELC_TEXT_LIMIT);
            if (a && NODE(r, a)->type == N_INT && xxbyte_elc_argdesc(NODE(r, a)->ival, &req, &tot, &rest))
                xx_buf_appendf(l->out, "  (lexical binding: %u required, %u optional%s)\n", (unsigned)req, (unsigned)(tot - req), rest ? ", &rest" : "");
            else if (a && NODE(r, a)->type == N_INT) xx_buf_append_str(l->out, "  (invalid argument descriptor)\n");
            else xx_buf_append_str(l->out, "  (dynamic binding)\n");
        }
    }
    if (depth) {
        xx_buf_append_str(l->out, "  depth: ");
        put_node(l, depth, 40);
        xx_buf_append_char(l->out, '\n');
    }
    if (!f->old_style) {
        for (k = nth_child(r, node, 4), i = 4; k; k = NODE(r, k)->next, ++i) {
            uint32_t t = resolve(r, k);
            if (i == 4) xx_buf_append_str(l->out, "  doc: ");
            else if (i == 5) xx_buf_append_str(l->out, "  interactive: ");
            else xx_buf_appendf(l->out, "  slot %u: ", (unsigned)i);
            put_node(l, k, ELC_TEXT_LIMIT);
            if (i == 4 && t && NODE(r, t)->type == N_LIST && NODE(r, t)->dotted && NODE(r, t)->count == 2 && NODE(r, NODE(r, t)->child)->type == N_DOLLAR) {
                uint32_t p = resolve(r, NODE(r, NODE(r, t)->child)->next);
                if (p && NODE(r, p)->type == N_INT) put_doc_at(l, NODE(r, p)->ival);
            }
            xx_buf_append_char(l->out, '\n');
        }
    }
    if (vec && NODE(r, vec)->type == N_VECTOR) {
        nconsts = NODE(r, vec)->count;
        if (nconsts) {
            consts = (uint32_t *)xx_mem_alloc(sizeof(uint32_t) * nconsts);
            if (!consts) {
                r->oom = 1;
                return;
            }
        }
        xx_buf_appendf(l->out, "  constants: %u\n", (unsigned)nconsts);
        for (k = NODE(r, vec)->child, i = 0; k; k = NODE(r, k)->next, ++i) {
            consts[i] = k;
            xx_buf_appendf(l->out, "    %u: ", (unsigned)i);
            put_node(l, k, ELC_TEXT_LIMIT);
            xx_buf_append_char(l->out, '\n');
        }
    } else {
        xx_buf_append_str(l->out, "  constants: ");
        put_node(l, nth_child(r, node, 2), ELC_TEXT_LIMIT);
        xx_buf_append_str(l->out, " (not a vector)\n");
    }
    cn = code ? NODE(r, code) : NULL;
    if (!cn || cn->type != N_STRING) {
        xx_buf_append_str(l->out, "  code: not a byte-code string (interpreted closure)\n");
    } else {
        xx_buf_appendf(l->out, "  code: %u bytes\n", (unsigned)cn->slen);
        list_code(l, r->bytes + cn->soff, cn->slen, consts, nconsts);
    }
    xx_mem_free(consts);
}

xxbyte_status xxbyte_elc_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    ereader r;
    elister l;
    xxbyte_status status = XXBYTE_STATUS_OK;
    int header = 0;
    uint32_t version = 0, i;

    if (size >= 5 && memcmp(data, ";ELC", 4) == 0) {
        header = 1;
        version = data[4];
    }
    if (mode == XXBYTE_MODE_AUTO) {
        mode = header ? version : XXBYTE_ELC_MODE_MIN;
        if (mode < XXBYTE_ELC_MODE_MIN) mode = XXBYTE_ELC_MODE_MIN;
        if (mode > XXBYTE_ELC_MODE_MAX) mode = XXBYTE_ELC_MODE_MAX;
    }
    if (size > 0x7FFFFFF0u) return XXBYTE_STATUS_UNSUPPORTED_FORMAT;

    memset(&r, 0, sizeof(r));
    r.d = data;
    r.n = size;
    for (;;) {
        uint32_t node;
        skip_ws(&r);
        if (r.pos >= r.n || r.oom) break;
        r.nlabels = 0;
        node = parse_object(&r);
        if (!node) break;
        add_root(&r, node, 0);
    }

    memset(&l, 0, sizeof(l));
    l.r = &r;
    l.mode = mode;
    l.flags = listing_flags;
    l.out = out;
    for (i = 0; i < r.nroots && !r.oom; ++i) collect(&l, r.roots[i].node, 0, UINT32_MAX, i, 0);

    if (!r.oom && (header || l.nfuncs)) {
        if (header) xx_buf_appendf(out, "; .elc file, header version %u (Emacs %u), decoded as %s\n", (unsigned)version, (unsigned)version, xxbyte_elc_mode_name(mode));
        else xx_buf_appendf(out, "; Emacs Lisp file without an ;ELC header, decoded as %s\n", xxbyte_elc_mode_name(mode));
        xx_buf_appendf(out, "; %u top-level forms, %u byte-code functions\n", (unsigned)r.nroots, (unsigned)l.nfuncs);
        for (i = 1; i <= l.nfuncs && !r.oom; ++i) list_function(&l, i);
        if (r.bad) {
            xx_buf_appendf(out, "\n; read error at offset 0x%08llX%s\n", (unsigned long long)r.bad_at, r.truncated ? " (the file ends inside a form)" : "");
        }
    }

    if (r.oom || !xx_buf_ok(out)) status = XXBYTE_STATUS_OUT_OF_MEMORY;
    else if (!header && l.nfuncs == 0) status = XXBYTE_STATUS_INVALID_INSTRUCTION;
    else if (r.bad && r.truncated) status = XXBYTE_STATUS_TRUNCATED;
    else if (r.bad) status = XXBYTE_STATUS_INVALID_INSTRUCTION;
    else if (r.truncated) status = XXBYTE_STATUS_TRUNCATED;

    xx_mem_free(l.funcs);
    xx_mem_free(r.nodes);
    xx_mem_free(r.bytes);
    xx_mem_free(r.labels);
    xx_mem_free(r.roots);
    return status;
}

#endif
