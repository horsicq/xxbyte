/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_DECODE_FIELDS_H
#define XXBYTE_DECODE_FIELDS_H

#include <xxbyte/xxbyte_common.h>
#include <string.h>

/* Unaligned readers. Callers check bounds first. */
static inline uint16_t xxbyte_u16le(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static inline uint32_t xxbyte_u32le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline uint64_t xxbyte_u64le(const uint8_t *p)
{
    return (uint64_t)xxbyte_u32le(p) | ((uint64_t)xxbyte_u32le(p + 4) << 32);
}

static inline uint16_t xxbyte_u16be(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static inline uint32_t xxbyte_u32be(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

/* Sign-extends the low bits of value. */
static inline int64_t xxbyte_sext(uint64_t value, unsigned bits)
{
    uint64_t sign = UINT64_C(1) << (bits - 1);
    value &= (bits >= 64) ? ~UINT64_C(0) : ((UINT64_C(1) << bits) - 1);
    return (int64_t)((value ^ sign) - sign);
}

static inline xxbyte_operand *xxbyte_add_operand(xxbyte_instruction *instruction, xxbyte_operand_type type, uint32_t size, int64_t value)
{
    xxbyte_operand *operand;

    if (instruction->operand_count >= XXBYTE_MAX_OPERANDS) {
        return NULL;
    }
    operand = &instruction->operands[instruction->operand_count++];
    memset(operand, 0, sizeof(*operand));
    operand->type = (uint8_t)type;
    operand->size = size;
    operand->value = value;
    return operand;
}

static inline xxbyte_operand *xxbyte_add_index(xxbyte_instruction *instruction, xxbyte_index_kind kind, uint32_t size, int64_t value)
{
    xxbyte_operand *operand = xxbyte_add_operand(instruction, XXBYTE_OPERAND_INDEX, size, value);
    if (operand != NULL) {
        operand->kind = (uint8_t)kind;
    }
    return operand;
}

#endif
