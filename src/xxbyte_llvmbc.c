/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * LLVM bitstream entries (see include/xxbyte/xxbyte_llvmbc.h). The field
 * widths and the reader's rules (VBR limits, the 32-bit chunk limit,
 * Fixed(0) / VBR(0) as literal zero, array and blob placement) follow LLVM's
 * format document and the facts in the installed BitstreamReader.h /
 * BitCodeEnums.h (Apache-2.0 with LLVM exception); llvm-bcanalyzer-21 was
 * run on crafted streams to confirm each rule (tools/llvmbc/README.md). No
 * LLVM code was copied.
 */

#include "xxbyte_llvmbc_internal.h"

#if XXBYTE_USE_LLVMBC

#include <xxfclib/memory/xx_memory.h>

#include <string.h>

/* ---------------------------------------------------------------- bits */

int xxbyte_llvmbc_read(llvmbc_reader *r, unsigned bits, uint64_t *value)
{
    uint64_t v = 0;
    unsigned got = 0;

    if (bits > 64 || r->pos > r->limit || r->limit - r->pos < bits) {
        return 0;
    }
    while (got < bits) {
        uint64_t byte = r->pos >> 3;
        unsigned shift = (unsigned)(r->pos & 7u);
        unsigned take = 8u - shift;
        uint64_t piece;
        if (take > bits - got) {
            take = bits - got;
        }
        piece = ((uint64_t)r->code[byte] >> shift) & ((1u << take) - 1u);
        v |= piece << got;
        got += take;
        r->pos += take;
    }
    *value = v;
    return 1;
}

uint32_t xxbyte_llvmbc_vbr_chunks(uint64_t value, unsigned width)
{
    uint32_t chunks = 1;
    unsigned data = width - 1u;

    if (width <= 1u) {
        return 1;
    }
    while (data * chunks < 64u && (value >> (data * chunks)) != 0) {
        ++chunks;
    }
    return chunks;
}

int xxbyte_llvmbc_read_vbr(llvmbc_reader *r, unsigned width, int limit64, llvmbc_vbr *out)
{
    unsigned limit = limit64 ? 64u : 32u;
    unsigned data = width - 1u;
    uint64_t mask = (UINT64_C(1) << data) - 1u;
    uint64_t piece;
    uint64_t result = 0;
    unsigned next = 0;

    memset(out, 0, sizeof(*out));
    for (;;) {
        if (!xxbyte_llvmbc_read(r, width, &piece)) {
            return 0;
        }
        ++out->chunks;
        if (out->chunks == 0) {
            out->chunks = UINT32_MAX; /* a VBR(1) run of ones: saturate */
        }
        {
            uint64_t d = piece & mask;
            if (next < limit) {
                if (data != 0 && next + data > limit && (d >> (limit - next)) != 0) {
                    out->lossy = 1;
                }
                result |= (d << next) & (limit == 64u ? ~UINT64_C(0) : UINT64_C(0xFFFFFFFF));
            }
        }
        if ((piece >> data) == 0) {
            break;
        }
        next += data;
        if (next >= limit) {
            return -1; /* "Unterminated VBR" */
        }
    }
    out->value = result;
    out->noncanonical = out->chunks != xxbyte_llvmbc_vbr_chunks(result, width);
    return 1;
}

/* --------------------------------------------------------------- parse */

typedef struct llvmbc_parse {
    llvmbc_reader r;
    uint64_t address;
    llvmbc_field_fn fn;
    void *user;
    int stopped;
    /* results */
    uint64_t code;
    uint32_t code_bits;
    uint16_t code_flags;
    uint32_t value_count;
    int have_blob;
    uint64_t blob_bit;
    uint64_t blob_size;
} llvmbc_parse;

static uint64_t parse_bit(const llvmbc_parse *p)
{
    return p->r.base + p->r.pos;
}

static int emit(llvmbc_parse *p, const xxbyte_llvmbc_field *f)
{
    if (p->fn != NULL && !p->stopped && !p->fn(p->user, f)) {
        p->stopped = 1;
    }
    return 1;
}

static xxbyte_status vbr_field(llvmbc_parse *p, unsigned width, int limit64, xxbyte_llvmbc_field *f)
{
    llvmbc_vbr v;
    int rc;
    f->bit = parse_bit(p);
    f->kind = XXBYTE_LLVMBC_OP_VBR;
    f->width = width;
    if (width == 0) {
        f->value = 0;
        f->bits = 0;
        f->chunks = 0;
        return XXBYTE_STATUS_OK;
    }
    rc = xxbyte_llvmbc_read_vbr(&p->r, width, limit64, &v);
    if (rc == 0) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    if (rc < 0) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    f->value = v.value;
    f->bits = (uint32_t)(parse_bit(p) - f->bit);
    f->chunks = (uint8_t)(v.chunks > 255u ? 255u : v.chunks);
    if (v.noncanonical) {
        f->flags |= XXBYTE_LLVMBC_FIELD_FLAG_NONCANONICAL;
    }
    if (v.lossy) {
        f->flags |= XXBYTE_LLVMBC_FIELD_FLAG_LOSSY;
    }
    if (v.chunks > 255u) {
        /* only a VBR(1) run can be that long; it is not representable */
        f->flags |= XXBYTE_LLVMBC_FIELD_FLAG_LOSSY;
    }
    return XXBYTE_STATUS_OK;
}

static xxbyte_status fixed_field(llvmbc_parse *p, unsigned width, xxbyte_llvmbc_field *f)
{
    uint64_t v = 0;
    f->bit = parse_bit(p);
    f->kind = XXBYTE_LLVMBC_OP_FIXED;
    f->width = width;
    if (width != 0 && !xxbyte_llvmbc_read(&p->r, width, &v)) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    f->value = v;
    f->bits = width;
    return XXBYTE_STATUS_OK;
}

static const char llvmbc_char6[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._";

/* One scalar field of an abbreviated record (fixed, VBR or char6). */
static xxbyte_status abbrev_field(llvmbc_parse *p, const xxbyte_llvmbc_abbrev_op *op, xxbyte_llvmbc_field *f)
{
    xxbyte_status s;
    if (op->kind == XXBYTE_LLVMBC_OP_FIXED) {
        return fixed_field(p, (unsigned)op->value, f);
    }
    if (op->kind == XXBYTE_LLVMBC_OP_VBR) {
        return vbr_field(p, (unsigned)op->value, 1, f);
    }
    s = fixed_field(p, 6, f);
    f->kind = XXBYTE_LLVMBC_OP_CHAR6;
    f->width = 0;
    if (s == XXBYTE_STATUS_OK) {
        f->value = (uint64_t)(unsigned char)llvmbc_char6[f->value & 63u];
    }
    return s;
}

static xxbyte_status align32(llvmbc_parse *p, xxbyte_llvmbc_field *f)
{
    uint64_t bit = parse_bit(p);
    unsigned pad = (unsigned)((32u - (bit & 31u)) & 31u);
    memset(f, 0, sizeof(*f));
    f->role = XXBYTE_LLVMBC_FIELD_PAD;
    f->kind = XXBYTE_LLVMBC_OP_FIXED;
    f->bit = bit;
    f->bits = pad;
    f->width = pad;
    if (pad != 0 && !xxbyte_llvmbc_read(&p->r, pad, &f->value)) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    return XXBYTE_STATUS_OK;
}

static xxbyte_status parse_define_abbrev(llvmbc_parse *p)
{
    xxbyte_llvmbc_field f;
    xxbyte_status s;
    uint64_t i, count;

    memset(&f, 0, sizeof(f));
    f.role = XXBYTE_LLVMBC_FIELD_COUNT;
    s = vbr_field(p, 5, 0, &f);
    if (s != XXBYTE_STATUS_OK) {
        return s;
    }
    count = f.value;
    p->code_bits = f.bits;
    p->code_flags = f.flags;
    p->code = count;
    emit(p, &f);
    if (count == 0) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION; /* "Abbrev record with no operands" */
    }
    for (i = 0; i < count; ++i) {
        uint64_t literal = 0;
        xxbyte_llvmbc_field op;
        uint64_t start = parse_bit(p);
        memset(&op, 0, sizeof(op));
        op.role = XXBYTE_LLVMBC_FIELD_ABBREV_OP;
        if (!xxbyte_llvmbc_read(&p->r, 1, &literal)) {
            return XXBYTE_STATUS_TRUNCATED;
        }
        if (literal) {
            s = vbr_field(p, 8, 1, &op);
            if (s != XXBYTE_STATUS_OK) {
                return s;
            }
            op.op = XXBYTE_LLVMBC_OP_LITERAL;
        } else {
            uint64_t encoding = 0;
            if (!xxbyte_llvmbc_read(&p->r, 3, &encoding)) {
                return XXBYTE_STATUS_TRUNCATED;
            }
            if (encoding < 1u || encoding > 5u) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION; /* "Invalid encoding" */
            }
            op.op = (uint32_t)encoding;
            if (encoding == XXBYTE_LLVMBC_OP_FIXED || encoding == XXBYTE_LLVMBC_OP_VBR) {
                s = vbr_field(p, 5, 1, &op);
                if (s != XXBYTE_STATUS_OK) {
                    return s;
                }
                if (op.value > XXBYTE_LLVMBC_MAX_WIDTH) {
                    return XXBYTE_STATUS_INVALID_INSTRUCTION; /* "Fixed or VBR abbrev record with size > MaxChunkData" */
                }
            } else {
                op.value = 0;
                op.chunks = 0;
                op.width = 0;
            }
        }
        op.kind = (uint8_t)op.op;
        op.role = XXBYTE_LLVMBC_FIELD_ABBREV_OP;
        op.bit = start;
        op.bits = (uint32_t)(parse_bit(p) - start);
        emit(p, &op);
    }
    return XXBYTE_STATUS_OK;
}

static xxbyte_status parse_unabbrev(llvmbc_parse *p)
{
    xxbyte_llvmbc_field f;
    xxbyte_status s;
    uint64_t i, count;

    memset(&f, 0, sizeof(f));
    f.role = XXBYTE_LLVMBC_FIELD_CODE;
    s = vbr_field(p, 6, 0, &f);
    if (s != XXBYTE_STATUS_OK) {
        return s;
    }
    p->code = f.value;
    p->code_bits = f.bits;
    p->code_flags = f.flags;
    emit(p, &f);
    memset(&f, 0, sizeof(f));
    f.role = XXBYTE_LLVMBC_FIELD_COUNT;
    s = vbr_field(p, 6, 0, &f);
    if (s != XXBYTE_STATUS_OK) {
        return s;
    }
    count = f.value;
    emit(p, &f);
    if (count > (p->r.limit - p->r.pos) / 6u) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    p->value_count = (uint32_t)count;
    for (i = 0; i < count; ++i) {
        memset(&f, 0, sizeof(f));
        f.role = XXBYTE_LLVMBC_FIELD_VALUE;
        s = vbr_field(p, 6, 1, &f);
        if (s != XXBYTE_STATUS_OK) {
            return s;
        }
        emit(p, &f);
    }
    return XXBYTE_STATUS_OK;
}

static int is_literal_op(const xxbyte_llvmbc_abbrev_op *op)
{
    /* LLVM turns Fixed(0) and VBR(0) into a literal zero */
    return op->kind == XXBYTE_LLVMBC_OP_LITERAL || ((op->kind == XXBYTE_LLVMBC_OP_FIXED || op->kind == XXBYTE_LLVMBC_OP_VBR) && op->value == 0);
}

static xxbyte_status parse_abbrev_record(llvmbc_parse *p, const xxbyte_llvmbc_abbrev *a)
{
    xxbyte_llvmbc_field f;
    xxbyte_status s;
    uint32_t i;

    if (a == NULL || a->op_count == 0 || a->ops == NULL) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    for (i = 0; i < a->op_count; ++i) {
        /* abbreviations from a caller's state get the checks DEFINE_ABBREV gets */
        if (a->ops[i].kind > XXBYTE_LLVMBC_OP_BLOB) {
            return XXBYTE_STATUS_INVALID_ARGUMENT;
        }
        if ((a->ops[i].kind == XXBYTE_LLVMBC_OP_FIXED || a->ops[i].kind == XXBYTE_LLVMBC_OP_VBR) && a->ops[i].value > XXBYTE_LLVMBC_MAX_WIDTH) {
            return XXBYTE_STATUS_INVALID_ARGUMENT;
        }
    }
    for (i = 0; i < a->op_count; ++i) {
        const xxbyte_llvmbc_abbrev_op *op = &a->ops[i];
        memset(&f, 0, sizeof(f));
        f.role = i == 0 ? XXBYTE_LLVMBC_FIELD_CODE : XXBYTE_LLVMBC_FIELD_VALUE;
        if (op->kind == XXBYTE_LLVMBC_OP_LITERAL) {
            f.kind = XXBYTE_LLVMBC_OP_LITERAL;
            f.bit = parse_bit(p);
            f.value = op->value;
        } else if (op->kind == XXBYTE_LLVMBC_OP_ARRAY) {
            const xxbyte_llvmbc_abbrev_op *element;
            uint64_t n, k;
            if (i == 0) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION; /* "Abbreviation starts with an Array or a Blob" */
            }
            if (i + 2u != a->op_count) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION; /* "Array op not second to last" */
            }
            element = &a->ops[i + 1u];
            if (is_literal_op(element) || element->kind == XXBYTE_LLVMBC_OP_ARRAY || element->kind == XXBYTE_LLVMBC_OP_BLOB) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION;
            }
            f.role = XXBYTE_LLVMBC_FIELD_ARRAY_LENGTH;
            s = vbr_field(p, 6, 0, &f);
            if (s != XXBYTE_STATUS_OK) {
                return s;
            }
            n = f.value;
            emit(p, &f);
            if (n > p->r.limit - p->r.pos) {
                return XXBYTE_STATUS_TRUNCATED;
            }
            for (k = 0; k < n; ++k) {
                memset(&f, 0, sizeof(f));
                f.role = XXBYTE_LLVMBC_FIELD_VALUE;
                f.flags = XXBYTE_LLVMBC_FIELD_FLAG_ELEMENT;
                s = abbrev_field(p, element, &f);
                if (s != XXBYTE_STATUS_OK) {
                    return s;
                }
                ++p->value_count;
                emit(p, &f);
            }
            return XXBYTE_STATUS_OK;
        } else if (op->kind == XXBYTE_LLVMBC_OP_BLOB) {
            xxbyte_llvmbc_field pad;
            uint64_t n;
            if (i == 0) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION;
            }
            f.role = XXBYTE_LLVMBC_FIELD_BLOB_LENGTH;
            s = vbr_field(p, 6, 0, &f);
            if (s != XXBYTE_STATUS_OK) {
                return s;
            }
            n = f.value;
            emit(p, &f);
            s = align32(p, &pad);
            if (s != XXBYTE_STATUS_OK) {
                return s;
            }
            emit(p, &pad);
            if (n > (p->r.limit - p->r.pos) / 8u) {
                return XXBYTE_STATUS_TRUNCATED;
            }
            memset(&f, 0, sizeof(f));
            f.role = XXBYTE_LLVMBC_FIELD_BLOB;
            f.kind = XXBYTE_LLVMBC_OP_BLOB;
            f.bit = parse_bit(p);
            f.value = n;
            f.bits = (uint32_t)(n * 8u > UINT32_MAX ? UINT32_MAX : n * 8u);
            p->have_blob = 1;
            p->blob_bit = f.bit;
            p->blob_size = n;
            p->r.pos += n * 8u;
            emit(p, &f);
            s = align32(p, &pad);
            if (s != XXBYTE_STATUS_OK) {
                return s;
            }
            emit(p, &pad);
            continue;
        } else {
            s = abbrev_field(p, op, &f);
            if (s != XXBYTE_STATUS_OK) {
                return s;
            }
        }
        if (i == 0) {
            p->code = f.value;
            p->code_bits = f.bits;
            p->code_flags = f.flags;
        } else {
            ++p->value_count;
        }
        emit(p, &f);
    }
    return XXBYTE_STATUS_OK;
}

/* -------------------------------------------------------------- decode */

static xxbyte_status llvmbc_check_mode(uint32_t mode)
{
    return mode == XXBYTE_LLVMBC_MODE_IR || mode == XXBYTE_LLVMBC_MODE_GENERIC ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static void reader_init(llvmbc_reader *r, const uint8_t *code, size_t code_size, uint64_t address)
{
    r->code = code;
    r->limit = (uint64_t)code_size * 8u;
    r->pos = address & 7u;
    r->base = address - (address & 7u);
}

static xxbyte_operand *add_imm(xxbyte_instruction *insn, uint32_t bits, uint64_t value, uint16_t flags)
{
    xxbyte_operand *op = xxbyte_add_operand(insn, XXBYTE_OPERAND_IMMEDIATE, bits, (int64_t)value);
    if (op != NULL) {
        op->flags = flags;
    }
    return op;
}

static uint16_t field_flags(uint8_t flags)
{
    uint16_t out = 0;
    if (flags & XXBYTE_LLVMBC_FIELD_FLAG_NONCANONICAL) {
        out |= XXBYTE_LLVMBC_OPERAND_FLAG_NONCANONICAL;
    }
    if (flags & XXBYTE_LLVMBC_FIELD_FLAG_LOSSY) {
        out |= XXBYTE_LLVMBC_OPERAND_FLAG_LOSSY;
    }
    return out;
}

static uint32_t ir_group(uint32_t block, uint64_t code, uint32_t count)
{
    if (block != 12u) {
        return XXBYTE_GROUP_NONE;
    }
    switch (code) {
        case 10: return XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP;                                  /* INST_RET */
        case 11: return count >= 3u ? XXBYTE_GROUP_CONDITIONAL : XXBYTE_GROUP_JUMP | XXBYTE_GROUP_STOP; /* INST_BR */
        case 12: return XXBYTE_GROUP_SWITCH | XXBYTE_GROUP_STOP;                                  /* INST_SWITCH */
        case 31: return XXBYTE_GROUP_JUMP | XXBYTE_GROUP_STOP;                                    /* INST_INDIRECTBR */
        case 13:                                                                                  /* INST_INVOKE */
        case 34:                                                                                  /* INST_CALL */
        case 57: return XXBYTE_GROUP_CALL;                                                        /* INST_CALLBR */
        case 15: return XXBYTE_GROUP_STOP;                                                        /* INST_UNREACHABLE */
        case 39: return XXBYTE_GROUP_THROW | XXBYTE_GROUP_STOP;                                   /* INST_RESUME */
        default: return XXBYTE_GROUP_NONE;
    }
}

static xxbyte_status llvmbc_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    static const xxbyte_llvmbc_state top = {2u, XXBYTE_LLVMBC_NO_BLOCK, 0u, NULL};
    const xxbyte_llvmbc_state *state = context != NULL ? (const xxbyte_llvmbc_state *)context : &top;
    const xxbyte_llvmbc_abbrev *abbrev = NULL;
    llvmbc_parse p;
    xxbyte_status s = XXBYTE_STATUS_OK;
    uint64_t id = 0, bits;
    xxbyte_operand *op;

    if (state->abbrev_width < 1u || state->abbrev_width > XXBYTE_LLVMBC_MAX_WIDTH || (state->abbrev_count != 0 && state->abbrevs == NULL)) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    memset(&p, 0, sizeof(p));
    reader_init(&p.r, code, code_size, address);
    if (!xxbyte_llvmbc_read(&p.r, state->abbrev_width, &id)) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    insn->opcode = (uint32_t)id;
    op = add_imm(insn, state->abbrev_width, id, XXBYTE_OPERAND_FLAG_IMPLICIT);
    if (id >= 4u) {
        if (id - 4u >= state->abbrev_count) {
            return XXBYTE_STATUS_INVALID_INSTRUCTION; /* "Invalid abbrev number" */
        }
        abbrev = state->abbrevs[id - 4u];
        if (abbrev == NULL) {
            return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
        op->extra = (uint64_t)(uintptr_t)abbrev;
    }
    switch (id) {
        case 0: {
            xxbyte_llvmbc_field pad;
            s = align32(&p, &pad);
            if (s != XXBYTE_STATUS_OK) {
                return s;
            }
            insn->id = XXBYTE_LLVMBC_ID_END_BLOCK;
            insn->mnemonic = "end_block";
            add_imm(insn, pad.bits, pad.value, 0);
            break;
        }
        case 1: {
            xxbyte_llvmbc_field block, width, pad;
            uint64_t words = 0;
            memset(&block, 0, sizeof(block));
            memset(&width, 0, sizeof(width));
            s = vbr_field(&p, 8, 0, &block);
            if (s == XXBYTE_STATUS_OK) {
                s = vbr_field(&p, 4, 0, &width);
            }
            if (s == XXBYTE_STATUS_OK) {
                s = align32(&p, &pad);
            }
            if (s != XXBYTE_STATUS_OK) {
                return s;
            }
            if (!xxbyte_llvmbc_read(&p.r, 32, &words)) {
                return XXBYTE_STATUS_TRUNCATED;
            }
            if (width.value == 0 || width.value > XXBYTE_LLVMBC_MAX_WIDTH) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION; /* "can't enter sub-block: current code size is 0" / "can't read more than 32" */
            }
            insn->id = XXBYTE_LLVMBC_ID_ENTER_SUBBLOCK;
            insn->mnemonic = "enter_subblock";
            op = xxbyte_add_index(insn, (xxbyte_index_kind)XXBYTE_LLVMBC_INDEX_BLOCK, block.bits, (int64_t)block.value);
            op->flags = field_flags(block.flags);
            add_imm(insn, width.bits, width.value, field_flags(width.flags));
            add_imm(insn, 32, words, 0);
            add_imm(insn, pad.bits, pad.value, 0);
            break;
        }
        case 2:
            s = parse_define_abbrev(&p);
            if (s != XXBYTE_STATUS_OK) {
                return s;
            }
            insn->id = XXBYTE_LLVMBC_ID_DEFINE_ABBREV;
            insn->mnemonic = "define_abbrev";
            add_imm(insn, p.code_bits, p.code, field_flags((uint8_t)p.code_flags));
            break;
        case 3:
            s = parse_unabbrev(&p);
            if (s != XXBYTE_STATUS_OK) {
                return s;
            }
            insn->id = XXBYTE_LLVMBC_ID_UNABBREV_RECORD;
            insn->mnemonic = "record";
            break;
        default:
            s = parse_abbrev_record(&p, abbrev);
            if (s != XXBYTE_STATUS_OK) {
                return s;
            }
            insn->id = XXBYTE_LLVMBC_ID_ABBREV_RECORD;
            insn->mnemonic = "record";
            break;
    }
    if (id >= 3u) {
        op = xxbyte_add_index(insn, (xxbyte_index_kind)XXBYTE_LLVMBC_INDEX_RECORD, p.code_bits, (int64_t)p.code);
        op->flags = field_flags((uint8_t)p.code_flags);
        op->extra = state->block_id;
        add_imm(insn, 0, p.value_count, XXBYTE_OPERAND_FLAG_IMPLICIT);
        if (p.have_blob) {
            op = xxbyte_add_operand(insn, XXBYTE_OPERAND_DATA, (uint32_t)(p.blob_size > UINT32_MAX ? UINT32_MAX : p.blob_size), (int64_t)p.blob_bit);
        }
        if (mode == XXBYTE_LLVMBC_MODE_IR) {
            insn->group = ir_group(state->block_id, p.code, p.value_count);
        }
    }
    bits = p.r.pos - (address & 7u);
    if (p.r.pos > p.r.limit || bits > UINT32_MAX) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    insn->size = (uint32_t)((p.r.pos + 7u) / 8u);
    insn->table_offset = (uint32_t)bits;
    insn->table_count = 0;
    return XXBYTE_STATUS_OK;
}

uint64_t xxbyte_llvmbc_entry_bits(const xxbyte_instruction *instruction)
{
    if (instruction == NULL || instruction->family != XXBYTE_FAMILY_LLVMBC || instruction->size == 0) {
        return 0;
    }
    return instruction->table_offset;
}

const xxbyte_llvmbc_abbrev *xxbyte_llvmbc_instruction_abbrev(const xxbyte_instruction *instruction)
{
    if (instruction->id != XXBYTE_LLVMBC_ID_ABBREV_RECORD || instruction->operand_count == 0) {
        return NULL;
    }
    return (const xxbyte_llvmbc_abbrev *)(uintptr_t)instruction->operands[0].extra;
}

xxbyte_status xxbyte_llvmbc_walk_fields(const xxbyte_instruction *insn, llvmbc_field_fn fn, void *user)
{
    llvmbc_parse p;
    uint64_t id;
    unsigned width;

    if (insn == NULL || insn->family != XXBYTE_FAMILY_LLVMBC || insn->size == 0 || insn->code == NULL || insn->operand_count == 0) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    if (insn->id != XXBYTE_LLVMBC_ID_DEFINE_ABBREV && insn->id != XXBYTE_LLVMBC_ID_UNABBREV_RECORD && insn->id != XXBYTE_LLVMBC_ID_ABBREV_RECORD) {
        return XXBYTE_STATUS_OK;
    }
    memset(&p, 0, sizeof(p));
    reader_init(&p.r, insn->code, insn->size, insn->address);
    p.fn = fn;
    p.user = user;
    width = insn->operands[0].size;
    if (!xxbyte_llvmbc_read(&p.r, width, &id)) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    if (insn->id == XXBYTE_LLVMBC_ID_DEFINE_ABBREV) {
        return parse_define_abbrev(&p);
    }
    if (insn->id == XXBYTE_LLVMBC_ID_UNABBREV_RECORD) {
        return parse_unabbrev(&p);
    }
    return parse_abbrev_record(&p, xxbyte_llvmbc_instruction_abbrev(insn));
}

typedef struct fields_copy {
    size_t first, index, capacity;
    xxbyte_llvmbc_field *fields;
} fields_copy;

static int copy_field(void *user, const xxbyte_llvmbc_field *f)
{
    fields_copy *c = (fields_copy *)user;
    if (c->index >= c->first && c->index - c->first < c->capacity) {
        c->fields[c->index - c->first] = *f;
    }
    ++c->index;
    return 1;
}

xxbyte_status xxbyte_llvmbc_fields(const xxbyte_instruction *instruction, size_t first, xxbyte_llvmbc_field *fields, size_t capacity, size_t *total)
{
    fields_copy c;
    xxbyte_status s;
    if (total == NULL || (fields == NULL && capacity != 0)) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    c.first = first;
    c.index = 0;
    c.capacity = capacity;
    c.fields = fields;
    s = xxbyte_llvmbc_walk_fields(instruction, copy_field, &c);
    *total = c.index;
    return s;
}

/* -------------------------------------------------------------- format */

int xxbyte_llvmbc_fmt_string(xxbyte_fmt *fmt, const uint8_t *data, size_t size)
{
    size_t i;
    if (!xxbyte_fmt_char(fmt, '"')) {
        return 0;
    }
    for (i = 0; i < size; ++i) {
        uint8_t c = data[i];
        int ok;
        if (c == '"' || c == '\\') {
            ok = xxbyte_fmt_char(fmt, '\\') && xxbyte_fmt_char(fmt, (char)c);
        } else if (c >= 0x20u && c < 0x7Fu) {
            ok = xxbyte_fmt_char(fmt, (char)c);
        } else {
            ok = xxbyte_fmt_printf(fmt, "\\x%02X", (unsigned)c);
        }
        if (!ok) {
            return 0;
        }
    }
    return xxbyte_fmt_char(fmt, '"');
}

/* VALUE[@CHUNKS][!] */
static int fmt_number(xxbyte_fmt *fmt, uint64_t value, uint8_t chunks, uint8_t flags)
{
    if (!xxbyte_fmt_printf(fmt, "%llu", (unsigned long long)value)) {
        return 0;
    }
    if (flags & (XXBYTE_LLVMBC_FIELD_FLAG_NONCANONICAL | XXBYTE_LLVMBC_FIELD_FLAG_LOSSY)) {
        if (!xxbyte_fmt_printf(fmt, "@%u", (unsigned)chunks)) {
            return 0;
        }
    }
    if ((flags & XXBYTE_LLVMBC_FIELD_FLAG_LOSSY) && !xxbyte_fmt_char(fmt, '!')) {
        return 0;
    }
    return 1;
}

static uint8_t operand_field_flags(const xxbyte_operand *op)
{
    uint8_t f = 0;
    if (op->flags & XXBYTE_LLVMBC_OPERAND_FLAG_NONCANONICAL) {
        f |= XXBYTE_LLVMBC_FIELD_FLAG_NONCANONICAL;
    }
    if (op->flags & XXBYTE_LLVMBC_OPERAND_FLAG_LOSSY) {
        f |= XXBYTE_LLVMBC_FIELD_FLAG_LOSSY;
    }
    return f;
}

/* A VBR operand: value, with @chunks when the form is not the shortest. */
static int fmt_vbr_operand(xxbyte_fmt *fmt, const xxbyte_operand *op, unsigned width)
{
    uint8_t chunks = (uint8_t)(width != 0 ? op->size / width : 0);
    return fmt_number(fmt, (uint64_t)op->value, chunks, operand_field_flags(op));
}

/* The name of a block or record operand (resolver, then built-in), or its
 * number; followed by @chunks / ! like a number. */
static int fmt_name(xxbyte_fmt *fmt, const xxbyte_instruction *insn, uint32_t index, unsigned width)
{
    const xxbyte_operand *op = &insn->operands[index];
    const char *name = NULL;
    int r = xxbyte_fmt_resolve(fmt, insn, index);
    if (r < 0) {
        return 0;
    }
    if (r == 0) {
        if (op->kind == XXBYTE_LLVMBC_INDEX_BLOCK) {
            name = (uint64_t)op->value <= 0xFFFFFFFFu ? xxbyte_llvmbc_block_name(insn->mode, (uint32_t)op->value) : NULL;
        } else {
            name = op->extra <= 0xFFFFFFFFu ? xxbyte_llvmbc_record_name(insn->mode, (uint32_t)op->extra, (uint64_t)op->value) : NULL;
        }
        if (name != NULL) {
            if (!xxbyte_fmt_str(fmt, name)) {
                return 0;
            }
        } else if (!xxbyte_fmt_printf(fmt, "%llu", (unsigned long long)(uint64_t)op->value)) {
            return 0;
        }
    }
    if (width != 0 && (op->flags & (XXBYTE_LLVMBC_OPERAND_FLAG_NONCANONICAL | XXBYTE_LLVMBC_OPERAND_FLAG_LOSSY))) {
        if (!xxbyte_fmt_printf(fmt, "@%u", (unsigned)(op->size / width))) {
            return 0;
        }
        if ((op->flags & XXBYTE_LLVMBC_OPERAND_FLAG_LOSSY) && !xxbyte_fmt_char(fmt, '!')) {
            return 0;
        }
    }
    return 1;
}

typedef struct fmt_walk {
    xxbyte_fmt *fmt;
    const xxbyte_instruction *insn;
    int ok;
    int pad_index; /* blob pads seen */
    int in_char6;  /* inside a char6 array: elements collected */
    uint8_t *chars;
    size_t char_count, char_capacity;
} fmt_walk;

static int fmt_sep(fmt_walk *w)
{
    return xxbyte_fmt_str(w->fmt, ", ");
}

static int fmt_field(void *user, const xxbyte_llvmbc_field *f)
{
    fmt_walk *w = (fmt_walk *)user;
    xxbyte_fmt *fmt = w->fmt;
    int ok = 1;
    switch (f->role) {
        case XXBYTE_LLVMBC_FIELD_CODE:
            ok = xxbyte_fmt_char(fmt, ' ') && fmt_name(fmt, w->insn, 1, f->kind == XXBYTE_LLVMBC_OP_VBR ? f->width : 0);
            break;
        case XXBYTE_LLVMBC_FIELD_COUNT:
            if (w->insn->id == XXBYTE_LLVMBC_ID_DEFINE_ABBREV) {
                if (f->flags & (XXBYTE_LLVMBC_FIELD_FLAG_NONCANONICAL | XXBYTE_LLVMBC_FIELD_FLAG_LOSSY)) {
                    ok = xxbyte_fmt_printf(fmt, " count@%u", (unsigned)f->chunks) && ((f->flags & XXBYTE_LLVMBC_FIELD_FLAG_LOSSY) == 0 || xxbyte_fmt_char(fmt, '!'));
                    w->pad_index = 1; /* an operand was printed */
                }
            } else if (f->flags & (XXBYTE_LLVMBC_FIELD_FLAG_NONCANONICAL | XXBYTE_LLVMBC_FIELD_FLAG_LOSSY)) {
                ok = xxbyte_fmt_printf(fmt, ", count@%u", (unsigned)f->chunks) && ((f->flags & XXBYTE_LLVMBC_FIELD_FLAG_LOSSY) == 0 || xxbyte_fmt_char(fmt, '!'));
            }
            break;
        case XXBYTE_LLVMBC_FIELD_ABBREV_OP:
            ok = xxbyte_fmt_str(fmt, w->pad_index ? ", " : " ");
            w->pad_index = 1;
            if (!ok) {
                break;
            }
            switch (f->op) {
                case XXBYTE_LLVMBC_OP_LITERAL:
                    ok = xxbyte_fmt_str(fmt, "lit(") && fmt_number(fmt, f->value, f->chunks, f->flags) && xxbyte_fmt_char(fmt, ')');
                    break;
                case XXBYTE_LLVMBC_OP_FIXED:
                    ok = xxbyte_fmt_str(fmt, "fixed(") && fmt_number(fmt, f->value, f->chunks, f->flags) && xxbyte_fmt_char(fmt, ')');
                    break;
                case XXBYTE_LLVMBC_OP_VBR:
                    ok = xxbyte_fmt_str(fmt, "vbr(") && fmt_number(fmt, f->value, f->chunks, f->flags) && xxbyte_fmt_char(fmt, ')');
                    break;
                case XXBYTE_LLVMBC_OP_ARRAY: ok = xxbyte_fmt_str(fmt, "array"); break;
                case XXBYTE_LLVMBC_OP_CHAR6: ok = xxbyte_fmt_str(fmt, "char6"); break;
                default: ok = xxbyte_fmt_str(fmt, "blob"); break;
            }
            break;
        case XXBYTE_LLVMBC_FIELD_VALUE:
            if ((f->flags & XXBYTE_LLVMBC_FIELD_FLAG_ELEMENT) && f->kind == XXBYTE_LLVMBC_OP_CHAR6) {
                if (w->char_count == w->char_capacity) {
                    size_t cap = w->char_capacity ? w->char_capacity * 2u : 64u;
                    uint8_t *grown = (uint8_t *)xx_mem_realloc(w->chars, cap);
                    if (grown == NULL) {
                        ok = 0;
                        break;
                    }
                    w->chars = grown;
                    w->char_capacity = cap;
                }
                w->chars[w->char_count++] = (uint8_t)f->value;
                break;
            }
            ok = fmt_sep(w) && fmt_number(fmt, f->value, f->chunks, f->flags);
            break;
        case XXBYTE_LLVMBC_FIELD_ARRAY_LENGTH:
            if (f->flags & (XXBYTE_LLVMBC_FIELD_FLAG_NONCANONICAL | XXBYTE_LLVMBC_FIELD_FLAG_LOSSY)) {
                ok = xxbyte_fmt_printf(fmt, ", alen@%u", (unsigned)f->chunks) && ((f->flags & XXBYTE_LLVMBC_FIELD_FLAG_LOSSY) == 0 || xxbyte_fmt_char(fmt, '!'));
            }
            {
                const xxbyte_llvmbc_abbrev *a = xxbyte_llvmbc_instruction_abbrev(w->insn);
                w->in_char6 = a != NULL && a->op_count >= 2u && a->ops[a->op_count - 1u].kind == XXBYTE_LLVMBC_OP_CHAR6;
            }
            break;
        case XXBYTE_LLVMBC_FIELD_BLOB_LENGTH:
            if (f->flags & (XXBYTE_LLVMBC_FIELD_FLAG_NONCANONICAL | XXBYTE_LLVMBC_FIELD_FLAG_LOSSY)) {
                ok = xxbyte_fmt_printf(fmt, ", blen@%u", (unsigned)f->chunks) && ((f->flags & XXBYTE_LLVMBC_FIELD_FLAG_LOSSY) == 0 || xxbyte_fmt_char(fmt, '!'));
            }
            w->pad_index = 0;
            break;
        case XXBYTE_LLVMBC_FIELD_PAD:
            if (f->value != 0) {
                ok = xxbyte_fmt_printf(fmt, ", %s=0x%llx", w->pad_index == 0 ? "bpad" : "apad", (unsigned long long)f->value);
            }
            ++w->pad_index;
            break;
        case XXBYTE_LLVMBC_FIELD_BLOB: {
            const uint8_t *data = w->insn->code + ((f->bit - (w->insn->address - (w->insn->address & 7u))) >> 3);
            ok = fmt_sep(w) && xxbyte_llvmbc_fmt_string(fmt, data, (size_t)f->value);
            break;
        }
        default:
            break;
    }
    if (!ok) {
        w->ok = 0;
    }
    return ok;
}

static int llvmbc_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    fmt_walk w;
    xxbyte_status s;

    switch (insn->id) {
        case XXBYTE_LLVMBC_ID_END_BLOCK:
            if (insn->operands[1].value != 0) {
                return xxbyte_fmt_printf(fmt, " pad=0x%llx", (unsigned long long)(uint64_t)insn->operands[1].value);
            }
            return 1;
        case XXBYTE_LLVMBC_ID_ENTER_SUBBLOCK:
            if (!xxbyte_fmt_char(fmt, ' ') || !fmt_name(fmt, insn, 1, 8) || !xxbyte_fmt_str(fmt, ", ") || !fmt_vbr_operand(fmt, &insn->operands[2], 4)
                || !xxbyte_fmt_printf(fmt, ", %llu", (unsigned long long)(uint64_t)insn->operands[3].value)) {
                return 0;
            }
            if (insn->operands[4].value != 0) {
                return xxbyte_fmt_printf(fmt, ", pad=0x%llx", (unsigned long long)(uint64_t)insn->operands[4].value);
            }
            return 1;
        case XXBYTE_LLVMBC_ID_ABBREV_RECORD:
            if (!xxbyte_fmt_printf(fmt, ".%u", (unsigned)insn->opcode)) {
                return 0;
            }
            break;
        default:
            break;
    }
    memset(&w, 0, sizeof(w));
    w.fmt = fmt;
    w.insn = insn;
    w.ok = 1;
    s = xxbyte_llvmbc_walk_fields(insn, fmt_field, &w);
    if (w.ok && s == XXBYTE_STATUS_OK && w.in_char6) {
        w.ok = xxbyte_fmt_str(fmt, ", ") && xxbyte_llvmbc_fmt_string(fmt, w.chars, w.char_count);
    }
    xx_mem_free(w.chars);
    return w.ok && s == XXBYTE_STATUS_OK;
}

/* --------------------------------------------------------------- names */

const char *xxbyte_llvmbc_block_name(uint32_t mode, uint32_t block_id)
{
    if (block_id >= xxbyte_llvmbc_block_name_count || (mode != XXBYTE_LLVMBC_MODE_IR && block_id != 0)) {
        return NULL;
    }
    return xxbyte_llvmbc_block_names[block_id];
}

const char *xxbyte_llvmbc_record_name(uint32_t mode, uint32_t block_id, uint64_t code)
{
    uint32_t lo = 0, hi = xxbyte_llvmbc_record_name_count;
    if (block_id > 0xFFFFu || code > 0xFFFFu || (mode != XXBYTE_LLVMBC_MODE_IR && block_id != 0)) {
        return NULL;
    }
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2u;
        const xxbyte_llvmbc_name *n = &xxbyte_llvmbc_record_names[mid];
        uint32_t key = ((uint32_t)n->block << 16) | n->code, want = (block_id << 16) | (uint32_t)code;
        if (key == want) {
            return n->name;
        }
        if (key < want) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return NULL;
}

int xxbyte_llvmbc_block_from_name(uint32_t mode, const char *name, uint32_t *block_id)
{
    uint32_t i;
    if (name == NULL || block_id == NULL) {
        return 0;
    }
    for (i = 0; i < xxbyte_llvmbc_block_name_count; ++i) {
        const char *n = xxbyte_llvmbc_block_name(mode, i);
        if (n != NULL && strcmp(n, name) == 0) {
            *block_id = i;
            return 1;
        }
    }
    return 0;
}

int xxbyte_llvmbc_record_from_name(uint32_t mode, uint32_t block_id, const char *name, uint64_t *code)
{
    uint32_t i;
    if (name == NULL || code == NULL || (mode != XXBYTE_LLVMBC_MODE_IR && block_id != 0)) {
        return 0;
    }
    for (i = 0; i < xxbyte_llvmbc_record_name_count; ++i) {
        const xxbyte_llvmbc_name *n = &xxbyte_llvmbc_record_names[i];
        if (n->block == block_id && strcmp(n->name, name) == 0) {
            *code = n->code;
            return 1;
        }
    }
    return 0;
}

const char *xxbyte_llvmbc_mode_name(uint32_t mode)
{
    return mode == XXBYTE_LLVMBC_MODE_IR ? "ir" : mode == XXBYTE_LLVMBC_MODE_GENERIC ? "generic" : NULL;
}

xxbyte_status xxbyte_llvmbc_mode_from_name(const char *name, uint32_t *mode)
{
    if (name == NULL || mode == NULL) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    if (strcmp(name, "ir") == 0 || strcmp(name, "llvm") == 0) {
        *mode = XXBYTE_LLVMBC_MODE_IR;
    } else if (strcmp(name, "generic") == 0 || strcmp(name, "bitstream") == 0) {
        *mode = XXBYTE_LLVMBC_MODE_GENERIC;
    } else {
        return XXBYTE_STATUS_UNSUPPORTED_MODE;
    }
    return XXBYTE_STATUS_OK;
}

const xxbyte_family_ops xxbyte_llvmbc_ops = {
    XXBYTE_FAMILY_LLVMBC, XXBYTE_LLVMBC_MODE_DEFAULT, llvmbc_check_mode, llvmbc_decode, NULL, llvmbc_format_operands, NULL, xxbyte_llvmbc_list_file,
};

#endif
