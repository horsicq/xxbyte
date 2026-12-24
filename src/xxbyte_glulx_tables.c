/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Glulx opcodes, after the Glulx VM specification 3.1.3: the number, the
 * operands in order (L load, S store, B a load that is a branch offset)
 * and the group.
 */

#include "xxbyte_glulx_internal.h"

#if XXBYTE_USE_GLULX

#define G_CALL XXBYTE_GROUP_CALL
#define G_COND XXBYTE_GROUP_CONDITIONAL
#define G_RET (XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP)
#define G_TAIL (XXBYTE_GROUP_CALL | XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP)
#define G_THROW (XXBYTE_GROUP_THROW | XXBYTE_GROUP_STOP)
#define G_JUMP (XXBYTE_GROUP_JUMP | XXBYTE_GROUP_STOP)
#define G_STOP XXBYTE_GROUP_STOP

/* sorted by number */
const xxbyte_gl_op xxbyte_gl_ops[] = {
    {NULL, 0, "", 0},
    {"nop", 0x00, "", 0},
    {"add", 0x10, "LLS", 0},
    {"sub", 0x11, "LLS", 0},
    {"mul", 0x12, "LLS", 0},
    {"div", 0x13, "LLS", 0},
    {"mod", 0x14, "LLS", 0},
    {"neg", 0x15, "LS", 0},
    {"bitand", 0x18, "LLS", 0},
    {"bitor", 0x19, "LLS", 0},
    {"bitxor", 0x1A, "LLS", 0},
    {"bitnot", 0x1B, "LS", 0},
    {"shiftl", 0x1C, "LLS", 0},
    {"sshiftr", 0x1D, "LLS", 0},
    {"ushiftr", 0x1E, "LLS", 0},
    {"jump", 0x20, "B", G_JUMP},
    {"jz", 0x22, "LB", G_COND},
    {"jnz", 0x23, "LB", G_COND},
    {"jeq", 0x24, "LLB", G_COND},
    {"jne", 0x25, "LLB", G_COND},
    {"jlt", 0x26, "LLB", G_COND},
    {"jge", 0x27, "LLB", G_COND},
    {"jgt", 0x28, "LLB", G_COND},
    {"jle", 0x29, "LLB", G_COND},
    {"jltu", 0x2A, "LLB", G_COND},
    {"jgeu", 0x2B, "LLB", G_COND},
    {"jgtu", 0x2C, "LLB", G_COND},
    {"jleu", 0x2D, "LLB", G_COND},
    {"call", 0x30, "LLS", G_CALL},
    {"return", 0x31, "L", G_RET},
    {"catch", 0x32, "SB", XXBYTE_GROUP_JUMP},
    {"throw", 0x33, "LL", G_THROW},
    {"tailcall", 0x34, "LL", G_TAIL},
    {"copy", 0x40, "LS", 0},
    {"copys", 0x41, "LS", 0},
    {"copyb", 0x42, "LS", 0},
    {"sexs", 0x44, "LS", 0},
    {"sexb", 0x45, "LS", 0},
    {"aload", 0x48, "LLS", 0},
    {"aloads", 0x49, "LLS", 0},
    {"aloadb", 0x4A, "LLS", 0},
    {"aloadbit", 0x4B, "LLS", 0},
    {"astore", 0x4C, "LLL", 0},
    {"astores", 0x4D, "LLL", 0},
    {"astoreb", 0x4E, "LLL", 0},
    {"astorebit", 0x4F, "LLL", 0},
    {"stkcount", 0x50, "S", 0},
    {"stkpeek", 0x51, "LS", 0},
    {"stkswap", 0x52, "", 0},
    {"stkroll", 0x53, "LL", 0},
    {"stkcopy", 0x54, "L", 0},
    {"streamchar", 0x70, "L", 0},
    {"streamnum", 0x71, "L", 0},
    {"streamstr", 0x72, "L", 0},
    {"streamunichar", 0x73, "L", 0},
    {"gestalt", 0x100, "LLS", 0},
    {"debugtrap", 0x101, "L", 0},
    {"getmemsize", 0x102, "S", 0},
    {"setmemsize", 0x103, "LS", 0},
    {"jumpabs", 0x104, "L", G_JUMP},
    {"random", 0x110, "LS", 0},
    {"setrandom", 0x111, "L", 0},
    {"quit", 0x120, "", G_STOP},
    {"verify", 0x121, "S", 0},
    {"restart", 0x122, "", G_STOP},
    {"save", 0x123, "LS", 0},
    {"restore", 0x124, "LS", 0},
    {"saveundo", 0x125, "S", 0},
    {"restoreundo", 0x126, "S", 0},
    {"protect", 0x127, "LL", 0},
    {"hasundo", 0x128, "S", 0},
    {"discardundo", 0x129, "", 0},
    {"glk", 0x130, "LLS", 0},
    {"getstringtbl", 0x140, "S", 0},
    {"setstringtbl", 0x141, "L", 0},
    {"getiosys", 0x148, "SS", 0},
    {"setiosys", 0x149, "LL", 0},
    {"linearsearch", 0x150, "LLLLLLLS", 0},
    {"binarysearch", 0x151, "LLLLLLLS", 0},
    {"linkedsearch", 0x152, "LLLLLLS", 0},
    {"callf", 0x160, "LS", G_CALL},
    {"callfi", 0x161, "LLS", G_CALL},
    {"callfii", 0x162, "LLLS", G_CALL},
    {"callfiii", 0x163, "LLLLS", G_CALL},
    {"mzero", 0x170, "LL", 0},
    {"mcopy", 0x171, "LLL", 0},
    {"malloc", 0x178, "LS", 0},
    {"mfree", 0x179, "L", 0},
    {"accelfunc", 0x180, "LL", 0},
    {"accelparam", 0x181, "LL", 0},
    {"numtof", 0x190, "LS", 0},
    {"ftonumz", 0x191, "LS", 0},
    {"ftonumn", 0x192, "LS", 0},
    {"ceil", 0x198, "LS", 0},
    {"floor", 0x199, "LS", 0},
    {"fadd", 0x1A0, "LLS", 0},
    {"fsub", 0x1A1, "LLS", 0},
    {"fmul", 0x1A2, "LLS", 0},
    {"fdiv", 0x1A3, "LLS", 0},
    {"fmod", 0x1A4, "LLSS", 0},
    {"sqrt", 0x1A8, "LS", 0},
    {"exp", 0x1A9, "LS", 0},
    {"log", 0x1AA, "LS", 0},
    {"pow", 0x1AB, "LLS", 0},
    {"sin", 0x1B0, "LS", 0},
    {"cos", 0x1B1, "LS", 0},
    {"tan", 0x1B2, "LS", 0},
    {"asin", 0x1B3, "LS", 0},
    {"acos", 0x1B4, "LS", 0},
    {"atan", 0x1B5, "LS", 0},
    {"atan2", 0x1B6, "LLS", 0},
    {"jfeq", 0x1C0, "LLLB", G_COND},
    {"jfne", 0x1C1, "LLLB", G_COND},
    {"jflt", 0x1C2, "LLB", G_COND},
    {"jfle", 0x1C3, "LLB", G_COND},
    {"jfgt", 0x1C4, "LLB", G_COND},
    {"jfge", 0x1C5, "LLB", G_COND},
    {"jisnan", 0x1C8, "LB", G_COND},
    {"jisinf", 0x1C9, "LB", G_COND},
    {"numtod", 0x200, "LSS", 0},
    {"dtonumz", 0x201, "LLS", 0},
    {"dtonumn", 0x202, "LLS", 0},
    {"ftod", 0x203, "LSS", 0},
    {"dtof", 0x204, "LLS", 0},
    {"dceil", 0x208, "LLSS", 0},
    {"dfloor", 0x209, "LLSS", 0},
    {"dadd", 0x210, "LLLLSS", 0},
    {"dsub", 0x211, "LLLLSS", 0},
    {"dmul", 0x212, "LLLLSS", 0},
    {"ddiv", 0x213, "LLLLSS", 0},
    {"dmodr", 0x214, "LLLLSS", 0},
    {"dmodq", 0x215, "LLLLSS", 0},
    {"dsqrt", 0x218, "LLSS", 0},
    {"dexp", 0x219, "LLSS", 0},
    {"dlog", 0x21A, "LLSS", 0},
    {"dpow", 0x21B, "LLLLSS", 0},
    {"dsin", 0x220, "LLSS", 0},
    {"dcos", 0x221, "LLSS", 0},
    {"dtan", 0x222, "LLSS", 0},
    {"dasin", 0x223, "LLSS", 0},
    {"dacos", 0x224, "LLSS", 0},
    {"datan", 0x225, "LLSS", 0},
    {"datan2", 0x226, "LLLLSS", 0},
    {"jdeq", 0x230, "LLLLLLB", G_COND},
    {"jdne", 0x231, "LLLLLLB", G_COND},
    {"jdlt", 0x232, "LLLLB", G_COND},
    {"jdle", 0x233, "LLLLB", G_COND},
    {"jdgt", 0x234, "LLLLB", G_COND},
    {"jdge", 0x235, "LLLLB", G_COND},
    {"jdisnan", 0x238, "LLB", G_COND},
    {"jdisinf", 0x239, "LLB", G_COND},
};

const uint32_t xxbyte_gl_op_count = (uint32_t)(sizeof(xxbyte_gl_ops) / sizeof(xxbyte_gl_ops[0])) - 1u;

uint32_t xxbyte_gl_lookup(uint32_t number)
{
    uint32_t lo = 1, hi = xxbyte_gl_op_count;
    while (lo <= hi) {
        uint32_t mid = lo + (hi - lo) / 2u;
        if (xxbyte_gl_ops[mid].number == number) return mid;
        if (xxbyte_gl_ops[mid].number < number) lo = mid + 1u;
        else hi = mid - 1u;
    }
    return 0;
}

#endif
