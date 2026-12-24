/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Classic BPF (BSD bpf, Linux socket filters and seccomp): 8-byte
 * instructions, printed as libpcap's bpf_image ("tcpdump -d") prints them.
 * The opcode set and the text were taken from running libpcap 1.11 as a
 * black box over every 16-bit code (tools/cbpf/cbpf_pcap_diff.py); the
 * field layout is struct bpf_insn of the BSD bpf(4) manual page.
 */

#include "xxbyte_cbpf_internal.h"

#if XXBYTE_USE_CBPF

enum {
    K_IMM = 1,  /* #0x%x */
    K_ABS,      /* [k] */
    K_IND,      /* [x + k] */
    K_MEM,      /* M[k] */
    K_LEN,      /* #pktlen */
    K_MSH,      /* 4*([k]&0xf) */
    K_ALU_DEC,  /* #%d */
    K_ALU_HEX,  /* #0x%x */
    K_X,        /* x */
    K_NONE,
    K_JA,
    K_JK,       /* #0x%x, jt, jf */
    K_JX,       /* x, jt, jf */
    K_RETK,     /* #%d */
    K_RETA
};

typedef struct cbpf_op {
    uint8_t code;
    uint8_t kind;
    uint8_t width; /* load width */
    uint8_t id;
    const char *name;
} cbpf_op;

static const cbpf_op cbpf_ops[XXBYTE_CBPF_OPCODE_COUNT] = {
    {0x00, K_IMM, 0, 1, "ld"},       {0x01, K_IMM, 0, 2, "ldx"},
    {0x20, K_ABS, 4, 3, "ld"},       {0x28, K_ABS, 2, 4, "ldh"},      {0x30, K_ABS, 1, 5, "ldb"},
    {0x40, K_IND, 4, 6, "ld"},       {0x48, K_IND, 2, 7, "ldh"},      {0x50, K_IND, 1, 8, "ldb"},
    {0x60, K_MEM, 0, 9, "ld"},       {0x61, K_MEM, 0, 10, "ldx"},     {0x02, K_MEM, 0, 11, "st"},     {0x03, K_MEM, 0, 12, "stx"},
    {0x80, K_LEN, 0, 13, "ld"},      {0x81, K_LEN, 0, 14, "ldx"},     {0xB1, K_MSH, 1, 15, "ldxb"},
    {0x04, K_ALU_DEC, 0, 16, "add"}, {0x14, K_ALU_DEC, 0, 17, "sub"}, {0x24, K_ALU_DEC, 0, 18, "mul"},
    {0x34, K_ALU_DEC, 0, 19, "div"}, {0x64, K_ALU_DEC, 0, 20, "lsh"}, {0x74, K_ALU_DEC, 0, 21, "rsh"},
    {0x94, K_ALU_DEC, 0, 22, "mod"}, {0x44, K_ALU_HEX, 0, 23, "or"},  {0x54, K_ALU_HEX, 0, 24, "and"},
    {0xA4, K_ALU_HEX, 0, 25, "xor"},
    {0x0C, K_X, 0, 26, "add"},       {0x1C, K_X, 0, 27, "sub"},       {0x2C, K_X, 0, 28, "mul"},      {0x3C, K_X, 0, 29, "div"},
    {0x4C, K_X, 0, 30, "or"},        {0x5C, K_X, 0, 31, "and"},       {0x6C, K_X, 0, 32, "lsh"},      {0x7C, K_X, 0, 33, "rsh"},
    {0x9C, K_X, 0, 34, "mod"},       {0xAC, K_X, 0, 35, "xor"},
    {0x84, K_NONE, 0, 36, "neg"},    {0x07, K_NONE, 0, 37, "tax"},    {0x87, K_NONE, 0, 38, "txa"},
    {0x05, K_JA, 0, 39, "ja"},
    {0x15, K_JK, 0, 40, "jeq"},      {0x25, K_JK, 0, 41, "jgt"},      {0x35, K_JK, 0, 42, "jge"},     {0x45, K_JK, 0, 43, "jset"},
    {0x1D, K_JX, 0, 44, "jeq"},      {0x2D, K_JX, 0, 45, "jgt"},      {0x3D, K_JX, 0, 46, "jge"},     {0x4D, K_JX, 0, 47, "jset"},
    {0x06, K_RETK, 0, 48, "ret"},    {0x16, K_RETA, 0, 49, "ret"},
};

static const char *const cbpf_ancillary[XXBYTE_CBPF_SKF_AD_COUNT] = {
    "proto", "type", "ifidx", "nla", "nlan", "mark", "queue", "hatype",
    "rxhash", "cpu", "xor_x", "vlan_tci", "vlanp", "poff", "random", "vlan_tpid",
};

static const cbpf_op *cbpf_find(uint16_t code)
{
    size_t i;

    if (code > 0xFFu) {
        return NULL;
    }
    for (i = 0; i < XXBYTE_CBPF_OPCODE_COUNT; ++i) {
        if (cbpf_ops[i].code == code) {
            return &cbpf_ops[i];
        }
    }
    return NULL;
}

xxbyte_cbpf_insn xxbyte_cbpf_read(uint32_t mode, const uint8_t *p)
{
    xxbyte_cbpf_insn insn;

    if ((mode & XXBYTE_CBPF_MODE_FLAG_BE) != 0) {
        insn.code = xxbyte_u16be(p);
        insn.k = xxbyte_u32be(p + 4);
    } else {
        insn.code = xxbyte_u16le(p);
        insn.k = xxbyte_u32le(p + 4);
    }
    insn.jt = p[2];
    insn.jf = p[3];
    return insn;
}

void xxbyte_cbpf_write(uint32_t mode, const xxbyte_cbpf_insn *insn, uint8_t *p)
{
    if ((mode & XXBYTE_CBPF_MODE_FLAG_BE) != 0) {
        p[0] = (uint8_t)(insn->code >> 8);
        p[1] = (uint8_t)insn->code;
        p[4] = (uint8_t)(insn->k >> 24);
        p[5] = (uint8_t)(insn->k >> 16);
        p[6] = (uint8_t)(insn->k >> 8);
        p[7] = (uint8_t)insn->k;
    } else {
        p[0] = (uint8_t)insn->code;
        p[1] = (uint8_t)(insn->code >> 8);
        p[4] = (uint8_t)insn->k;
        p[5] = (uint8_t)(insn->k >> 8);
        p[6] = (uint8_t)(insn->k >> 16);
        p[7] = (uint8_t)(insn->k >> 24);
    }
    p[2] = insn->jt;
    p[3] = insn->jf;
}

int xxbyte_cbpf_code_valid(uint16_t code)
{
    return cbpf_find(code) != NULL;
}

uint32_t xxbyte_cbpf_code_fields(uint16_t code)
{
    const cbpf_op *op = cbpf_find(code);

    if (op == NULL) {
        return 0;
    }
    switch (op->kind) {
        case K_JK:
            return XXBYTE_CBPF_FIELD_JUMPS | XXBYTE_CBPF_FIELD_K;
        case K_JX:
            return XXBYTE_CBPF_FIELD_JUMPS;
        case K_LEN:
        case K_X:
        case K_NONE:
        case K_RETA:
            return 0;
        default:
            return XXBYTE_CBPF_FIELD_K;
    }
}

const char *xxbyte_cbpf_ancillary_name(uint32_t n)
{
    return n < XXBYTE_CBPF_SKF_AD_COUNT ? cbpf_ancillary[n] : NULL;
}

const char *xxbyte_cbpf_mode_name(uint32_t mode)
{
    switch (mode) {
        case XXBYTE_CBPF_MODE_LINUX_LE:
            return "linux-le";
        case XXBYTE_CBPF_MODE_LINUX_BE:
            return "linux-be";
        case XXBYTE_CBPF_MODE_BSD_LE:
            return "bsd-le";
        case XXBYTE_CBPF_MODE_BSD_BE:
            return "bsd-be";
        default:
            return NULL;
    }
}

static int cbpf_ieq(const char *a, const char *b)
{
    for (; *a != '\0' && *b != '\0'; ++a, ++b) {
        char x = *a >= 'A' && *a <= 'Z' ? (char)(*a - 'A' + 'a') : *a;
        if (x != *b) {
            return 0;
        }
    }
    return *a == '\0' && *b == '\0';
}

xxbyte_status xxbyte_cbpf_mode_from_name(const char *name, uint32_t *mode)
{
    static const struct {
        const char *name;
        uint32_t mode;
    } names[] = {
        {"linux-le", XXBYTE_CBPF_MODE_LINUX_LE}, {"linux-be", XXBYTE_CBPF_MODE_LINUX_BE}, {"bsd-le", XXBYTE_CBPF_MODE_BSD_LE},
        {"bsd-be", XXBYTE_CBPF_MODE_BSD_BE},     {"le", XXBYTE_CBPF_MODE_LINUX_LE},       {"be", XXBYTE_CBPF_MODE_LINUX_BE},
        {"linux", XXBYTE_CBPF_MODE_LINUX_LE},    {"bsd", XXBYTE_CBPF_MODE_BSD_LE},        {"seccomp", XXBYTE_CBPF_MODE_LINUX_LE},
    };
    size_t i;

    if (name == NULL || mode == NULL) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        if (cbpf_ieq(name, names[i].name)) {
            *mode = names[i].mode;
            return XXBYTE_STATUS_OK;
        }
    }
    return XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static xxbyte_status cbpf_check_mode(uint32_t mode)
{
    return mode <= XXBYTE_CBPF_MODE_BSD_BE ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static size_t cbpf_unit_size(uint32_t mode)
{
    (void)mode;
    return XXBYTE_CBPF_INSN_SIZE;
}

static xxbyte_status cbpf_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    xxbyte_cbpf_insn f;
    const cbpf_op *op;
    xxbyte_operand *o = NULL;

    (void)context;
    if (code_size < XXBYTE_CBPF_INSN_SIZE) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    f = xxbyte_cbpf_read(mode, code);
    op = cbpf_find(f.code);
    if (op == NULL) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    insn->size = XXBYTE_CBPF_INSN_SIZE;
    insn->opcode = f.code;
    insn->id = op->id;
    insn->mnemonic = op->name;
    switch (op->kind) {
        case K_IMM:
        case K_ALU_HEX:
        case K_ALU_DEC:
        case K_RETK:
            o = xxbyte_add_operand(insn, XXBYTE_OPERAND_IMMEDIATE, 4, (int64_t)f.k);
            if (op->kind == K_ALU_DEC || op->kind == K_RETK) {
                o->value = (int64_t)(int32_t)f.k;
                o->flags |= XXBYTE_OPERAND_FLAG_SIGNED;
            }
            if (op->kind == K_RETK) {
                insn->group = XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP;
            }
            break;
        case K_ABS:
        case K_IND:
        case K_MSH:
            o = xxbyte_add_operand(insn, XXBYTE_OPERAND_MEMORY, op->width, (int64_t)(int32_t)f.k);
            o->kind = (uint8_t)(op->kind == K_ABS ? XXBYTE_CBPF_BASE_ABS : op->kind == K_IND ? XXBYTE_CBPF_BASE_IND : XXBYTE_CBPF_BASE_MSH);
            o->flags |= XXBYTE_OPERAND_FLAG_SIGNED;
            o->extra = f.k;
            break;
        case K_MEM:
            (void)xxbyte_add_index(insn, (xxbyte_index_kind)XXBYTE_CBPF_INDEX_SCRATCH, 4, (int64_t)f.k);
            break;
        case K_X:
            (void)xxbyte_add_operand(insn, XXBYTE_OPERAND_REGISTER, 0, XXBYTE_CBPF_REG_X);
            break;
        case K_RETA:
            o = xxbyte_add_operand(insn, XXBYTE_OPERAND_REGISTER, 0, XXBYTE_CBPF_REG_A);
            o->flags |= XXBYTE_OPERAND_FLAG_IMPLICIT;
            insn->group = XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP;
            break;
        case K_JA:
            (void)xxbyte_add_operand(insn, XXBYTE_OPERAND_BRANCH, 4, (int64_t)(address + 8u + 8u * (uint64_t)f.k));
            insn->group = XXBYTE_GROUP_JUMP | XXBYTE_GROUP_STOP;
            break;
        case K_JK:
        case K_JX:
            if (op->kind == K_JK) {
                (void)xxbyte_add_operand(insn, XXBYTE_OPERAND_IMMEDIATE, 4, (int64_t)f.k);
            } else {
                (void)xxbyte_add_operand(insn, XXBYTE_OPERAND_REGISTER, 0, XXBYTE_CBPF_REG_X);
            }
            (void)xxbyte_add_operand(insn, XXBYTE_OPERAND_BRANCH, 1, (int64_t)(address + 8u + 8u * (uint64_t)f.jt));
            (void)xxbyte_add_operand(insn, XXBYTE_OPERAND_BRANCH, 1, (int64_t)(address + 8u + 8u * (uint64_t)f.jf));
            insn->group = XXBYTE_GROUP_CONDITIONAL;
            break;
        default:
            break;
    }
    return XXBYTE_STATUS_OK;
}

/* The instruction number of address, as libpcap's int. */
static uint32_t cbpf_index(uint64_t address)
{
    return (uint32_t)(address / 8u);
}

static int cbpf_target(xxbyte_fmt *fmt, const xxbyte_instruction *insn, uint32_t operand, uint32_t n, uint32_t delta)
{
    int r = xxbyte_fmt_resolve(fmt, insn, operand);

    if (r != 0) {
        return r > 0;
    }
    return xxbyte_fmt_printf(fmt, "%d", (int)(int32_t)(n + 1u + delta));
}

static int cbpf_pad(xxbyte_fmt *fmt, size_t from, size_t to)
{
    for (; from < to; ++from) {
        if (!xxbyte_fmt_char(fmt, ' ')) {
            return 0;
        }
    }
    return 1;
}

/* The operand text of bpf_image (without jump targets). */
static int cbpf_operand_text(xxbyte_fmt *fmt, const cbpf_op *op, uint32_t mode, const xxbyte_cbpf_insn *f)
{
    switch (op->kind) {
        case K_IMM:
        case K_ALU_HEX:
        case K_JK:
            return xxbyte_fmt_printf(fmt, "#0x%x", (unsigned)f->k);
        case K_ALU_DEC:
        case K_RETK:
            return xxbyte_fmt_printf(fmt, "#%d", (int)(int32_t)f->k);
        case K_ABS:
            if ((mode & XXBYTE_CBPF_MODE_FLAG_BSD) == 0 && f->k >= XXBYTE_CBPF_SKF_AD_OFF && f->k - XXBYTE_CBPF_SKF_AD_OFF < 4u * XXBYTE_CBPF_SKF_AD_COUNT &&
                (f->k & 3u) == 0) {
                return xxbyte_fmt_printf(fmt, "[%s]", cbpf_ancillary[(f->k - XXBYTE_CBPF_SKF_AD_OFF) / 4u]);
            }
            return xxbyte_fmt_printf(fmt, "[%d]", (int)(int32_t)f->k);
        case K_IND:
            return xxbyte_fmt_printf(fmt, "[x + %d]", (int)(int32_t)f->k);
        case K_MEM:
            return xxbyte_fmt_printf(fmt, "M[%d]", (int)(int32_t)f->k);
        case K_LEN:
            return xxbyte_fmt_str(fmt, "#pktlen");
        case K_MSH:
            return xxbyte_fmt_printf(fmt, "4*([%d]&0xf)", (int)(int32_t)f->k);
        case K_X:
        case K_JX:
            return xxbyte_fmt_str(fmt, "x");
        default:
            return 1;
    }
}

static int cbpf_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    const cbpf_op *op = cbpf_find((uint16_t)insn->opcode);
    xxbyte_cbpf_insn f;
    uint32_t n = cbpf_index(insn->address);
    uint32_t used;
    size_t mark;

    if (op == NULL || insn->code == NULL) {
        return 0;
    }
    f = xxbyte_cbpf_read(insn->mode, insn->code);
    if (op->kind != K_NONE && op->kind != K_RETA) {
        if (!cbpf_pad(fmt, strlen(insn->mnemonic), 8u) || !xxbyte_fmt_char(fmt, ' ')) {
            return 0;
        }
    }
    mark = xxbyte_fmt_mark(fmt);
    if (op->kind == K_JA) {
        if (!cbpf_target(fmt, insn, 0, n, f.k)) {
            return 0;
        }
    } else if (!cbpf_operand_text(fmt, op, insn->mode, &f)) {
        return 0;
    }
    if (op->kind == K_JK || op->kind == K_JX) {
        if (!cbpf_pad(fmt, xxbyte_fmt_mark(fmt) - mark, 16u) || !xxbyte_fmt_str(fmt, " jt ") || !cbpf_target(fmt, insn, 1, n, f.jt) ||
            !xxbyte_fmt_str(fmt, "\tjf ") || !cbpf_target(fmt, insn, 2, n, f.jf)) {
            return 0;
        }
    }
    if ((fmt->flags & XXBYTE_FORMAT_EXACT) != 0) {
        int first = 1;
        used = xxbyte_cbpf_code_fields(f.code);
        if ((used & XXBYTE_CBPF_FIELD_JUMPS) == 0 && (f.jt != 0 || f.jf != 0 || ((used & XXBYTE_CBPF_FIELD_K) == 0 && f.k != 0))) {
            if (!xxbyte_fmt_str(fmt, " {")) {
                return 0;
            }
            if (f.jt != 0) {
                if (!xxbyte_fmt_printf(fmt, "jt=%u", (unsigned)f.jt)) {
                    return 0;
                }
                first = 0;
            }
            if (f.jf != 0) {
                if (!xxbyte_fmt_printf(fmt, first ? "jf=%u" : ", jf=%u", (unsigned)f.jf)) {
                    return 0;
                }
                first = 0;
            }
            if ((used & XXBYTE_CBPF_FIELD_K) == 0 && f.k != 0) {
                if (!xxbyte_fmt_printf(fmt, first ? "k=0x%x" : ", k=0x%x", (unsigned)f.k)) {
                    return 0;
                }
            }
            if (!xxbyte_fmt_char(fmt, '}')) {
                return 0;
            }
        } else if ((used & XXBYTE_CBPF_FIELD_JUMPS) != 0 && (used & XXBYTE_CBPF_FIELD_K) == 0 && f.k != 0) {
            if (!xxbyte_fmt_printf(fmt, " {k=0x%x}", (unsigned)f.k)) {
                return 0;
            }
        }
    }
    return 1;
}

const xxbyte_family_ops xxbyte_cbpf_ops = {
    XXBYTE_FAMILY_CBPF, XXBYTE_CBPF_MODE_DEFAULT, cbpf_check_mode, cbpf_decode, NULL, cbpf_format_operands, cbpf_unit_size, xxbyte_cbpf_list_file,
};

#endif
