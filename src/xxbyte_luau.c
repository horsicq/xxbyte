/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Luau bytecode instructions (see include/xxbyte/xxbyte_luau.h). The opcode
 * numbers, field layouts and text follow Luau's Common/include/Luau/
 * Bytecode.h and BytecodeBuilder::dumpInstruction (MIT), read for facts.
 */

#include "xxbyte_luau_internal.h"

#if XXBYTE_USE_LUAU

#define G_J (XXBYTE_GROUP_JUMP | XXBYTE_GROUP_STOP)
#define G_C XXBYTE_GROUP_CONDITIONAL
#define G_FC (XXBYTE_GROUP_CALL | XXBYTE_GROUP_CONDITIONAL)

typedef struct luau_op {
    const char *name;
    const char *syntax;
    uint8_t words;
    uint8_t min_version;
    uint16_t group;
} luau_op;

/* Index = opcode. */
static const luau_op luau_ops[XXBYTE_LUAU_OP_COUNT] = {
    {"NOP", "", 1, 3, 0},
    {"BREAK", "", 1, 3, 0},
    {"LOADNIL", "a", 1, 3, 0},
    {"LOADB", "aBl", 1, 3, 0},
    {"LOADN", "aD", 1, 3, 0},
    {"LOADK", "ak", 1, 3, 0},
    {"MOVE", "ab", 1, 3, 0},
    {"GETGLOBAL", "aq@", 2, 3, 0},
    {"SETGLOBAL", "aq@", 2, 3, 0},
    {"GETUPVAL", "au", 1, 3, 0},
    {"SETUPVAL", "au", 1, 3, 0},
    {"CLOSEUPVALS", "a", 1, 3, 0},
    {"GETIMPORT", "ag", 2, 3, 0},
    {"GETTABLE", "abc", 1, 3, 0},
    {"SETTABLE", "abc", 1, 3, 0},
    {"GETTABLEKS", "abq@", 2, 3, 0},
    {"SETTABLEKS", "abq@", 2, 3, 0},
    {"GETTABLEN", "ab3", 1, 3, 0},
    {"SETTABLEN", "ab3", 1, 3, 0},
    {"NEWCLOSURE", "ap", 1, 3, 0},
    {"NAMECALL", "abq@", 2, 3, 0},
    {"CALL", "a12", 1, 3, XXBYTE_GROUP_CALL},
    {"RETURN", "a1", 1, 3, XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP},
    {"JUMP", "L", 1, 3, G_J},
    {"JUMPBACK", "L", 1, 3, G_J},
    {"JUMPIF", "aL", 1, 3, G_C},
    {"JUMPIFNOT", "aL", 1, 3, G_C},
    {"JUMPIFEQ", "axL", 2, 3, G_C},
    {"JUMPIFLE", "axL", 2, 3, G_C},
    {"JUMPIFLT", "axL", 2, 3, G_C},
    {"JUMPIFNOTEQ", "axL", 2, 3, G_C},
    {"JUMPIFNOTLE", "axL", 2, 3, G_C},
    {"JUMPIFNOTLT", "axL", 2, 3, G_C},
    {"ADD", "abc", 1, 3, 0},
    {"SUB", "abc", 1, 3, 0},
    {"MUL", "abc", 1, 3, 0},
    {"DIV", "abc", 1, 3, 0},
    {"MOD", "abc", 1, 3, 0},
    {"POW", "abc", 1, 3, 0},
    {"ADDK", "abK", 1, 3, 0},
    {"SUBK", "abK", 1, 3, 0},
    {"MULK", "abK", 1, 3, 0},
    {"DIVK", "abK", 1, 3, 0},
    {"MODK", "abK", 1, 3, 0},
    {"POWK", "abK", 1, 3, 0},
    {"AND", "abc", 1, 3, 0},
    {"OR", "abc", 1, 3, 0},
    {"ANDK", "abK", 1, 3, 0},
    {"ORK", "abK", 1, 3, 0},
    {"CONCAT", "abc", 1, 3, 0},
    {"NOT", "ab", 1, 3, 0},
    {"MINUS", "ab", 1, 3, 0},
    {"LENGTH", "ab", 1, 3, 0},
    {"NEWTABLE", "anN", 2, 3, 0},
    {"DUPTABLE", "aD", 1, 3, 0},
    {"SETLIST", "ab2s", 2, 3, 0},
    {"FORNPREP", "aL", 1, 3, G_C},
    {"FORNLOOP", "aL", 1, 3, G_C},
    {"FORGLOOP", "aLf", 2, 3, G_C},
    {"FORGPREP_INEXT", "aL", 1, 3, G_J},
    {"FASTCALL3", "AbyzL", 2, 6, G_FC},
    {"FORGPREP_NEXT", "aL", 1, 3, G_J},
    {"NATIVECALL", "", 1, 3, 0},
    {"GETVARARGS", "a1", 1, 3, 0},
    {"DUPCLOSURE", "ak", 1, 3, 0},
    {"PREPVARARGS", "A", 1, 3, 0},
    {"LOADKX", "aq", 2, 3, 0},
    {"JUMPX", "L", 1, 3, G_J},
    {"FASTCALL", "AL", 1, 3, G_FC},
    {"COVERAGE", "H", 1, 3, 0},
    {"CAPTURE", "T", 1, 3, 0},
    {"SUBRK", "ajc", 1, 5, 0},
    {"DIVRK", "ajc", 1, 5, 0},
    {"FASTCALL1", "AbL", 1, 3, G_FC},
    {"FASTCALL2", "AbxL", 2, 3, G_FC},
    {"FASTCALL2K", "AbqL", 2, 3, G_FC},
    {"FORGPREP", "aL", 1, 3, G_J},
    {"JUMPXEQKNIL", "aL!", 2, 3, G_C},
    {"JUMPXEQKB", "aoL!", 2, 3, G_C},
    {"JUMPXEQKN", "aQL!", 2, 3, G_C},
    {"JUMPXEQKS", "aQL!", 2, 3, G_C},
    {"IDIV", "abc", 1, 4, 0},
    {"IDIVK", "abK", 1, 4, 0},
    {"GETUDATAKS", "abw@", 2, 9, 0},
    {"SETUDATAKS", "abw@", 2, 9, 0},
    {"NAMECALLUDATA", "abw@", 2, 9, 0},
    {"NEWCLASSMEMBER", "M", 2, 10, 0},
    {"CALLFB", "a12s", 2, 11, XXBYTE_GROUP_CALL},
    {"CMPPROTO", "ahL", 2, 11, G_C},
    {"FASTPCALL", "FL#", 1, 14, G_FC},
    {"NEWCLASS", "X", 2, 100, 0},
    {"CONSTRUCT", "abZ", 2, 100, 0},
    {"FINCONSTRUCT", "aL", 1, 100, G_C},
    {"GETPRIVATEFIELD", "abvG", 2, 100, 0},
    {"SETPRIVATEFIELD", "abvS", 2, 100, 0},
};

static int luau_mode_ok(uint32_t mode)
{
    return (mode >= XXBYTE_LUAU_MODE_MIN && mode <= XXBYTE_LUAU_MODE_MAX) || mode == XXBYTE_LUAU_MODE_CLASSES;
}

static int luau_op_ok(uint32_t mode, uint32_t op)
{
    return luau_mode_ok(mode) && op < XXBYTE_LUAU_OP_COUNT && luau_ops[op].min_version <= mode;
}

static int luau_fastcall(uint32_t op)
{
    return op == XXBYTE_LUAU_OP_FASTCALL || op == XXBYTE_LUAU_OP_FASTCALL1 || op == XXBYTE_LUAU_OP_FASTCALL2 || op == XXBYTE_LUAU_OP_FASTCALL2K ||
           op == XXBYTE_LUAU_OP_FASTCALL3 || op == XXBYTE_LUAU_OP_FASTPCALL || op == XXBYTE_LUAU_OP_FINCONSTRUCT;
}

static int luau_annotated(const char *syntax)
{
    for (; *syntax; ++syntax) {
        if (strchr("kKjqQwgMX", *syntax) != NULL) return 1;
    }
    return 0;
}

static void luau_masks(uint32_t op, const char *s, uint32_t *word_mask, uint32_t *aux_mask)
{
    uint32_t w = 0xFFu, x = 0;
    for (; *s; ++s) {
        switch (*s) {
            case 'a': case 'A': case 'F': w |= 0xFF00u; break;
            case 'b': case 'B': case 'u': case 'j': case '1': case 'n': case '#': w |= 0xFF0000u; break;
            case 'c': case 'K': case 'v': case '2': case '3': case '@': case 'l': w |= 0xFF000000u; break;
            case 'k': case 'p': case 'D': w |= 0xFFFF0000u; break;
            case 'g': w |= 0xFFFF0000u; x = 0xFFFFFFFFu; break;
            case 'H': w |= 0xFFFFFF00u; break;
            case 'T': w |= 0xFFFF00u; break;
            case 'M': case 'X': w |= 0xFFFFFF00u; x = 0xFFFFFFFFu; break;
            case 'L':
                if (luau_fastcall(op)) w |= 0xFF000000u;
                else if (op == XXBYTE_LUAU_OP_JUMPX) w |= 0xFFFFFF00u;
                else w |= 0xFFFF0000u;
                break;
            case 'x': case 'q': case 'N': case 's': case 'h': case 'Z': x = 0xFFFFFFFFu; break;
            case 'y': x |= 0xFFu; break;
            case 'z': x |= 0xFF00u; break;
            case 'Q': x |= 0xFFFFFFu; break;
            case 'w': x |= 0xFFFFu; break;
            case 'f': x |= 0x800000FFu; break;
            case 'o': x |= 1u; break;
            case '!': x |= 0x80000000u; break;
            case 'G': x |= 0x3FFu; break;
            case 'S': x |= 0xFFu; break;
            default: break;
        }
    }
    *word_mask = w;
    *aux_mask = x;
}

int xxbyte_luau_opcode_info_get(uint32_t mode, uint32_t opcode, xxbyte_luau_opcode_info *info)
{
    if (!luau_op_ok(mode, opcode)) return 0;
    if (info != NULL) {
        const luau_op *o = &luau_ops[opcode];
        info->name = o->name;
        info->syntax = o->syntax;
        info->opcode = opcode;
        info->words = o->words;
        info->min_version = o->min_version;
        luau_masks(opcode, o->syntax, &info->word_mask, &info->aux_mask);
        info->annotated = luau_annotated(o->syntax);
    }
    return 1;
}

static int luau_ieq(const char *a, const char *b)
{
    for (; *a && *b; ++a, ++b) {
        char x = *a, y = *b;
        if (x >= 'a' && x <= 'z') x = (char)(x - 'a' + 'A');
        if (y >= 'a' && y <= 'z') y = (char)(y - 'a' + 'A');
        if (x != y) return 0;
    }
    return *a == *b;
}

int32_t xxbyte_luau_opcode_from_name(uint32_t mode, const char *name)
{
    uint32_t i;
    if (name == NULL) return -1;
    for (i = 0; i < XXBYTE_LUAU_OP_COUNT; ++i) {
        if (luau_op_ok(mode, i) && luau_ieq(luau_ops[i].name, name)) return (int32_t)i;
    }
    return -1;
}

uint32_t xxbyte_luau_string_hash(const uint8_t *data, size_t size)
{
    uint32_t h = (uint32_t)size;
    size_t i;
    for (i = size; i > 0; --i) h ^= (h << 5) + (h >> 2) + data[i - 1];
    return h;
}

static int luau_hex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

int xxbyte_luau_annotation_string(const char *text, size_t length, uint8_t *out, size_t capacity, size_t *size)
{
    size_t i, n = 0;
    int escaped = 0;
    if (size != NULL) *size = 0;
    if (text == NULL || length < 2 || text[0] != '\'' || text[length - 1] != '\'') return 0;
    /* luau escapes only bytes below 0x20 (\x00-\x1F), and only in strings
     * that have one, so a \x0H or \x1H means the escaped form */
    for (i = 1; i + 3 < length; ++i) {
        if (text[i] == '\\' && text[i + 1] == 'x' && (text[i + 2] == '0' || text[i + 2] == '1') && luau_hex(text[i + 3]) >= 0) {
            escaped = 1;
            break;
        }
    }
    for (i = 1; i + 1 < length;) {
        uint8_t c = (uint8_t)text[i];
        if (escaped && c == '\\' && i + 4 < length && text[i + 1] == 'x' && luau_hex(text[i + 2]) >= 0 && luau_hex(text[i + 3]) >= 0 &&
            luau_hex(text[i + 2]) * 16 + luau_hex(text[i + 3]) < 0x20) {
            c = (uint8_t)(luau_hex(text[i + 2]) * 16 + luau_hex(text[i + 3]));
            i += 4;
        } else {
            ++i;
        }
        if (n < capacity && out != NULL) out[n] = c;
        ++n;
    }
    /* 32 characters or more print cut with "..." */
    if (n >= 32) return 0;
    if (size != NULL) *size = n;
    return n <= capacity;
}

/* ---- decode ---- */

static void luau_add(xxbyte_instruction *insn, uint8_t type, uint8_t kind, uint16_t flags, uint32_t size, int64_t value, uint64_t extra)
{
    xxbyte_operand *o;
    if (insn->operand_count >= XXBYTE_MAX_OPERANDS) return;
    o = &insn->operands[insn->operand_count++];
    o->type = type;
    o->kind = kind;
    o->flags = flags;
    o->size = size;
    o->value = value;
    o->extra = extra;
}

#define ADD_REG(v, fl) luau_add(insn, XXBYTE_OPERAND_REGISTER, 0, (uint16_t)(fl), 1, (int64_t)(v), (uint64_t)(v))
#define ADD_IDX(k, v, fl, sz) luau_add(insn, XXBYTE_OPERAND_INDEX, (uint8_t)(k), (uint16_t)(fl), sz, (int64_t)(v), (uint64_t)(uint32_t)(v))
#define ADD_IMM(v, fl, sz, raw) luau_add(insn, XXBYTE_OPERAND_IMMEDIATE, 0, (uint16_t)(fl), sz, (int64_t)(v), (uint64_t)(raw))

static xxbyte_status luau_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    uint32_t w, aux = 0, op, A, B, C;
    int32_t D, E;
    const luau_op *o;
    const char *s;
    int64_t implicit = -1;
    (void)context;
    if (code_size < 4) return XXBYTE_STATUS_TRUNCATED;
    w = (uint32_t)code[0] | ((uint32_t)code[1] << 8) | ((uint32_t)code[2] << 16) | ((uint32_t)code[3] << 24);
    op = w & 0xFFu;
    if (!luau_op_ok(mode, op)) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    o = &luau_ops[op];
    A = (w >> 8) & 0xFFu;
    B = (w >> 16) & 0xFFu;
    C = w >> 24;
    D = (int32_t)w >> 16;
    E = (int32_t)w >> 8;
    if (o->words == 2) {
        if (code_size < 8) return XXBYTE_STATUS_TRUNCATED;
        aux = (uint32_t)code[4] | ((uint32_t)code[5] << 8) | ((uint32_t)code[6] << 16) | ((uint32_t)code[7] << 24);
    }
    if ((op == XXBYTE_LUAU_OP_CAPTURE && A > 2) || (op == XXBYTE_LUAU_OP_FASTPCALL && A > 1) || (op == XXBYTE_LUAU_OP_NEWCLASSMEMBER && B > 1) ||
        (op == XXBYTE_LUAU_OP_NEWTABLE && B > 32)) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    insn->size = 4u * o->words;
    insn->opcode = op;
    insn->id = op + 1u;
    insn->mnemonic = o->name;
    insn->group = o->group;
    if (op == XXBYTE_LUAU_OP_LOADB && C != 0) insn->group = G_J;
    for (s = o->syntax; *s; ++s) {
        switch (*s) {
            case 'a': ADD_REG(A, 0); break;
            case 'b': ADD_REG(B, 0); break;
            case 'c': ADD_REG(C, 0); break;
            case 'x': luau_add(insn, XXBYTE_OPERAND_REGISTER, 0, XXBYTE_LUAU_OPERAND_FLAG_AUX | XXBYTE_OPERAND_FLAG_SIGNED, 4, (int32_t)aux, aux); break;
            case 'y': luau_add(insn, XXBYTE_OPERAND_REGISTER, 0, XXBYTE_LUAU_OPERAND_FLAG_AUX, 1, aux & 0xFFu, aux & 0xFFu); break;
            case 'z': luau_add(insn, XXBYTE_OPERAND_REGISTER, 0, XXBYTE_LUAU_OPERAND_FLAG_AUX, 1, (aux >> 8) & 0xFFu, (aux >> 8) & 0xFFu); break;
            case 'u': ADD_IDX(XXBYTE_INDEX_UPVALUE, B, 0, 1); break;
            case 'v': ADD_IDX(XXBYTE_INDEX_UPVALUE, C, 0, 1); break;
            case 'k': luau_add(insn, XXBYTE_OPERAND_INDEX, XXBYTE_INDEX_CONSTANT, XXBYTE_OPERAND_FLAG_SIGNED, 2, D, (uint16_t)D); break;
            case 'K': ADD_IDX(XXBYTE_INDEX_CONSTANT, C, 0, 1); break;
            case 'j': ADD_IDX(XXBYTE_INDEX_CONSTANT, B, 0, 1); break;
            case 'q': luau_add(insn, XXBYTE_OPERAND_INDEX, XXBYTE_INDEX_CONSTANT, XXBYTE_LUAU_OPERAND_FLAG_AUX | XXBYTE_OPERAND_FLAG_SIGNED, 4, (int32_t)aux, aux); break;
            case 'Q': ADD_IDX(XXBYTE_INDEX_CONSTANT, aux & 0xFFFFFFu, XXBYTE_LUAU_OPERAND_FLAG_AUX, 3); break;
            case 'w': ADD_IDX(XXBYTE_INDEX_CONSTANT, aux & 0xFFFFu, XXBYTE_LUAU_OPERAND_FLAG_AUX, 2); break;
            case 'p': luau_add(insn, XXBYTE_OPERAND_INDEX, XXBYTE_INDEX_FUNCTION, XXBYTE_OPERAND_FLAG_SIGNED, 2, D, (uint16_t)D); break;
            case 'g': {
                uint32_t count = aux >> 30, canon = aux & 0xC0000000u;
                if (count > 0) canon |= aux & (1023u << 20);
                if (count > 1) canon |= aux & (1023u << 10);
                if (count > 2) canon |= aux & 1023u;
                luau_add(insn, XXBYTE_OPERAND_INDEX, XXBYTE_INDEX_CONSTANT, XXBYTE_OPERAND_FLAG_SIGNED, 2, D, (uint16_t)D);
                ADD_IMM(canon, XXBYTE_LUAU_OPERAND_FLAG_AUX | XXBYTE_LUAU_OPERAND_FLAG_IMPORT, 4, aux);
                break;
            }
            case 'A': case 'F': ADD_IMM(A, 0, 1, A); break;
            case 'B': ADD_IMM(B, 0, 1, B); break;
            case 'D': ADD_IMM(D, XXBYTE_OPERAND_FLAG_SIGNED, 2, (uint16_t)D); break;
            case '1': ADD_IMM((int32_t)B - 1, XXBYTE_OPERAND_FLAG_SIGNED, 1, B); break;
            case '2': ADD_IMM((int32_t)C - 1, XXBYTE_OPERAND_FLAG_SIGNED, 1, C); break;
            case '3': ADD_IMM(C + 1u, 0, 1, C); break;
            case 'n': ADD_IMM(B == 0 ? 0 : (int64_t)(int32_t)(UINT32_C(1) << (B - 1)), XXBYTE_OPERAND_FLAG_SIGNED, 1, B); break;
            case 'N': case 's': case 'h': case 'Z': ADD_IMM((int32_t)aux, XXBYTE_LUAU_OPERAND_FLAG_AUX | XXBYTE_OPERAND_FLAG_SIGNED, 4, aux); break;
            case 'f':
                ADD_IMM(aux & 0xFFu, XXBYTE_LUAU_OPERAND_FLAG_AUX, 1, aux & 0xFFu);
                ADD_IMM(aux >> 31, XXBYTE_LUAU_OPERAND_FLAG_AUX, 1, aux >> 31);
                break;
            case 'o': ADD_IMM(aux & 1u, XXBYTE_LUAU_OPERAND_FLAG_AUX, 1, aux & 1u); break;
            case '!': ADD_IMM(aux >> 31, XXBYTE_LUAU_OPERAND_FLAG_AUX, 1, aux >> 31); break;
            case 'l':
                ADD_IMM(C, 0, 1, C);
                if (C != 0) implicit = (int64_t)address + 4 * (1 + (int64_t)C);
                break;
            case 'L': {
                int64_t target;
                if (luau_fastcall(op)) target = (int64_t)address + 4 * (2 + (int64_t)C);
                else if (op == XXBYTE_LUAU_OP_JUMPX) target = (int64_t)address + 4 * (1 + (int64_t)E);
                else target = (int64_t)address + 4 * (1 + (int64_t)D);
                luau_add(insn, XXBYTE_OPERAND_BRANCH, 0, 0, op == XXBYTE_LUAU_OP_JUMPX ? 3 : luau_fastcall(op) ? 1 : 2, target,
                         op == XXBYTE_LUAU_OP_JUMPX ? (uint64_t)(uint32_t)E : luau_fastcall(op) ? C : (uint64_t)(uint16_t)D);
                break;
            }
            case 'T':
                ADD_IMM(A, 0, 1, A);
                if (A == 2) ADD_IDX(XXBYTE_INDEX_UPVALUE, B, 0, 1);
                else ADD_REG(B, 0);
                break;
            case '@': ADD_IMM(C, XXBYTE_LUAU_OPERAND_FLAG_EXTRA, 1, C); break;
            case '#': ADD_IMM(B, XXBYTE_LUAU_OPERAND_FLAG_EXTRA, 1, B); break;
            case 'H': ADD_IMM((uint32_t)E & 0xFFFFFFu, XXBYTE_LUAU_OPERAND_FLAG_EXTRA, 3, (uint32_t)E & 0xFFFFFFu); break;
            case 'M':
                ADD_REG(A, 0);
                ADD_REG(C, 0);
                ADD_IMM(B, 0, 1, B);
                if (B == 1) ADD_IMM(aux & 0xFFu, XXBYTE_LUAU_OPERAND_FLAG_AUX, 1, aux & 0xFFu);
                else ADD_IDX(XXBYTE_INDEX_CONSTANT, (int32_t)aux, XXBYTE_LUAU_OPERAND_FLAG_AUX | XXBYTE_OPERAND_FLAG_SIGNED, 4);
                break;
            case 'X':
                ADD_REG(A, 0);
                if (B == 0xFFu) ADD_IMM(B, 0, 1, B);
                else ADD_REG(B, 0);
                ADD_IDX(XXBYTE_INDEX_CONSTANT, (int32_t)aux, XXBYTE_LUAU_OPERAND_FLAG_AUX | XXBYTE_OPERAND_FLAG_SIGNED, 4);
                ADD_IMM(C, 0, 1, C);
                break;
            case 'G':
                ADD_IMM(aux & 0xFFu, XXBYTE_LUAU_OPERAND_FLAG_AUX, 1, aux & 0xFFu);
                ADD_IMM((aux >> 8) & 1u, XXBYTE_LUAU_OPERAND_FLAG_AUX, 1, (aux >> 8) & 1u);
                ADD_IMM((aux >> 9) & 1u, XXBYTE_LUAU_OPERAND_FLAG_AUX, 1, (aux >> 9) & 1u);
                break;
            case 'S': ADD_IMM(aux & 0xFFu, XXBYTE_LUAU_OPERAND_FLAG_AUX, 1, aux & 0xFFu); break;
            default: return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
    }
    if (implicit >= 0) luau_add(insn, XXBYTE_OPERAND_BRANCH, 0, XXBYTE_OPERAND_FLAG_IMPLICIT, 0, implicit, C);
    return XXBYTE_STATUS_OK;
}

/* ---- text ---- */

static int luau_hex_target(xx_buf_t *out, int64_t target)
{
    if (target < 0) return xx_buf_appendf(out, "-0x%llx", (unsigned long long)(-(target + 1)) + 1ull);
    return xx_buf_appendf(out, "0x%llx", (unsigned long long)target);
}

/* The annotation operand: the one INDEX _CONSTANT or IMPORT operand. */
static int luau_annotation_index(const xxbyte_instruction *insn)
{
    uint32_t i;
    for (i = 0; i < insn->operand_count; ++i) {
        const xxbyte_operand *o = &insn->operands[i];
        if ((o->type == XXBYTE_OPERAND_INDEX && o->kind == XXBYTE_INDEX_CONSTANT) || (o->flags & XXBYTE_LUAU_OPERAND_FLAG_IMPORT) != 0) {
            if (insn->opcode == XXBYTE_LUAU_OP_GETIMPORT && (o->flags & XXBYTE_LUAU_OPERAND_FLAG_IMPORT) == 0) continue;
            return (int)i;
        }
    }
    return -1;
}

static int luau_default_annotation(const xxbyte_instruction *insn, int index, xx_buf_t *out)
{
    const xxbyte_operand *o = &insn->operands[index];
    if (insn->opcode == XXBYTE_LUAU_OP_GETIMPORT) {
        uint32_t aux = (uint32_t)o->value, count = aux >> 30;
        xx_buf_append_char(out, '[');
        if (count > 0) xx_buf_appendf(out, "K%u", (unsigned)((aux >> 20) & 1023u));
        if (count > 1) xx_buf_appendf(out, ".K%u", (unsigned)((aux >> 10) & 1023u));
        if (count > 2) xx_buf_appendf(out, ".K%u", (unsigned)(aux & 1023u));
        return xx_buf_append_char(out, ']');
    }
    if (insn->opcode == XXBYTE_LUAU_OP_NEWCLASSMEMBER) return xx_buf_appendf(out, "[K%d]", (int)o->value);
    return 1;
}

int xxbyte_luau_format_text(const xxbyte_instruction *insn, xx_buf_t *out, const luau_text_hooks *hooks)
{
    const luau_op *o;
    const char *s;
    uint32_t i = 0;
    int ann = luau_annotation_index(insn);
    int ann_start = 0;
    size_t ann_end = 0;
    int have_ann = 0;
    xx_buf_t ann_text;
    int ok = 1;

    if (insn->opcode >= XXBYTE_LUAU_OP_COUNT) return 0;
    o = &luau_ops[insn->opcode];
    xx_buf_init(&ann_text);
    /* the annotation text first: the slot extra depends on it */
    if (ann >= 0) {
        if (hooks != NULL && hooks->annotation != NULL && hooks->annotation(hooks->context, insn, (uint32_t)ann, &ann_text)) {
            have_ann = 1;
        } else {
            xx_buf_clear(&ann_text);
            luau_default_annotation(insn, ann, &ann_text);
            /* the default text has its own brackets */
            have_ann = ann_text.size != 0;
            ann_start = have_ann;
        }
    }
    ann_end = ann_text.size;

#define V(n) (insn->operands[(n)].value)
#define SEP() xx_buf_append_char(out, ' ')
#define PUT_ANN()                                                                     \
    do {                                                                              \
        if (have_ann) {                                                               \
            SEP();                                                                    \
            if (ann_start) xx_buf_append(out, ann_text.data, ann_end);                \
            else {                                                                    \
                xx_buf_append_char(out, '[');                                         \
                if (ann_end) xx_buf_append(out, ann_text.data, ann_end);              \
                xx_buf_append_char(out, ']');                                         \
            }                                                                         \
        }                                                                             \
    } while (0)

    for (s = o->syntax; *s && ok; ++s) {
        switch (*s) {
            case 'a': case 'b': case 'c': case 'x': case 'y': case 'z':
                SEP();
                xx_buf_appendf(out, "R%d", (int)V(i));
                ++i;
                break;
            case 'u': case 'v':
                SEP();
                xx_buf_appendf(out, "U%d", (int)V(i));
                ++i;
                break;
            case 'k': case 'K': case 'q': case 'Q': case 'w':
                SEP();
                xx_buf_appendf(out, "K%d", (int)V(i));
                ++i;
                break;
            case 'j':
                SEP();
                xx_buf_appendf(out, "K%d", (int)V(i));
                ++i;
                PUT_ANN();
                have_ann = 0;
                break;
            case 'p':
                SEP();
                xx_buf_appendf(out, "P%d", (int)V(i));
                ++i;
                break;
            case 'g':
                SEP();
                xx_buf_appendf(out, "%d", (int)V(i));
                i += 2;
                break;
            case 'A': case 'B': case 'D': case '1': case '2': case '3': case 'n': case 'N': case 'o':
                SEP();
                xx_buf_appendf(out, "%d", (int)V(i));
                ++i;
                break;
            case 's':
                SEP();
                xx_buf_appendf(out, "[%d]", (int)V(i));
                ++i;
                break;
            case 'h':
                SEP();
                xx_buf_appendf(out, "#%d", (int)V(i));
                ++i;
                break;
            case 'f':
                SEP();
                xx_buf_appendf(out, "%d", (int)V(i));
                if (V(i + 1)) xx_buf_append_str(out, " [inext]");
                i += 2;
                break;
            case '!':
                if (V(i)) xx_buf_append_str(out, " NOT");
                ++i;
                break;
            case 'l':
                if (V(i)) {
                    SEP();
                    xx_buf_appendf(out, "+%d", (int)V(i));
                }
                ++i;
                break;
            case 'L':
                SEP();
                if (hooks == NULL || hooks->label == NULL || !hooks->label(hooks->context, insn, i, out)) luau_hex_target(out, V(i));
                ++i;
                break;
            case 'T':
                SEP();
                xx_buf_append_str(out, V(i) == 2 ? "UPVAL U" : V(i) == 1 ? "REF R" : "VAL R");
                xx_buf_appendf(out, "%d", (int)V(i + 1));
                i += 2;
                break;
            case 'F':
                SEP();
                xx_buf_append_str(out, V(i) == 0 ? "pcall" : "xpcall");
                ++i;
                break;
            case 'M':
                SEP();
                xx_buf_appendf(out, "R%d R%d", (int)V(i), (int)V(i + 1));
                if (V(i + 2) == 1) {
                    xx_buf_appendf(out, " %d [private]", (int)V(i + 3));
                } else {
                    xx_buf_append_str(out, " [public]");
                }
                i += 4;
                break;
            case 'X':
                SEP();
                xx_buf_appendf(out, "R%d ", (int)V(i));
                if (insn->operands[i + 1].type == XXBYTE_OPERAND_IMMEDIATE) xx_buf_append_str(out, "no_base");
                else xx_buf_appendf(out, "R%d", (int)V(i + 1));
                xx_buf_appendf(out, " K%d %d", (int)V(i + 2), (int)V(i + 3));
                i += 4;
                break;
            case 'Z':
                SEP();
                xx_buf_appendf(out, "slot %d", (int)V(i));
                ++i;
                break;
            case 'G':
                SEP();
                xx_buf_appendf(out, "%d [%s]%s", (int)V(i), V(i + 1) ? "static" : "instance", V(i + 2) ? " [namecall]" : "");
                i += 3;
                break;
            case 'S':
                SEP();
                xx_buf_appendf(out, "%d", (int)V(i));
                ++i;
                break;
            case '@': case '#': case 'H':
                break; /* extras: after the annotation */
            default:
                ok = 0;
                break;
        }
    }
    PUT_ANN();
    /* extras */
    i = 0;
    for (i = 0; i < insn->operand_count; ++i) {
        const xxbyte_operand *op = &insn->operands[i];
        if ((op->flags & XXBYTE_LUAU_OPERAND_FLAG_EXTRA) == 0) continue;
        if (insn->opcode == XXBYTE_LUAU_OP_FASTPCALL) {
            if (op->value != 0) xx_buf_appendf(out, " args=%d", (int)op->value);
        } else if (insn->opcode == XXBYTE_LUAU_OP_COVERAGE) {
            if (op->value != 0) xx_buf_appendf(out, " hits=%d", (int)op->value);
        } else {
            uint32_t expected = 0;
            uint8_t str[32];
            size_t n = 0;
            int known = hooks != NULL && hooks->slot != NULL ? hooks->slot(hooks->context, insn) : -1;
            if (known >= 0) expected = (uint32_t)known;
            else if (ann_end != 0 && !ann_start && xxbyte_luau_annotation_string(ann_text.data, ann_end, str, sizeof(str), &n)) {
                expected = xxbyte_luau_string_hash(str, n) & 0xFFu;
            }
            if ((uint32_t)op->value != expected) xx_buf_appendf(out, " slot=%d", (int)op->value);
        }
    }
#undef V
#undef SEP
#undef PUT_ANN
    xx_buf_free(&ann_text);
    return ok && xx_buf_ok(out);
}

typedef struct luau_resolver_hooks {
    xxbyte_fmt *fmt;
} luau_resolver_hooks;

static int luau_res_annotation(void *context, const xxbyte_instruction *insn, uint32_t index, xx_buf_t *out)
{
    xxbyte_fmt *fmt = (xxbyte_fmt *)context;
    xxbyte_fmt tmp = *fmt;
    tmp.out = out;
    return xxbyte_fmt_resolve(&tmp, insn, index) > 0;
}

static int luau_res_label(void *context, const xxbyte_instruction *insn, uint32_t index, xx_buf_t *out)
{
    xxbyte_fmt *fmt = (xxbyte_fmt *)context;
    xxbyte_fmt tmp = *fmt;
    tmp.out = out;
    return xxbyte_fmt_resolve(&tmp, insn, index) > 0;
}

static int luau_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    luau_text_hooks hooks;
    hooks.annotation = luau_res_annotation;
    hooks.label = luau_res_label;
    hooks.slot = NULL;
    hooks.context = fmt;
    return xxbyte_luau_format_text(insn, fmt->out, fmt->resolver != NULL ? &hooks : NULL);
}

static xxbyte_status luau_check_mode(uint32_t mode)
{
    return luau_mode_ok(mode) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static size_t luau_unit_size(uint32_t mode)
{
    (void)mode;
    return 4;
}

const xxbyte_family_ops xxbyte_luau_ops = {
    XXBYTE_FAMILY_LUAU, XXBYTE_LUAU_MODE_DEFAULT, luau_check_mode, luau_decode, NULL, luau_format_operands, luau_unit_size, xxbyte_luau_list_file,
};

#endif
