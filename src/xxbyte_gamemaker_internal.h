/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_GAMEMAKER_INTERNAL_H
#define XXBYTE_GAMEMAKER_INTERNAL_H

#include "xxbyte_internal.h"

#if XXBYTE_USE_GAMEMAKER

/* Instruction shapes. */
#define GM_SHAPE_BINARY 1u /* conv, arithmetic: two types */
#define GM_SHAPE_UNARY 2u  /* neg, not, ret, exit, popz: one type */
#define GM_SHAPE_CMP 3u
#define GM_SHAPE_POP 4u
#define GM_SHAPE_PUSH 5u
#define GM_SHAPE_DUP 6u
#define GM_SHAPE_CALLV 7u
#define GM_SHAPE_CALL 8u
#define GM_SHAPE_BRANCH 9u
#define GM_SHAPE_BREAK 10u

#define GM_DROP 0xF00000u        /* the branch field of <drop> */
#define GM_DROP_OFFSET (-0x100000) /* a branch with this offset prints <drop> */

int xxbyte_gamemaker_mode_ok(uint32_t mode);
/* The id and shape of opcode op in mode (0 if undefined); *comparison gets
 * the comparison of an old (13/14) cmp opcode, else 0. */
uint32_t xxbyte_gamemaker_lookup(uint32_t mode, uint32_t op, uint32_t *shape, uint32_t *comparison);
uint32_t xxbyte_gamemaker_shape(uint32_t id);
/* The word the text of insn stands for (hidden fields zero, canonical opcode). */
uint32_t xxbyte_gamemaker_canonical(const xxbyte_instruction *insn);
/* The branch offset (words) of a branch word, as UTMT reads the low 24 bits:
 * 24-bit signed in versions 13/14; 15+ sign-extend from bit 22 and keep
 * bit 23 of a positive offset as a value bit. */
int32_t xxbyte_gamemaker_branch_offset(uint32_t mode, uint32_t word);
/* The offset is -0x100000, which UTMT prints as "<drop>" (any branch). */
int xxbyte_gamemaker_branch_is_drop(uint32_t mode, uint32_t word);

/* Decodes one instruction (mode checked). */
xxbyte_status xxbyte_gamemaker_decode_insn(uint32_t mode, const xxbyte_gamemaker_context *context, const uint8_t *code, size_t size, uint64_t address,
                                           xxbyte_instruction *insn);
/*
 * Appends everything after the mnemonic: UTMT's text (names, the trailing
 * blank of "push.f ") for an instruction decoded with a context or when
 * label is not NULL (which then prints branch targets), otherwise xxbyte's
 * lossless text.
 */
typedef int (*xxbyte_gamemaker_label_fn)(void *self, const xxbyte_instruction *insn, xx_buf_t *out);
int xxbyte_gamemaker_format_body(const xxbyte_instruction *insn, xxbyte_fmt *fmt, xxbyte_gamemaker_label_fn label, void *self);
/* A GameMaker string as UTMT prints it: quoted, '"' '\' CR LF escaped. */
int xxbyte_gamemaker_put_string(xx_buf_t *out, const char *data, size_t size);
/* A double as UTMT prints it (lossless: NaN payloads as "#0x..."). */
int xxbyte_gamemaker_put_double(xx_buf_t *out, uint64_t bits, int lossless);

xxbyte_status xxbyte_gamemaker_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out);

#endif

#endif
