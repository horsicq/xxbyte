/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * ACPI Machine Language: the opcode table, the instruction decoder and the
 * formatter. Written from the ACPI 6.5 specification (chapter 20, "ACPI
 * Machine Language (AML) Specification"); no ACPICA code or table is used.
 */

#include "xxbyte_aml_internal.h"

#if XXBYTE_USE_AML

#define G_NONE XXBYTE_GROUP_NONE
#define G_COND XXBYTE_GROUP_CONDITIONAL
#define G_JUMP XXBYTE_GROUP_JUMP
#define G_RET (XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP)
#define G_THROW (XXBYTE_GROUP_THROW | XXBYTE_GROUP_STOP)

/* In opcode order (see xxbyte_aml_opcode_info for the letters). */
static const xxbyte_aml_opcode_info aml_opcodes[] = {
    {0x00, G_NONE, "Zero", "", ""},
    {0x01, G_NONE, "One", "", ""},
    {0x06, G_NONE, "Alias", "nn", ""},
    {0x08, G_NONE, "Name", "n", "t"},
    {0x0A, G_NONE, "Byte", "b", ""},
    {0x0B, G_NONE, "Word", "w", ""},
    {0x0C, G_NONE, "DWord", "d", ""},
    {0x0D, G_NONE, "String", "s", ""},
    {0x0E, G_NONE, "QWord", "q", ""},
    {0x10, G_NONE, "Scope", "pn", "L"},
    {0x11, G_NONE, "Buffer", "p", "tB"},
    {0x12, G_NONE, "Package", "pb", "P"},
    {0x13, G_NONE, "VarPackage", "p", "tP"},
    {0x14, G_NONE, "Method", "pnb", "L"},
    {0x15, G_NONE, "External", "nbb", ""},
    {0x60, G_NONE, "Local0", "", ""},
    {0x61, G_NONE, "Local1", "", ""},
    {0x62, G_NONE, "Local2", "", ""},
    {0x63, G_NONE, "Local3", "", ""},
    {0x64, G_NONE, "Local4", "", ""},
    {0x65, G_NONE, "Local5", "", ""},
    {0x66, G_NONE, "Local6", "", ""},
    {0x67, G_NONE, "Local7", "", ""},
    {0x68, G_NONE, "Arg0", "", ""},
    {0x69, G_NONE, "Arg1", "", ""},
    {0x6A, G_NONE, "Arg2", "", ""},
    {0x6B, G_NONE, "Arg3", "", ""},
    {0x6C, G_NONE, "Arg4", "", ""},
    {0x6D, G_NONE, "Arg5", "", ""},
    {0x6E, G_NONE, "Arg6", "", ""},
    {0x70, G_NONE, "Store", "", "tS"},
    {0x71, G_NONE, "RefOf", "", "N"},
    {0x72, G_NONE, "Add", "", "ttT"},
    {0x73, G_NONE, "Concatenate", "", "ttT"},
    {0x74, G_NONE, "Subtract", "", "ttT"},
    {0x75, G_NONE, "Increment", "", "S"},
    {0x76, G_NONE, "Decrement", "", "S"},
    {0x77, G_NONE, "Multiply", "", "ttT"},
    {0x78, G_NONE, "Divide", "", "ttTT"},
    {0x79, G_NONE, "ShiftLeft", "", "ttT"},
    {0x7A, G_NONE, "ShiftRight", "", "ttT"},
    {0x7B, G_NONE, "And", "", "ttT"},
    {0x7C, G_NONE, "NAnd", "", "ttT"},
    {0x7D, G_NONE, "Or", "", "ttT"},
    {0x7E, G_NONE, "NOr", "", "ttT"},
    {0x7F, G_NONE, "XOr", "", "ttT"},
    {0x80, G_NONE, "Not", "", "tT"},
    {0x81, G_NONE, "FindSetLeftBit", "", "tT"},
    {0x82, G_NONE, "FindSetRightBit", "", "tT"},
    {0x83, G_NONE, "DerefOf", "", "t"},
    {0x84, G_NONE, "ConcatenateResTemplate", "", "ttT"},
    {0x85, G_NONE, "Mod", "", "ttT"},
    {0x86, G_NONE, "Notify", "", "St"},
    {0x87, G_NONE, "SizeOf", "", "S"},
    {0x88, G_NONE, "Index", "", "ttT"},
    {0x89, G_NONE, "Match", "", "tMtMtt"},
    {0x8A, G_NONE, "CreateDWordField", "", "ttD"},
    {0x8B, G_NONE, "CreateWordField", "", "ttD"},
    {0x8C, G_NONE, "CreateByteField", "", "ttD"},
    {0x8D, G_NONE, "CreateBitField", "", "ttD"},
    {0x8E, G_NONE, "ObjectType", "", "N"},
    {0x8F, G_NONE, "CreateQWordField", "", "ttD"},
    {0x90, G_NONE, "LAnd", "", "tt"},
    {0x91, G_NONE, "LOr", "", "tt"},
    {0x92, G_NONE, "LNot", "", "t"},
    {0x93, G_NONE, "LEqual", "", "tt"},
    {0x94, G_NONE, "LGreater", "", "tt"},
    {0x95, G_NONE, "LLess", "", "tt"},
    {0x96, G_NONE, "ToBuffer", "", "tT"},
    {0x97, G_NONE, "ToDecimalString", "", "tT"},
    {0x98, G_NONE, "ToHexString", "", "tT"},
    {0x99, G_NONE, "ToInteger", "", "tT"},
    {0x9C, G_NONE, "ToString", "", "ttT"},
    {0x9D, G_NONE, "CopyObject", "", "tN"},
    {0x9E, G_NONE, "Mid", "", "tttT"},
    {0x9F, G_JUMP, "Continue", "", ""},
    {0xA0, G_COND, "If", "p", "tL"},
    {0xA1, G_JUMP, "Else", "p", "L"},
    {0xA2, G_COND, "While", "p", "tL"},
    {0xA3, G_NONE, "Noop", "", ""},
    {0xA4, G_RET, "Return", "", "t"},
    {0xA5, G_JUMP, "Break", "", ""},
    {0xCC, G_NONE, "BreakPoint", "", ""},
    {0xFF, G_NONE, "Ones", "", ""},
    {0x5B01, G_NONE, "Mutex", "nb", ""},
    {0x5B02, G_NONE, "Event", "n", ""},
    {0x5B12, G_NONE, "CondRefOf", "", "NT"},
    {0x5B13, G_NONE, "CreateField", "", "tttD"},
    {0x5B1F, G_NONE, "LoadTable", "", "tttttt"},
    {0x5B20, G_NONE, "Load", "n", "T"},
    {0x5B21, G_NONE, "Stall", "", "t"},
    {0x5B22, G_NONE, "Sleep", "", "t"},
    {0x5B23, G_NONE, "Acquire", "", "So"},
    {0x5B24, G_NONE, "Signal", "", "S"},
    {0x5B25, G_NONE, "Wait", "", "St"},
    {0x5B26, G_NONE, "Reset", "", "S"},
    {0x5B27, G_NONE, "Release", "", "S"},
    {0x5B28, G_NONE, "FromBCD", "", "tT"},
    {0x5B29, G_NONE, "ToBCD", "", "tT"},
    {0x5B2A, G_NONE, "Unload", "", "S"},
    {0x5B30, G_NONE, "Revision", "", ""},
    {0x5B31, G_NONE, "Debug", "", ""},
    {0x5B32, G_THROW, "Fatal", "bd", "t"},
    {0x5B33, G_NONE, "Timer", "", ""},
    {0x5B80, G_NONE, "OperationRegion", "nb", "tt"},
    {0x5B81, G_NONE, "Field", "pnb", "F"},
    {0x5B82, G_NONE, "Device", "pn", "L"},
    {0x5B83, G_NONE, "ProcessorOp", "pnbdb", "L"},
    {0x5B84, G_NONE, "PowerResource", "pnbw", "L"},
    {0x5B85, G_NONE, "ThermalZone", "pn", "L"},
    {0x5B86, G_NONE, "IndexField", "pnnb", "F"},
    {0x5B87, G_NONE, "BankField", "pnn", "tfF"},
    {0x5B88, G_NONE, "DataTableRegion", "n", "ttt"},
    {0x9293, G_NONE, "LNotEqual", "", "tt"},
    {0x9294, G_NONE, "LLessEqual", "", "tt"},
    {0x9295, G_NONE, "LGreaterEqual", "", "tt"},
};

#define AML_OPCODE_COUNT (sizeof(aml_opcodes) / sizeof(aml_opcodes[0]))

/* Pseudo-instructions, for xxbyte_aml_opcode_from_name only (opcode 0x10000 + n = id - 1). */
static const xxbyte_aml_opcode_info aml_pseudo[] = {
    {XXBYTE_AML_ID_REF - 1u, G_NONE, "Ref", "n", ""},
    {XXBYTE_AML_ID_CALL - 1u, XXBYTE_GROUP_CALL, "Call", "n", ""},
    {XXBYTE_AML_ID_NULLNAME - 1u, G_NONE, "NullName", "", ""},
    {XXBYTE_AML_ID_DEFNAME - 1u, G_NONE, "DefName", "n", ""},
    {XXBYTE_AML_ID_MATCHOP - 1u, XXBYTE_GROUP_PAYLOAD, "MatchOp", "b", ""},
    {XXBYTE_AML_ID_FIELDFLAGS - 1u, XXBYTE_GROUP_PAYLOAD, "FieldFlags", "b", ""},
    {XXBYTE_AML_ID_TIMEOUT - 1u, XXBYTE_GROUP_PAYLOAD, "Timeout", "w", ""},
    {XXBYTE_AML_ID_BYTELIST - 1u, XXBYTE_GROUP_PAYLOAD, "ByteList", "", ""},
    {XXBYTE_AML_ID_NAMEDFIELD - 1u, XXBYTE_GROUP_PAYLOAD, "NamedField", "", ""},
    {XXBYTE_AML_ID_RESERVEDFIELD - 1u, XXBYTE_GROUP_PAYLOAD, "ReservedField", "p", ""},
    {XXBYTE_AML_ID_ACCESSFIELD - 1u, XXBYTE_GROUP_PAYLOAD, "AccessField", "bb", ""},
    {XXBYTE_AML_ID_EXTACCESSFIELD - 1u, XXBYTE_GROUP_PAYLOAD, "ExtAccessField", "bbb", ""},
    {XXBYTE_AML_ID_CONNECTFIELD - 1u, XXBYTE_GROUP_PAYLOAD, "ConnectField", "", "c"},
};

#define AML_PSEUDO_COUNT (sizeof(aml_pseudo) / sizeof(aml_pseudo[0]))
#define AML_PSEUDO(id) (&aml_pseudo[(id) - XXBYTE_AML_ID_REF])

size_t xxbyte_aml_opcode_count(void)
{
    return AML_OPCODE_COUNT;
}

const xxbyte_aml_opcode_info *xxbyte_aml_opcode_at(size_t index)
{
    return index < AML_OPCODE_COUNT ? &aml_opcodes[index] : NULL;
}

const xxbyte_aml_opcode_info *xxbyte_aml_opcode_find(uint32_t opcode)
{
    size_t lo = 0, hi = AML_OPCODE_COUNT;

    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (aml_opcodes[mid].opcode == opcode) {
            return &aml_opcodes[mid];
        }
        if (aml_opcodes[mid].opcode < opcode) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    if (opcode >= XXBYTE_AML_ID_REF - 1u && opcode < XXBYTE_AML_ID_REF - 1u + AML_PSEUDO_COUNT) {
        return &aml_pseudo[opcode - (XXBYTE_AML_ID_REF - 1u)];
    }
    return NULL;
}

static int aml_ieq(const char *a, const char *b)
{
    for (; *a != '\0' && *b != '\0'; ++a, ++b) {
        char x = *a >= 'a' && *a <= 'z' ? (char)(*a - 'a' + 'A') : *a;
        char y = *b >= 'a' && *b <= 'z' ? (char)(*b - 'a' + 'A') : *b;
        if (x != y) {
            return 0;
        }
    }
    return *a == '\0' && *b == '\0';
}

const xxbyte_aml_opcode_info *xxbyte_aml_opcode_from_name(const char *name)
{
    size_t i;

    if (name == NULL) {
        return NULL;
    }
    for (i = 0; i < AML_OPCODE_COUNT; ++i) {
        if (aml_ieq(name, aml_opcodes[i].name)) {
            return &aml_opcodes[i];
        }
    }
    for (i = 0; i < AML_PSEUDO_COUNT; ++i) {
        if (aml_ieq(name, aml_pseudo[i].name)) {
            return &aml_pseudo[i];
        }
    }
    return NULL;
}

/* --- PkgLength and NameString ------------------------------------- */

xxbyte_status xxbyte_aml_read_pkglength(const uint8_t *code, size_t size, uint32_t *value, uint32_t *bytes, uint32_t *reserved)
{
    uint32_t n, v, i;

    if (code == NULL || size == 0) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    n = code[0] >> 6;
    if (n == 0) {
        v = code[0] & 0x3Fu;
    } else {
        if (size < (size_t)n + 1u) {
            return XXBYTE_STATUS_TRUNCATED;
        }
        v = code[0] & 0x0Fu;
        for (i = 0; i < n; ++i) {
            v |= (uint32_t)code[1 + i] << (4u + 8u * i);
        }
    }
    if (value != NULL) {
        *value = v;
    }
    if (bytes != NULL) {
        *bytes = n + 1u;
    }
    if (reserved != NULL) {
        *reserved = n == 0 ? 0u : (uint32_t)(code[0] >> 4) & 3u;
    }
    return XXBYTE_STATUS_OK;
}

uint32_t xxbyte_aml_pkglength_size(uint32_t value)
{
    return value < 0x40u ? 1u : value < 0x1000u ? 2u : value < 0x100000u ? 3u : value < 0x10000000u ? 4u : 0u;
}

xxbyte_status xxbyte_aml_name_read(const uint8_t *code, size_t size, xxbyte_aml_name *name)
{
    size_t at = 0, i;
    uint32_t segments;

    memset(name, 0, sizeof(*name));
    if (size != 0 && code[0] == '\\') {
        name->root = 1;
        at = 1;
    } else {
        while (at < size && code[at] == '^') {
            if (++at > XXBYTE_AML_MAX_PREFIXES) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION;
            }
        }
        name->prefixes = (uint32_t)at;
    }
    if (at >= size) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    name->form = code[at];
    if (code[at] == 0x00) {
        segments = 0;
        ++at;
    } else if (code[at] == 0x2E) {
        segments = 2;
        ++at;
    } else if (code[at] == 0x2F) {
        if (size - at < 2) {
            return XXBYTE_STATUS_TRUNCATED;
        }
        segments = code[at + 1];
        at += 2;
    } else if (XXBYTE_AML_LEAD_CHAR(code[at])) {
        segments = 1;
        name->form = 'A';
    } else {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    name->seg_offset = (uint32_t)at;
    name->segments = segments;
    for (i = 0; i < (size_t)segments * 4u; ++i) {
        uint8_t c;
        if (at + i >= size) {
            return XXBYTE_STATUS_TRUNCATED;
        }
        c = code[at + i];
        if ((i & 3u) == 0 ? !XXBYTE_AML_LEAD_CHAR(c) : !XXBYTE_AML_NAME_CHAR(c)) {
            return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
    }
    name->size = (uint32_t)(at + (size_t)segments * 4u);
    return XXBYTE_STATUS_OK;
}

typedef struct aml_text {
    char *buffer;
    size_t capacity;
    size_t length;
    xxbyte_fmt *fmt;
    int failed;
} aml_text;

static void aml_put(aml_text *t, char c)
{
    if (t->fmt != NULL) {
        if (!xxbyte_fmt_char(t->fmt, c)) {
            t->failed = 1;
        }
    } else if (t->length + 1 < t->capacity) {
        t->buffer[t->length] = c;
    }
    ++t->length;
}

static void aml_put_str(aml_text *t, const char *s)
{
    for (; *s != '\0'; ++s) {
        aml_put(t, *s);
    }
}

static void aml_put_name(aml_text *t, const uint8_t *code, const xxbyte_aml_name *name)
{
    uint32_t i, j;

    if (name->root) {
        aml_put(t, '\\');
    }
    for (i = 0; i < name->prefixes; ++i) {
        aml_put(t, '^');
    }
    if (name->form == 0x00) {
        if (!name->root && name->prefixes == 0) {
            aml_put_str(t, "null");
        }
        return;
    }
    if (name->form == 0x2F && name->segments < 3) {
        aml_put(t, '<');
        aml_put(t, (char)('0' + name->segments));
        aml_put(t, '>');
    }
    for (i = 0; i < name->segments; ++i) {
        const uint8_t *seg = code + name->seg_offset + 4u * i;
        uint32_t n = 4;
        while (n > 1 && seg[n - 1] == '_') {
            --n;
        }
        if (i != 0) {
            aml_put(t, '.');
        }
        for (j = 0; j < n; ++j) {
            aml_put(t, (char)seg[j]);
        }
    }
}

size_t xxbyte_aml_format_name(const uint8_t *name, size_t size, char *buffer, size_t capacity)
{
    xxbyte_aml_name parsed;
    aml_text t;

    if (buffer != NULL && capacity != 0) {
        buffer[0] = '\0';
    }
    if (name == NULL || (buffer == NULL && capacity != 0) || xxbyte_aml_name_read(name, size, &parsed) != XXBYTE_STATUS_OK || parsed.size != size) {
        return 0;
    }
    memset(&t, 0, sizeof(t));
    t.buffer = buffer;
    t.capacity = capacity;
    aml_put_name(&t, name, &parsed);
    if (capacity != 0) {
        buffer[t.length < capacity ? t.length : capacity - 1] = '\0';
    }
    return t.length;
}

xxbyte_status xxbyte_aml_encode_name(const char *text, size_t length, uint8_t *name, size_t capacity, size_t *size)
{
    size_t at = 0, n = 0, segments = 0;
    int forced = -1;

    if (size != NULL) {
        *size = 0;
    }
    if (text == NULL || size == NULL || (name == NULL && capacity != 0)) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
#define AML_OUT(b)                \
    do {                          \
        if (n < capacity) {       \
            name[n] = (uint8_t)(b); \
        }                         \
        ++n;                      \
    } while (0)
    if (length == 4 && memcmp(text, "null", 4) == 0) {
        AML_OUT(0x00);
        *size = n;
        return n <= capacity ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    if (at < length && text[at] == '\\') {
        AML_OUT('\\');
        ++at;
    } else {
        while (at < length && text[at] == '^') {
            AML_OUT('^');
            if (++at > XXBYTE_AML_MAX_PREFIXES) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION;
            }
        }
    }
    if (at < length && text[at] == '<') {
        unsigned v = 0;
        size_t digits = 0;
        ++at;
        while (at < length && text[at] >= '0' && text[at] <= '9' && digits < 3) {
            v = v * 10u + (unsigned)(text[at] - '0');
            ++at;
            ++digits;
        }
        if (digits == 0 || v > 255u || at >= length || text[at] != '>') {
            return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
        ++at;
        forced = (int)v;
    }
    /* count the segments first: the prefix byte depends on it */
    {
        size_t p = at;
        while (p < length) {
            size_t chars = 0;
            if (!XXBYTE_AML_LEAD_CHAR(text[p])) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION;
            }
            while (p < length && text[p] != '.') {
                if (!XXBYTE_AML_NAME_CHAR(text[p]) || ++chars > 4) {
                    return XXBYTE_STATUS_INVALID_INSTRUCTION;
                }
                ++p;
            }
            ++segments;
            if (p < length) {
                ++p; /* '.' */
                if (p == length) {
                    return XXBYTE_STATUS_INVALID_INSTRUCTION;
                }
            }
        }
    }
    if (segments > 255u || (forced >= 0 && (size_t)forced != segments)) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    if (forced < 0 && segments == 0 && n == 0) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION; /* empty text */
    }
    if (forced >= 0 || segments >= 3) {
        AML_OUT(0x2F);
        AML_OUT(segments);
    } else if (segments == 2) {
        AML_OUT(0x2E);
    } else if (segments == 0) {
        AML_OUT(0x00);
    }
    while (at < length) {
        size_t chars = 0;
        while (at < length && text[at] != '.') {
            AML_OUT(text[at]);
            ++at;
            ++chars;
        }
        for (; chars < 4; ++chars) {
            AML_OUT('_');
        }
        if (at < length) {
            ++at;
        }
    }
#undef AML_OUT
    *size = n;
    return n <= capacity ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
}

/* --- Decoding -------------------------------------------------------- */

static xxbyte_status aml_check_mode(uint32_t mode)
{
    return mode == XXBYTE_AML_MODE_DEFAULT ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static void aml_pseudo_head(xxbyte_instruction *insn, uint32_t id, uint8_t first)
{
    insn->id = id;
    insn->opcode = first;
    insn->mnemonic = AML_PSEUDO(id)->name;
    insn->group = AML_PSEUDO(id)->group;
}

static xxbyte_status aml_add_pkglength(xxbyte_instruction *insn, const uint8_t *code, size_t size, size_t *at, uint32_t *value)
{
    uint32_t bytes = 0, reserved = 0;
    xxbyte_operand *o;
    xxbyte_status status = xxbyte_aml_read_pkglength(code + *at, size - *at, value, &bytes, &reserved);

    if (status != XXBYTE_STATUS_OK) {
        return status;
    }
    o = xxbyte_add_operand(insn, XXBYTE_OPERAND_IMMEDIATE, bytes, (int64_t)*value);
    o->flags |= XXBYTE_AML_OPERAND_PKGLENGTH;
    o->extra = reserved;
    *at += bytes;
    return XXBYTE_STATUS_OK;
}

static xxbyte_status aml_add_name(xxbyte_instruction *insn, const uint8_t *code, size_t size, size_t *at)
{
    xxbyte_aml_name name;
    xxbyte_operand *o;
    xxbyte_status status = xxbyte_aml_name_read(code + *at, size - *at, &name);

    if (status != XXBYTE_STATUS_OK) {
        return status;
    }
    o = xxbyte_add_operand(insn, XXBYTE_OPERAND_BYTES, name.size, (int64_t)*at);
    o->kind = XXBYTE_AML_BYTES_NAME;
    *at += name.size;
    return XXBYTE_STATUS_OK;
}

static xxbyte_status aml_decode_name(const xxbyte_aml_context *context, uint32_t id, const uint8_t *code, size_t size, xxbyte_instruction *insn)
{
    size_t at = 0;
    xxbyte_status status = aml_add_name(insn, code, size, &at);

    if (status != XXBYTE_STATUS_OK) {
        return status;
    }
    aml_pseudo_head(insn, id, code[0]);
    insn->size = (uint32_t)at;
    if (id == XXBYTE_AML_ID_CALL) {
        xxbyte_operand *o = xxbyte_add_operand(insn, XXBYTE_OPERAND_IMMEDIATE, 0, (int64_t)(context->argc & 7u));
        o->flags |= (uint16_t)(context->flags & XXBYTE_AML_OPERAND_GUESSED);
    }
    return XXBYTE_STATUS_OK;
}

static xxbyte_status aml_decode_term(const uint8_t *code, size_t size, uint64_t address, xxbyte_instruction *insn)
{
    const xxbyte_aml_opcode_info *info;
    uint32_t opcode = code[0];
    size_t at = 1, pkg_at = 0;
    uint32_t pkg_value = 0;
    int has_pkg = 0;
    const char *f;

    if (opcode == 0x5B) {
        if (size < 2) {
            return XXBYTE_STATUS_TRUNCATED;
        }
        opcode = 0x5B00u | code[1];
        at = 2;
    } else if (opcode == 0x92 && size >= 2 && code[1] >= 0x93 && code[1] <= 0x95) {
        opcode = 0x9200u | code[1];
        at = 2;
    }
    info = xxbyte_aml_opcode_find(opcode);
    if (info == NULL) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    for (f = info->fields; *f != '\0'; ++f) {
        xxbyte_status status = XXBYTE_STATUS_OK;
        uint32_t width = 0;
        switch (*f) {
            case 'p':
                pkg_at = at;
                has_pkg = 1;
                status = aml_add_pkglength(insn, code, size, &at, &pkg_value);
                break;
            case 'n':
                status = aml_add_name(insn, code, size, &at);
                break;
            case 'b':
                width = 1;
                break;
            case 'w':
                width = 2;
                break;
            case 'd':
                width = 4;
                break;
            case 'q':
                width = 8;
                break;
            default: { /* 's' */
                const uint8_t *end = (const uint8_t *)memchr(code + at, 0, size - at);
                xxbyte_operand *o;
                if (end == NULL || (size_t)(end - code) > 0x7FFFFFF0u) {
                    return end == NULL ? XXBYTE_STATUS_TRUNCATED : XXBYTE_STATUS_INVALID_INSTRUCTION;
                }
                o = xxbyte_add_operand(insn, XXBYTE_OPERAND_BYTES, (uint32_t)((size_t)(end - code) - at), (int64_t)at);
                o->kind = XXBYTE_AML_BYTES_STRING;
                at = (size_t)(end - code) + 1u;
                break;
            }
        }
        if (status != XXBYTE_STATUS_OK) {
            return status;
        }
        if (width != 0) {
            uint64_t v = 0;
            uint32_t i;
            if (size - at < width) {
                return XXBYTE_STATUS_TRUNCATED;
            }
            for (i = 0; i < width; ++i) {
                v |= (uint64_t)code[at + i] << (8u * i);
            }
            (void)xxbyte_add_operand(insn, XXBYTE_OPERAND_IMMEDIATE, width, (int64_t)v);
            at += width;
        }
    }
    if (opcode >= 0x60 && opcode <= 0x6E) {
        xxbyte_operand *o = xxbyte_add_index(insn, opcode <= 0x67 ? XXBYTE_INDEX_LOCAL : XXBYTE_INDEX_ARGUMENT, 0, (int64_t)(opcode <= 0x67 ? opcode - 0x60u : opcode - 0x68u));
        o->flags |= XXBYTE_OPERAND_FLAG_IMPLICIT;
    }
    if (has_pkg) {
        xxbyte_operand *o = xxbyte_add_operand(insn, XXBYTE_OPERAND_BRANCH, 0, (int64_t)(address + pkg_at + pkg_value));
        o->flags |= XXBYTE_OPERAND_FLAG_IMPLICIT;
    }
    insn->size = (uint32_t)at;
    insn->opcode = opcode;
    insn->id = opcode + 1u;
    insn->mnemonic = info->name;
    insn->group = info->group;
    return XXBYTE_STATUS_OK;
}

static xxbyte_status aml_decode_field(const uint8_t *code, size_t size, xxbyte_instruction *insn)
{
    size_t at = 1;
    uint32_t value = 0, i, n = 0;
    xxbyte_status status;

    switch (code[0]) {
        case 0x00:
            aml_pseudo_head(insn, XXBYTE_AML_ID_RESERVEDFIELD, code[0]);
            status = aml_add_pkglength(insn, code, size, &at, &value);
            if (status != XXBYTE_STATUS_OK) {
                return status;
            }
            break;
        case 0x01:
            n = 2;
            aml_pseudo_head(insn, XXBYTE_AML_ID_ACCESSFIELD, code[0]);
            break;
        case 0x02:
            aml_pseudo_head(insn, XXBYTE_AML_ID_CONNECTFIELD, code[0]);
            break;
        case 0x03:
            n = 3;
            aml_pseudo_head(insn, XXBYTE_AML_ID_EXTACCESSFIELD, code[0]);
            break;
        default: {
            xxbyte_operand *o;
            if (!XXBYTE_AML_LEAD_CHAR(code[0])) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION;
            }
            if (size < 4) {
                return XXBYTE_STATUS_TRUNCATED;
            }
            for (i = 1; i < 4; ++i) {
                if (!XXBYTE_AML_NAME_CHAR(code[i])) {
                    return XXBYTE_STATUS_INVALID_INSTRUCTION;
                }
            }
            aml_pseudo_head(insn, XXBYTE_AML_ID_NAMEDFIELD, code[0]);
            o = xxbyte_add_operand(insn, XXBYTE_OPERAND_BYTES, 4, 0);
            o->kind = XXBYTE_AML_BYTES_NAME;
            at = 4;
            status = aml_add_pkglength(insn, code, size, &at, &value);
            if (status != XXBYTE_STATUS_OK) {
                return status;
            }
            break;
        }
    }
    if (size - at < n) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    for (i = 0; i < n; ++i) {
        (void)xxbyte_add_operand(insn, XXBYTE_OPERAND_IMMEDIATE, 1, code[at + i]);
    }
    insn->size = (uint32_t)(at + n);
    return XXBYTE_STATUS_OK;
}

static xxbyte_status aml_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    const xxbyte_aml_context *ctx = (const xxbyte_aml_context *)context;
    uint32_t kind = ctx != NULL ? ctx->kind : (uint32_t)XXBYTE_AML_CONTEXT_TERM;
    xxbyte_operand *o;

    (void)mode;
    switch (kind) {
        case XXBYTE_AML_CONTEXT_TERM:
        case XXBYTE_AML_CONTEXT_CALL:
        case XXBYTE_AML_CONTEXT_TARGET:
            if (kind == XXBYTE_AML_CONTEXT_TARGET && code[0] == 0x00) {
                aml_pseudo_head(insn, XXBYTE_AML_ID_NULLNAME, 0x00);
                insn->size = 1;
                return XXBYTE_STATUS_OK;
            }
            if (XXBYTE_AML_NAME_START(code[0])) {
                return aml_decode_name(ctx, kind == XXBYTE_AML_CONTEXT_CALL ? XXBYTE_AML_ID_CALL : XXBYTE_AML_ID_REF, code, code_size, insn);
            }
            return aml_decode_term(code, code_size, address, insn);
        case XXBYTE_AML_CONTEXT_DEFNAME:
            return aml_decode_name(ctx, XXBYTE_AML_ID_DEFNAME, code, code_size, insn);
        case XXBYTE_AML_CONTEXT_MATCHOP:
        case XXBYTE_AML_CONTEXT_FIELDFLAGS:
            aml_pseudo_head(insn, kind == XXBYTE_AML_CONTEXT_MATCHOP ? XXBYTE_AML_ID_MATCHOP : XXBYTE_AML_ID_FIELDFLAGS, code[0]);
            (void)xxbyte_add_operand(insn, XXBYTE_OPERAND_IMMEDIATE, 1, code[0]);
            insn->size = 1;
            return XXBYTE_STATUS_OK;
        case XXBYTE_AML_CONTEXT_TIMEOUT:
            if (code_size < 2) {
                return XXBYTE_STATUS_TRUNCATED;
            }
            aml_pseudo_head(insn, XXBYTE_AML_ID_TIMEOUT, code[0]);
            (void)xxbyte_add_operand(insn, XXBYTE_OPERAND_IMMEDIATE, 2, xxbyte_u16le(code));
            insn->size = 2;
            return XXBYTE_STATUS_OK;
        case XXBYTE_AML_CONTEXT_BYTELIST: {
            size_t n = ctx->size != 0 ? ctx->size : code_size;
            if (n > code_size) {
                return XXBYTE_STATUS_TRUNCATED;
            }
            if (n > 0x7FFFFFF0u) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION;
            }
            aml_pseudo_head(insn, XXBYTE_AML_ID_BYTELIST, code[0]);
            o = xxbyte_add_operand(insn, XXBYTE_OPERAND_BYTES, (uint32_t)n, 0);
            o->kind = XXBYTE_AML_BYTES_DATA;
            insn->size = (uint32_t)n;
            return XXBYTE_STATUS_OK;
        }
        case XXBYTE_AML_CONTEXT_FIELD:
            return aml_decode_field(code, code_size, insn);
        default:
            return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
}

/* --- Formatting ------------------------------------------------------ */

static int aml_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    static const char digits[] = "0123456789abcdef";
    static const char *const match_names[] = {"MTR", "MEQ", "MLE", "MLT", "MGE", "MGT"};
    uint32_t i, shown = 0;

    for (i = 0; i < insn->operand_count; ++i) {
        const xxbyte_operand *o = &insn->operands[i];
        const uint8_t *p;
        uint32_t j;
        int ok = 1;

        if ((o->flags & XXBYTE_OPERAND_FLAG_IMPLICIT) != 0) {
            continue;
        }
        if (!xxbyte_fmt_str(fmt, shown++ == 0 ? " " : ", ")) {
            return 0;
        }
        if (o->type == XXBYTE_OPERAND_IMMEDIATE) {
            unsigned long long v = (unsigned long long)(uint64_t)o->value;
            if ((o->flags & XXBYTE_AML_OPERAND_PKGLENGTH) != 0) {
                ok = xxbyte_fmt_printf(fmt, "0x%llX", v);
                if (ok && (o->extra != 0 || o->size != xxbyte_aml_pkglength_size((uint32_t)v))) {
                    ok = xxbyte_fmt_printf(fmt, ":%u", (unsigned)o->size);
                    if (ok && o->extra != 0) {
                        ok = xxbyte_fmt_printf(fmt, ":%u", (unsigned)o->extra);
                    }
                }
            } else if (insn->id == XXBYTE_AML_ID_MATCHOP && v < 6) {
                ok = xxbyte_fmt_str(fmt, match_names[v]);
            } else if (o->size == 0) {
                ok = xxbyte_fmt_printf(fmt, "%llu", v);
            } else if (o->size == 1) {
                ok = xxbyte_fmt_printf(fmt, "0x%02llX", v);
            } else if (o->size == 2) {
                ok = xxbyte_fmt_printf(fmt, "0x%04llX", v);
            } else if (o->size == 4) {
                ok = xxbyte_fmt_printf(fmt, "0x%08llX", v);
            } else {
                ok = xxbyte_fmt_printf(fmt, "0x%016llX", v);
            }
        } else if (o->type == XXBYTE_OPERAND_BYTES && insn->code != NULL) {
            p = insn->code + (size_t)o->value;
            if (o->kind == XXBYTE_AML_BYTES_NAME) {
                xxbyte_aml_name name;
                aml_text t;
                if (xxbyte_aml_name_read(p, o->size, &name) != XXBYTE_STATUS_OK) {
                    return 0;
                }
                memset(&t, 0, sizeof(t));
                t.fmt = fmt;
                aml_put_name(&t, p, &name);
                ok = !t.failed;
            } else if (o->kind == XXBYTE_AML_BYTES_STRING) {
                ok = xxbyte_fmt_char(fmt, '"');
                for (j = 0; ok && j < o->size; ++j) {
                    uint8_t c = p[j];
                    if (c == '"' || c == '\\') {
                        ok = xxbyte_fmt_char(fmt, '\\') && xxbyte_fmt_char(fmt, (char)c);
                    } else if (c < 0x20 || c > 0x7E) {
                        ok = xxbyte_fmt_str(fmt, "\\x") && xxbyte_fmt_char(fmt, digits[c >> 4]) && xxbyte_fmt_char(fmt, digits[c & 15u]);
                    } else {
                        ok = xxbyte_fmt_char(fmt, (char)c);
                    }
                }
                ok = ok && xxbyte_fmt_char(fmt, '"');
            } else {
                for (j = 0; ok && j < o->size; ++j) {
                    ok = xxbyte_fmt_char(fmt, digits[p[j] >> 4]) && xxbyte_fmt_char(fmt, digits[p[j] & 15u]);
                }
            }
        } else {
            return 0;
        }
        if (!ok) {
            return 0;
        }
    }
    return 1;
}

const xxbyte_family_ops xxbyte_aml_ops = {
    XXBYTE_FAMILY_AML, XXBYTE_AML_MODE_DEFAULT, aml_check_mode, aml_decode, NULL, aml_format_operands, NULL, xxbyte_aml_list_file,
};

#endif
