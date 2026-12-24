/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_SPIRV_INTERNAL_H
#define XXBYTE_SPIRV_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_SPIRV

#include "xxbyte/xxbyte_spirv.h"

/* Operand kinds of the grammar tables (src/xxbyte_spirv_tables.c). */
#define SPV_OK_RTYPE 1u  /* result type <id> */
#define SPV_OK_RESULT 2u /* result <id> */
#define SPV_OK_ID 3u     /* <id> */
#define SPV_OK_LIT 4u    /* literal 32-bit integer */
#define SPV_OK_STR 5u    /* NUL-terminated literal string */
#define SPV_OK_ENUM 6u   /* value enum (enum_kind), its parameters follow */
#define SPV_OK_MASK 7u   /* bit enum (enum_kind), parameters of each set bit follow */
#define SPV_OK_CTXNUM 8u /* literal number typed by the result type */
#define SPV_OK_EXTSET 9u /* <id> of an OpExtInstImport */
#define SPV_OK_EXTNUM 10u /* extended instruction number, its operands follow */
#define SPV_OK_SPECOP 11u /* opcode of OpSpecConstantOp, its operands follow */
#define SPV_OK_SWLIT 12u  /* OpSwitch literal typed by the selector */
#define SPV_OK_F32 13u    /* literal 32-bit float (LiteralFloat) */

/* Quantifiers: one; optional group of `group` operands; group repeated
 * while words remain; member of the preceding group. */
#define SPV_Q_ONE 0u
#define SPV_Q_OPT 1u
#define SPV_Q_STAR 2u
#define SPV_Q_GROUP 3u

#define SPV_OPF_TYPE 0x01u   /* declares a type (spirv-dis' notion) */
#define SPV_OPF_SPECOP 0x02u /* allowed in OpSpecConstantOp */

typedef xxbyte_spirv_operand_desc spv_operand_desc;

typedef struct spv_opcode_desc {
    uint16_t opcode;
    uint8_t flags;
    uint8_t count;
    uint16_t first;
    const char *name;
} spv_opcode_desc;

typedef struct spv_enum_value {
    uint32_t value;
    uint16_t first;
    uint8_t count;
    const char *name;
} spv_enum_value;

typedef struct spv_enum_kind {
    const char *name;
    const spv_enum_value *values;
    uint16_t count;
    uint8_t mask;
} spv_enum_kind;

typedef struct spv_ext_inst {
    uint32_t number;
    uint16_t first;
    uint8_t count;
    const char *name;
} spv_ext_inst;

typedef struct spv_ext_set {
    const char *grammar;  /* the import name the grammar was probed with */
    const char *match;    /* exact import name, or prefix */
    uint8_t prefix;
    uint8_t nonsemantic;  /* unknown numbers print as numbers with <id> operands */
    const spv_ext_inst *insts;
    uint16_t count;
} spv_ext_set;

typedef struct spv_generator {
    uint16_t tool;
    const char *name;
} spv_generator;

extern const spv_operand_desc spv_operands[];
extern const uint32_t spv_operand_count;
extern const spv_opcode_desc spv_opcodes[];
extern const uint32_t spv_opcode_count;
extern const spv_enum_kind spv_enum_kinds[];
extern const uint32_t spv_enum_kind_count;
extern const uint16_t spv_enum_decoration, spv_enum_storage_class, spv_enum_fp_encoding, spv_enum_execution_model, spv_enum_source_language,
    spv_enum_capability;
extern const spv_ext_set spv_ext_sets[];
extern const uint32_t spv_ext_set_count;
extern const spv_generator spv_generators[];
extern const uint32_t spv_generator_count;

const spv_opcode_desc *xxbyte_spirv_find_opcode(uint32_t opcode);
const spv_enum_value *xxbyte_spirv_find_enum(uint32_t kind, uint32_t value);
const spv_ext_inst *xxbyte_spirv_find_ext(uint32_t set, uint32_t number);
/* Index of the extended set spirv-dis uses for an import name, or -1. */
int xxbyte_spirv_match_set(const char *name, size_t length);

/* Literal number formats: class | width << 8 | encoding << 40. */
#define SPV_NUM_RAW 0u     /* no type known: hex words */
#define SPV_NUM_UINT 1u
#define SPV_NUM_SINT 2u
#define SPV_NUM_FLOAT 3u
#define SPV_NUM_ENCODED 4u /* OpTypeFloat with an FP encoding operand */
#define SPV_NUM_MAKE(cls, width, enc) ((uint64_t)(cls) | ((uint64_t)(width) << 8) | ((uint64_t)(enc) << 40))
#define SPV_NUM_CLASS(f) ((uint32_t)((f) & 0xFFu))
#define SPV_NUM_WIDTH(f) ((uint32_t)(((f) >> 8) & 0xFFFFFFFFu))
#define SPV_NUM_ENCODING(f) ((uint32_t)((f) >> 40))
/* FP encoding values (the FP encoding operand). */
#define SPV_FP_BFLOAT16 0u
#define SPV_FP_E4M3 4214u
#define SPV_FP_E5M2 4215u
#define SPV_FP_E2M3 4223u
#define SPV_FP_E3M2 4224u
#define SPV_FP_E2M1 4225u
#define SPV_FP_E8M0 4226u
#define SPV_FP_MXINT8 4227u

uint32_t xxbyte_spirv_number_words(uint64_t format);
int xxbyte_spirv_print_number(xx_buf_t *out, uint64_t format, const uint32_t *words, uint32_t count);
int xxbyte_spirv_hexfloat(xx_buf_t *out, uint64_t bits, unsigned exp_bits, unsigned frac_bits, int has_sign);
int xxbyte_spirv_print_float32(xx_buf_t *out, uint32_t bits);
int xxbyte_spirv_print_float64(xx_buf_t *out, uint64_t bits);

/* One logical operand, as the walk reports it. */
typedef struct spv_item {
    uint32_t kind;      /* SPV_OK_* */
    uint32_t enum_kind; /* for ENUM / MASK */
    uint32_t word;      /* index of its first word in the instruction */
    uint32_t count;     /* words */
    uint64_t format;    /* CTXNUM / SWLIT: SPV_NUM_* format */
} spv_item;

typedef int (*spv_item_fn)(void *user, const spv_item *item);

/* What the walk needs to know about the module. */
typedef struct spv_walk_info {
    uint64_t ctx_format;   /* OpConstant / OpSpecConstant literal */
    uint64_t switch_format; /* OpSwitch literals */
    int ext_set;           /* OpExtInst: spv_ext_sets index, -1 unknown */
} spv_walk_info;

/* Reads word i (host order) of an instruction. */
static inline uint32_t xxbyte_spirv_word(const uint8_t *p, uint32_t i, int big)
{
    const uint8_t *q = p + 4u * (size_t)i;
    return big ? ((uint32_t)q[0] << 24) | ((uint32_t)q[1] << 16) | ((uint32_t)q[2] << 8) | q[3]
               : ((uint32_t)q[3] << 24) | ((uint32_t)q[2] << 16) | ((uint32_t)q[1] << 8) | q[0];
}

/*
 * Walks the operands of the instruction at code (word_count words, opcode
 * desc op) and calls fn for each in order. Returns XXBYTE_STATUS_OK, or
 * XXBYTE_STATUS_INVALID_INSTRUCTION for anything spirv-dis rejects at this
 * level (missing or extra words, unterminated strings, unknown enum values
 * and mask bits, unknown OpSpecConstantOp opcodes and extended instruction
 * numbers), or the first nonzero fn result.
 */
xxbyte_status xxbyte_spirv_walk(const uint8_t *code, uint32_t word_count, int big, const spv_opcode_desc *op, const spv_walk_info *info, spv_item_fn fn,
                                void *user);

/* Appends a literal string operand as spirv-dis prints it ("a\"b"). */
int xxbyte_spirv_print_string(xx_buf_t *out, const uint8_t *code, uint32_t word, uint32_t count, int big);
/* The string operand's bytes (without the NUL) into dst (capacity bytes,
 * always NUL-terminated); returns the full length. */
size_t xxbyte_spirv_get_string(const uint8_t *code, uint32_t word, uint32_t count, int big, char *dst, size_t capacity);

/* Names an id for the formatter: the resolver's text or "%<id>". */
int xxbyte_spirv_print_id(xxbyte_fmt *fmt, const xxbyte_instruction *insn, uint32_t id);

#endif
#endif
