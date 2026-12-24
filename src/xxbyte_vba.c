/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#include "xxbyte_vba_internal.h"

#if XXBYTE_USE_VBA

int xxbyte_vba_mode_valid(uint32_t mode)
{
    uint32_t version = mode & 0xFFu;

    if ((mode & ~(uint32_t)(0xFFu | XXBYTE_VBA_MODE_64BIT | XXBYTE_VBA_MODE_BIG_ENDIAN)) != 0) {
        return 0;
    }
    if (version != 3 && version != 5 && version != 6 && version != 7) {
        return 0;
    }
    return (mode & XXBYTE_VBA_MODE_64BIT) == 0 || version == 7;
}

static int opcode_set(uint32_t mode)
{
    switch (mode & 0xFFu) {
        case 3: return XXBYTE_VBA_SET_VBA3;
        case 5: return XXBYTE_VBA_SET_VBA5;
        default: return (mode & XXBYTE_VBA_MODE_64BIT) ? XXBYTE_VBA_SET_VBA7_64 : XXBYTE_VBA_SET_VBA6;
    }
}

static xxbyte_status vba_check_mode(uint32_t mode)
{
    return xxbyte_vba_mode_valid(mode) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static size_t vba_unit_size(uint32_t mode)
{
    (void)mode;
    return 2;
}

static uint32_t rd16(uint32_t mode, const uint8_t *p)
{
    if (mode & XXBYTE_VBA_MODE_BIG_ENDIAN) {
        return (uint32_t)p[0] << 8 | p[1];
    }
    return (uint32_t)p[1] << 8 | p[0];
}

static uint32_t rd32(uint32_t mode, const uint8_t *p)
{
    if (mode & XXBYTE_VBA_MODE_BIG_ENDIAN) {
        return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
    }
    return (uint32_t)p[3] << 24 | (uint32_t)p[2] << 16 | (uint32_t)p[1] << 8 | p[0];
}

int xxbyte_vba_op_type_valid(uint32_t id, uint32_t op_type)
{
    if (op_type > 63) {
        return 0;
    }
    if (id == XXBYTE_VBA_ID_LITVARSPECIAL) {
        return op_type <= 3;
    }
    if (id == XXBYTE_VBA_ID_OPTION) {
        return op_type <= 5;
    }
    return 1;
}

static void add_operand(xxbyte_instruction *insn, uint8_t type, uint8_t kind, uint16_t flags, uint32_t size, int64_t value)
{
    xxbyte_operand *op = &insn->operands[insn->operand_count++];
    op->type = type;
    op->kind = kind;
    op->flags = flags;
    op->size = size;
    op->value = value;
}

static const uint8_t index_kinds[] = {
    0, XXBYTE_VBA_INDEX_IDENTIFIER, 0, 0, XXBYTE_VBA_INDEX_OBJECT, XXBYTE_VBA_INDEX_FUNCTION, XXBYTE_VBA_INDEX_VARIABLE,
    XXBYTE_VBA_INDEX_RECORD, XXBYTE_VBA_INDEX_TYPE, XXBYTE_VBA_INDEX_CONTEXT,
};

static xxbyte_status vba_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    uint32_t word;
    uint32_t id;
    uint32_t op_type;
    uint32_t pos = 2;
    uint32_t k;
    const xxbyte_vba_opinfo *info;

    (void)context;
    (void)address;
    if (code_size < 2) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    word = rd16(mode, code);
    op_type = word >> 10;
    id = xxbyte_vba_opcode_ids[opcode_set(mode)][word & 0x3FFu];
    if (id == 0 || !xxbyte_vba_op_type_valid(id, op_type)) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    info = &xxbyte_vba_opinfos[id - 1];
    for (k = 0; k < info->kind_count; ++k) {
        uint8_t kind = info->kinds[k];

        switch (kind) {
            case XXBYTE_VBA_KIND_NAME:
            case XXBYTE_VBA_KIND_OBJECT:
                if (code_size < pos + 2) {
                    return XXBYTE_STATUS_TRUNCATED;
                }
                add_operand(insn, XXBYTE_OPERAND_INDEX, index_kinds[kind], 0, 2, rd16(mode, code + pos));
                pos += 2;
                break;
            case XXBYTE_VBA_KIND_IMM:
            case XXBYTE_VBA_KIND_OPEN_MODE:
                if (code_size < pos + 2) {
                    return XXBYTE_STATUS_TRUNCATED;
                }
                add_operand(insn, XXBYTE_OPERAND_IMMEDIATE, 0, kind == XXBYTE_VBA_KIND_OPEN_MODE ? XXBYTE_VBA_OPERAND_FLAG_OPEN_MODE : 0, 2,
                            rd16(mode, code + pos));
                pos += 2;
                break;
            case XXBYTE_VBA_KIND_FUNCTION:
            case XXBYTE_VBA_KIND_VARIABLE:
            case XXBYTE_VBA_KIND_RECORD:
            case XXBYTE_VBA_KIND_TYPE:
            case XXBYTE_VBA_KIND_CONTEXT:
                if (code_size < pos + 4) {
                    return XXBYTE_STATUS_TRUNCATED;
                }
                add_operand(insn, XXBYTE_OPERAND_INDEX, index_kinds[kind], 0, 4, rd32(mode, code + pos));
                pos += 4;
                if (kind == XXBYTE_VBA_KIND_VARIABLE && (op_type & 0x10u)) {
                    if (code_size < pos + 2) {
                        return XXBYTE_STATUS_TRUNCATED;
                    }
                    add_operand(insn, XXBYTE_OPERAND_IMMEDIATE, 0, 0, 2, rd16(mode, code + pos));
                    pos += 2;
                } else if (kind == XXBYTE_VBA_KIND_CONTEXT && (mode & XXBYTE_VBA_MODE_64BIT)) {
                    if (code_size < pos + 4) {
                        return XXBYTE_STATUS_TRUNCATED;
                    }
                    add_operand(insn, XXBYTE_OPERAND_IMMEDIATE, 0, 0, 4, rd32(mode, code + pos));
                    pos += 4;
                }
                break;
            default: { /* STRING, LABELS, BYTES */
                uint32_t length;

                if (code_size < pos + 2) {
                    return XXBYTE_STATUS_TRUNCATED;
                }
                length = rd16(mode, code + pos);
                add_operand(insn, XXBYTE_OPERAND_IMMEDIATE, 0, XXBYTE_VBA_OPERAND_FLAG_LENGTH, 2, length);
                pos += 2;
                if (code_size < (size_t)pos + length + (length & 1u)) {
                    return XXBYTE_STATUS_TRUNCATED;
                }
                add_operand(insn, XXBYTE_OPERAND_BYTES, kind, 0, length, pos);
                if (kind == XXBYTE_VBA_KIND_LABELS) {
                    insn->table_count = length / 2;
                    insn->table_offset = pos;
                }
                pos += length + (length & 1u);
                break;
            }
        }
    }
    insn->size = pos;
    insn->opcode = word;
    insn->id = id;
    insn->group = XXBYTE_GROUP_NONE;
    insn->mnemonic = info->mnemonic;
    return XXBYTE_STATUS_OK;
}

uint32_t xxbyte_vba_op_type(const xxbyte_instruction *instruction)
{
    if (instruction == NULL || instruction->family != XXBYTE_FAMILY_VBA || instruction->id == 0) {
        return 0;
    }
    return instruction->opcode >> 10;
}

const char *xxbyte_vba_mnemonic(uint32_t id)
{
    return id > 0 && id < XXBYTE_VBA_ID_COUNT ? xxbyte_vba_opinfos[id - 1].mnemonic : NULL;
}

static int same_name(const char *a, const char *b)
{
    for (;; ++a, ++b) {
        char x = *a >= 'A' && *a <= 'Z' ? (char)(*a + 32) : *a;
        char y = *b >= 'A' && *b <= 'Z' ? (char)(*b + 32) : *b;

        if (x != y) {
            return 0;
        }
        if (x == '\0') {
            return 1;
        }
    }
}

uint32_t xxbyte_vba_id_from_mnemonic(const char *mnemonic)
{
    uint32_t id;

    if (mnemonic == NULL) {
        return 0;
    }
    for (id = 1; id < XXBYTE_VBA_ID_COUNT; ++id) {
        if (same_name(xxbyte_vba_opinfos[id - 1].mnemonic, mnemonic)) {
            return id;
        }
    }
    return 0;
}

uint32_t xxbyte_vba_opcode_operands(uint32_t id, uint8_t kinds[XXBYTE_VBA_MAX_KINDS])
{
    uint32_t k;

    if (kinds != NULL) {
        memset(kinds, 0, XXBYTE_VBA_MAX_KINDS);
    }
    if (id == 0 || id >= XXBYTE_VBA_ID_COUNT) {
        return 0;
    }
    if (kinds != NULL) {
        for (k = 0; k < xxbyte_vba_opinfos[id - 1].kind_count; ++k) {
            kinds[k] = xxbyte_vba_opinfos[id - 1].kinds[k];
        }
    }
    return xxbyte_vba_opinfos[id - 1].kind_count;
}

int32_t xxbyte_vba_opcode_of(uint32_t mode, uint32_t id)
{
    int set;
    uint32_t op;

    if (!xxbyte_vba_mode_valid(mode) || id == 0 || id >= XXBYTE_VBA_ID_COUNT) {
        return -1;
    }
    set = opcode_set(mode);
    for (op = 0; op < 1024; ++op) {
        if (xxbyte_vba_opcode_ids[set][op] == id) {
            return (int32_t)op;
        }
    }
    return -1;
}

const char *xxbyte_vba_builtin_name(uint32_t mode, uint32_t code)
{
    uint32_t index = (code & 0xFFFFu) >> 1;

    if (!xxbyte_vba_mode_valid(mode) || index >= 0x100) {
        return NULL;
    }
    if ((mode & 0xFFu) >= 7 && index >= 0xC3) {
        --index;
    }
    return xxbyte_vba_builtin_names[index];
}

int32_t xxbyte_vba_identifier_index(uint32_t mode, uint32_t code)
{
    int32_t index = (int32_t)((code & 0xFFFFu) >> 1);

    if (!xxbyte_vba_mode_valid(mode) || index < 0x100) {
        return -1;
    }
    index -= 0x100;
    if ((mode & 0xFFu) >= 7) {
        index -= 4;
        if (mode & XXBYTE_VBA_MODE_64BIT) {
            index -= 3;
        }
        if (index > 0xBE) {
            --index;
        }
    }
    return index < 0 ? -1 : index;
}

xxbyte_status xxbyte_vba_list_entry(const xxbyte_instruction *instruction, uint32_t index, uint32_t *code)
{
    if (instruction == NULL || code == NULL || instruction->family != XXBYTE_FAMILY_VBA || instruction->code == NULL) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    if (index >= instruction->table_count) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    *code = rd16(instruction->mode, instruction->code + instruction->table_offset + 2u * index);
    return XXBYTE_STATUS_OK;
}

static const struct {
    const char *name;
    uint32_t mode;
} mode_names[] = {
    {"vba3", XXBYTE_VBA_MODE_VBA3},
    {"vba5", XXBYTE_VBA_MODE_VBA5},
    {"vba6", XXBYTE_VBA_MODE_VBA6},
    {"vba7", XXBYTE_VBA_MODE_VBA7},
    {"vba7-64", XXBYTE_VBA_MODE_VBA7_64},
    {"vba3-be", XXBYTE_VBA_MODE_VBA3 | XXBYTE_VBA_MODE_BIG_ENDIAN},
    {"vba5-be", XXBYTE_VBA_MODE_VBA5 | XXBYTE_VBA_MODE_BIG_ENDIAN},
    {"vba6-be", XXBYTE_VBA_MODE_VBA6 | XXBYTE_VBA_MODE_BIG_ENDIAN},
    {"vba7-be", XXBYTE_VBA_MODE_VBA7 | XXBYTE_VBA_MODE_BIG_ENDIAN},
    {"vba7-64-be", XXBYTE_VBA_MODE_VBA7_64 | XXBYTE_VBA_MODE_BIG_ENDIAN},
    {"vba7_64", XXBYTE_VBA_MODE_VBA7_64},
};

const char *xxbyte_vba_mode_name(uint32_t mode)
{
    size_t i;

    for (i = 0; i < sizeof(mode_names) / sizeof(mode_names[0]); ++i) {
        if (mode_names[i].mode == mode) {
            return mode_names[i].name;
        }
    }
    return NULL;
}

xxbyte_status xxbyte_vba_mode_from_name(const char *name, uint32_t *mode)
{
    size_t i;

    if (name == NULL || mode == NULL) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    for (i = 0; i < sizeof(mode_names) / sizeof(mode_names[0]); ++i) {
        if (same_name(mode_names[i].name, name)) {
            *mode = mode_names[i].mode;
            return XXBYTE_STATUS_OK;
        }
    }
    return XXBYTE_STATUS_UNSUPPORTED_MODE;
}

/* ---- formatting ---- */

static const char *const var_types_long[13] = {"Var", "?", "Int", "Lng", "Sng", "Dbl", "Cur", "Date", "Str", "Obj", "Err", "Bool", "Var"};
static const char *const specials[4] = {"False", "True", "Null", "Empty"};
static const char *const options[6] = {"Base 0", "Base 1", "Compare Text", "Compare Binary", "Explicit", "Private Module"};
static const char type_suffix[14] = {0, '?', '%', '&', '!', '#', '@', '?', '$', '?', '?', '?', '?', '?'};

static int fmt_identifier(xxbyte_fmt *fmt, const xxbyte_instruction *insn, uint32_t index, int exact)
{
    const char *name;
    int r;

    if (!exact) {
        r = xxbyte_fmt_resolve(fmt, insn, index);
        if (r != 0) {
            return r > 0;
        }
        name = xxbyte_vba_builtin_name(insn->mode, (uint32_t)insn->operands[index].value);
        if (name != NULL) {
            return xxbyte_fmt_str(fmt, name);
        }
    }
    return xxbyte_fmt_printf(fmt, "id_%04X", (unsigned)insn->operands[index].value);
}

static int fmt_label(xxbyte_fmt *fmt, const xxbyte_instruction *insn, uint32_t code, int exact)
{
    const char *name;
    int r;

    if (!exact) {
        xxbyte_operand entry;

        memset(&entry, 0, sizeof(entry));
        entry.type = XXBYTE_OPERAND_INDEX;
        entry.kind = XXBYTE_VBA_INDEX_IDENTIFIER;
        entry.size = 2;
        entry.value = code;
        r = xxbyte_fmt_resolve_entry(fmt, insn, &entry);
        if (r != 0) {
            return r > 0;
        }
        name = xxbyte_vba_builtin_name(insn->mode, code);
        if (name != NULL) {
            return xxbyte_fmt_str(fmt, name);
        }
    }
    return xxbyte_fmt_printf(fmt, "id_%04X", code);
}

static int fmt_open_mode(xxbyte_fmt *fmt, uint32_t word)
{
    static const char *const access_mode[3] = {"Read", "Write", "Read Write"};
    static const char *const lock_mode[3] = {"Read Write", "Write", "Read"};
    uint32_t mode = word & 0xFFu;
    uint32_t access = (word >> 8) & 0xFu;
    uint32_t lock = (word >> 12) & 0xFu;
    int ok = xxbyte_fmt_str(fmt, "(For ");

    if (mode & 0x01u) {
        ok = ok && xxbyte_fmt_str(fmt, "Input");
    } else if (mode & 0x02u) {
        ok = ok && xxbyte_fmt_str(fmt, "Output");
    } else if (mode & 0x04u) {
        ok = ok && xxbyte_fmt_str(fmt, "Random");
    } else if (mode & 0x08u) {
        ok = ok && xxbyte_fmt_str(fmt, "Append");
    } else if (mode == 0x20u) {
        ok = ok && xxbyte_fmt_str(fmt, "Binary");
    }
    if (access != 0 && access <= 3) {
        ok = ok && xxbyte_fmt_str(fmt, " Access ") && xxbyte_fmt_str(fmt, access_mode[access - 1]);
    }
    if (lock != 0) {
        if (lock & 0x04u) {
            ok = ok && xxbyte_fmt_str(fmt, " Shared");
        } else if (lock <= 3) {
            ok = ok && xxbyte_fmt_str(fmt, " Lock ") && xxbyte_fmt_str(fmt, lock_mode[lock - 1]);
        }
    }
    return ok && xxbyte_fmt_char(fmt, ')');
}

/* Latin-1 text as UTF-8, control characters, '"' and '\\' kept as is
 * except that bytes below 0x20 and 0x7F print as \xNN. */
static int fmt_text(xxbyte_fmt *fmt, const uint8_t *p, uint32_t n)
{
    uint32_t i;
    int ok = xxbyte_fmt_char(fmt, '"');

    for (i = 0; ok && i < n; ++i) {
        uint8_t c = p[i];

        if (c < 0x20 || c == 0x7F) {
            ok = xxbyte_fmt_printf(fmt, "\\x%02X", (unsigned)c);
        } else if (c < 0x80) {
            ok = xxbyte_fmt_char(fmt, (char)c);
        } else {
            ok = xxbyte_fmt_char(fmt, (char)(0xC0 | (c >> 6))) && xxbyte_fmt_char(fmt, (char)(0x80 | (c & 0x3F)));
        }
    }
    return ok && xxbyte_fmt_char(fmt, '"');
}

static int fmt_hex(xxbyte_fmt *fmt, const uint8_t *p, uint32_t n)
{
    uint32_t i;
    int ok = 1;

    for (i = 0; ok && i < n; ++i) {
        ok = xxbyte_fmt_printf(fmt, i ? " %02X" : "%02X", (unsigned)p[i]);
    }
    return ok;
}

static int vba_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    int exact = (fmt->flags & XXBYTE_FORMAT_EXACT) != 0;
    uint32_t op_type = insn->opcode >> 10;
    uint32_t id = insn->id;
    uint32_t suffix_type = op_type;
    uint32_t i;
    int ok = 1;

#define SEP() xxbyte_fmt_char(fmt, ' ')
    if (exact) {
        /* always: "/0x.." marks the exact form for the assembler */
        ok = xxbyte_fmt_printf(fmt, "/0x%02X", (unsigned)op_type);
    } else if (id == XXBYTE_VBA_ID_COERCE || id == XXBYTE_VBA_ID_COERCEVAR || id == XXBYTE_VBA_ID_DEFTYPE) {
        if (op_type < 13) {
            ok = SEP() && xxbyte_fmt_printf(fmt, "(%s)", var_types_long[op_type]);
        } else if (op_type == 17) {
            ok = SEP() && xxbyte_fmt_str(fmt, "(Byte)");
        } else {
            ok = SEP() && xxbyte_fmt_printf(fmt, "(%u)", (unsigned)op_type);
        }
    } else if (id == XXBYTE_VBA_ID_DIM || id == XXBYTE_VBA_ID_DIMIMPLICIT || id == XXBYTE_VBA_ID_TYPE) {
        const char *scope = (op_type & 0x04u) ? "Global" : (op_type & 0x08u) ? "Public" : (op_type & 0x10u) ? "Private" : (op_type & 0x20u) ? "Static" : NULL;
        int is_const = (op_type & 0x01u) && id != XXBYTE_VBA_ID_TYPE;

        if (scope != NULL || is_const) {
            ok = SEP() && xxbyte_fmt_printf(fmt, "(%s%s%s)", scope ? scope : "", scope && is_const ? " " : "", is_const ? "Const" : "");
        }
    } else if (id == XXBYTE_VBA_ID_LITVARSPECIAL) {
        ok = SEP() && xxbyte_fmt_printf(fmt, "(%s)", specials[op_type & 3u]);
    } else if (id == XXBYTE_VBA_ID_ARGSCALL || id == XXBYTE_VBA_ID_ARGSMEMCALL || id == XXBYTE_VBA_ID_ARGSMEMCALLWITH) {
        if (op_type < 16) {
            ok = SEP() && xxbyte_fmt_str(fmt, "(Call)");
        } else {
            suffix_type = op_type - 16;
        }
    } else if (id == XXBYTE_VBA_ID_OPTION) {
        ok = SEP() && xxbyte_fmt_printf(fmt, "(%s)", options[op_type < 6 ? op_type : 0]);
    } else if (id == XXBYTE_VBA_ID_REDIM || id == XXBYTE_VBA_ID_REDIMAS) {
        if (op_type & 16u) {
            ok = SEP() && xxbyte_fmt_str(fmt, "(Preserve)");
        }
    }
    for (i = 0; ok && i < insn->operand_count; ++i) {
        const xxbyte_operand *op = &insn->operands[i];

        if (op->type == XXBYTE_OPERAND_BYTES) {
            const uint8_t *p = insn->code + op->value;
            uint32_t n = op->size;

            if (n == 0 && op->kind != XXBYTE_VBA_KIND_STRING) {
                continue;
            }
            ok = SEP();
            if (exact || op->kind == XXBYTE_VBA_KIND_BYTES) {
                ok = ok && fmt_hex(fmt, p, n);
            } else if (op->kind == XXBYTE_VBA_KIND_STRING) {
                int r = xxbyte_fmt_resolve(fmt, insn, i);

                ok = ok && (r > 0 || (r == 0 && fmt_text(fmt, p, n)));
            } else {
                uint32_t e;

                for (e = 0; ok && e < insn->table_count; ++e) {
                    ok = (e == 0 || xxbyte_fmt_str(fmt, ", ")) && fmt_label(fmt, insn, rd16(insn->mode, p + 2 * e), 0);
                }
            }
            continue;
        }
        if (op->type == XXBYTE_OPERAND_INDEX && op->kind == XXBYTE_VBA_INDEX_IDENTIFIER) {
            if (!exact && id == XXBYTE_VBA_ID_RESUME && op_type > 1) {
                continue; /* Resume with a non-label op type shows no label */
            }
            ok = SEP();
            if (exact) {
                ok = ok && fmt_identifier(fmt, insn, i, 1);
            } else if (id == XXBYTE_VBA_ID_ONERROR && (op_type == 1 || op_type == 2)) {
                ok = ok && xxbyte_fmt_str(fmt, op_type == 1 ? "(Resume Next)" : "(GoTo 0)");
            } else if (id == XXBYTE_VBA_ID_RESUME && op_type == 1) {
                ok = ok && xxbyte_fmt_str(fmt, "(Next)");
            } else {
                int bracket = id != XXBYTE_VBA_ID_RESUME && suffix_type == 32;

                ok = ok && (!bracket || xxbyte_fmt_char(fmt, '[')) && fmt_identifier(fmt, insn, i, 0) && (!bracket || xxbyte_fmt_char(fmt, ']'));
                if (ok && id != XXBYTE_VBA_ID_ONERROR && id != XXBYTE_VBA_ID_RESUME && suffix_type < 14 && type_suffix[suffix_type] != 0) {
                    ok = xxbyte_fmt_char(fmt, type_suffix[suffix_type]);
                }
            }
            continue;
        }
        ok = SEP();
        if (op->type == XXBYTE_OPERAND_IMMEDIATE) {
            if (!exact && (op->flags & XXBYTE_VBA_OPERAND_FLAG_OPEN_MODE)) {
                ok = ok && fmt_open_mode(fmt, (uint32_t)op->value);
            } else {
                ok = ok && xxbyte_fmt_printf(fmt, op->size == 4 ? "0x%08X" : "0x%04X", (unsigned)op->value);
            }
            continue;
        }
        /* indirect-table and object-table offsets */
        if (!exact && op->kind == XXBYTE_VBA_INDEX_VARIABLE && (op_type & 0x20u)) {
            ok = ok && xxbyte_fmt_str(fmt, "(WithEvents) ");
        }
        if (!exact) {
            int r = xxbyte_fmt_resolve(fmt, insn, i);

            if (r != 0) {
                ok = ok && r > 0;
                continue;
            }
        }
        switch (op->kind) {
            case XXBYTE_VBA_INDEX_OBJECT: ok = ok && xxbyte_fmt_printf(fmt, "imp_%04X", (unsigned)op->value); break;
            case XXBYTE_VBA_INDEX_FUNCTION: ok = ok && xxbyte_fmt_printf(fmt, "func_%08X", (unsigned)op->value); break;
            case XXBYTE_VBA_INDEX_VARIABLE:
                ok = ok && xxbyte_fmt_printf(fmt, "var_%08X", (unsigned)op->value);
                break;
            case XXBYTE_VBA_INDEX_RECORD: ok = ok && xxbyte_fmt_printf(fmt, "rec_%08X", (unsigned)op->value); break;
            case XXBYTE_VBA_INDEX_TYPE: ok = ok && xxbyte_fmt_printf(fmt, "type_%08X", (unsigned)op->value); break;
            default: ok = ok && xxbyte_fmt_printf(fmt, "context_%08X", (unsigned)op->value); break;
        }
    }
#undef SEP
    return ok;
}

const xxbyte_family_ops xxbyte_vba_ops = {
    XXBYTE_FAMILY_VBA, XXBYTE_VBA_MODE_DEFAULT, vba_check_mode, vba_decode, NULL, vba_format_operands, vba_unit_size, xxbyte_vba_list_file,
};

#endif
