/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_CBPF_H
#define XXBYTE_XXBYTE_CBPF_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_CBPF
#error "the classic BPF decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Classic BPF (cBPF): the packet filter programs of BSD bpf(4), Linux
 * socket filters (SO_ATTACH_FILTER, struct sock_filter) and seccomp. Every
 * instruction is 8 bytes, struct bpf_insn / struct sock_filter in the byte
 * order of the host that runs it:
 *
 *     uint16_t code; uint8_t jt; uint8_t jf; uint32_t k;
 *
 * This is not eBPF (XXBYTE_FAMILY_EBPF): the extended BPF of the Linux
 * kernel has a different instruction format.
 *
 * Modes: bit 0 is the byte order of code and k, bit 1 the dialect.
 *   XXBYTE_CBPF_MODE_LINUX_LE  little-endian, Linux names (default)
 *   XXBYTE_CBPF_MODE_LINUX_BE  big-endian, Linux names
 *   XXBYTE_CBPF_MODE_BSD_LE    little-endian, BSD
 *   XXBYTE_CBPF_MODE_BSD_BE    big-endian, BSD
 * The dialects decode the same 49 opcodes. In the Linux dialect an absolute
 * load (ld/ldh/ldb [k]) of one of the 16 ancillary words SKF_AD_OFF + 0 ..
 * + 60 (k = 0xFFFFF000 ...) prints the name libpcap gives it ("[proto]",
 * "[vlan_tci]"); the BSD dialect prints every load numerically.
 *
 * Text: libpcap's bpf_image, as "tcpdump -d" prints it, without the "(NNN)
 * " instruction number in front: the mnemonic is padded to 8 columns, a
 * conditional jump's operand to 16, then "jt T\tjf F" with T and F the
 * absolute instruction numbers of the targets:
 *
 *     ldh      [12]
 *     jeq      #0x800           jt 2	jf 5
 *     ldxb     4*([14]&0xf)
 *     ld       [x + 14]
 *     ret      #262144
 *
 * Instruction numbers are address / 8 (a C int, as libpcap computes them),
 * so give each instruction its byte offset from the start of the program.
 * Constants print as libpcap prints them: "#0x%x" for ld/ldx/or/and/xor
 * and the jump comparisons, signed decimal for add, sub, mul, div, mod,
 * lsh, rsh, ret, the packet offsets and the M[] slots.
 *
 * Opcodes that libpcap prints as "unimp" (every code that is not one of the
 * 49) are XXBYTE_STATUS_INVALID_INSTRUCTION. Fields that an instruction
 * does not use (jt and jf outside the conditional jumps, k of tax, txa,
 * neg, ret of A (0x16), the x forms and #pktlen) are not shown; with
 * XXBYTE_FORMAT_EXACT the nonzero ones follow as " {jt=1, jf=2, k=0x5}" so
 * that the text reads back exactly (xxasm).
 *
 * Operands:
 *   ld/ldx #k, ALU #k, ret #k, the jump comparison #k
 *                     IMMEDIATE k (size 4)
 *   x                 REGISTER XXBYTE_CBPF_REG_X (ALU and jumps with x)
 *   ret of A ("ret")  REGISTER XXBYTE_CBPF_REG_A with the IMPLICIT flag
 *   [k], [x + k]      MEMORY, kind XXBYTE_CBPF_BASE_ABS / _IND, value the
 *                     signed offset, size 4/2/1 (ld/ldh/ldb)
 *   4*([k]&0xf)       MEMORY kind XXBYTE_CBPF_BASE_MSH, size 1
 *   M[k]              INDEX XXBYTE_CBPF_INDEX_SCRATCH, value k
 *   #pktlen           no operand
 *   jt, jf, ja        BRANCH: address + 8 * (1 + jt/jf/k)
 * Groups: ja is JUMP | STOP, the conditional jumps CONDITIONAL, ret
 * RETURN | STOP.
 *
 * The resolver is called for BRANCH operands; its text replaces the
 * instruction number.
 */
#define XXBYTE_CBPF_MODE_FLAG_BE 0x1u
#define XXBYTE_CBPF_MODE_FLAG_BSD 0x2u
#define XXBYTE_CBPF_MODE_LINUX_LE 0x0u
#define XXBYTE_CBPF_MODE_LINUX_BE 0x1u
#define XXBYTE_CBPF_MODE_BSD_LE 0x2u
#define XXBYTE_CBPF_MODE_BSD_BE 0x3u
#define XXBYTE_CBPF_MODE_DEFAULT XXBYTE_CBPF_MODE_LINUX_LE

#define XXBYTE_CBPF_INSN_SIZE 8u

#define XXBYTE_CBPF_REG_A 0u
#define XXBYTE_CBPF_REG_X 1u

#define XXBYTE_CBPF_BASE_ABS 0u
#define XXBYTE_CBPF_BASE_IND 1u
#define XXBYTE_CBPF_BASE_MSH 2u

#define XXBYTE_CBPF_INDEX_SCRATCH (XXBYTE_INDEX_FAMILY_FIRST + 0)

/* The Linux ancillary data area: absolute loads at SKF_AD_OFF + 4 * n. */
#define XXBYTE_CBPF_SKF_AD_OFF 0xFFFFF000u
#define XXBYTE_CBPF_SKF_AD_COUNT 16u

/* The decoded fields of one instruction. */
typedef struct xxbyte_cbpf_insn {
    uint16_t code;
    uint8_t jt;
    uint8_t jf;
    uint32_t k;
} xxbyte_cbpf_insn;

/* Reads the 8 bytes at p in the byte order of mode (not checked). */
XXBYTE_API xxbyte_cbpf_insn xxbyte_cbpf_read(uint32_t mode, const uint8_t *p);
/* Writes insn as 8 bytes in the byte order of mode. */
XXBYTE_API void xxbyte_cbpf_write(uint32_t mode, const xxbyte_cbpf_insn *insn, uint8_t *p);
/* Nonzero for the 49 opcodes the decoder accepts. */
XXBYTE_API int xxbyte_cbpf_code_valid(uint16_t code);
/* Fields of code that it uses: bit 0 jt and jf, bit 1 k; 0 when it uses
 * neither or is invalid. */
XXBYTE_API uint32_t xxbyte_cbpf_code_fields(uint16_t code);
#define XXBYTE_CBPF_FIELD_JUMPS 0x1u
#define XXBYTE_CBPF_FIELD_K 0x2u
/* The Linux ancillary word name for offset index n (0..15, "proto" ...
 * "vlan_tpid"), or NULL. */
XXBYTE_API const char *xxbyte_cbpf_ancillary_name(uint32_t n);

/* Mode names "linux-le", "linux-be", "bsd-le", "bsd-be"; NULL for an
 * invalid mode. xxbyte_cbpf_mode_from_name also takes "le", "be",
 * "linux", "bsd" (little-endian) and "seccomp" (linux-le). */
XXBYTE_API const char *xxbyte_cbpf_mode_name(uint32_t mode);
XXBYTE_API xxbyte_status xxbyte_cbpf_mode_from_name(const char *name, uint32_t *mode);

/*
 * Reads a program in the text forms tcpdump writes: "tcpdump -ddd" (the
 * instruction count, then one "code jt jf k" line of decimal numbers per
 * instruction; this is also what iptables' xt_bpf and "bpf_asm" take, with
 * commas allowed between the numbers) or "tcpdump -dd" (C initialisers
 * "{ 0x28, 0, 0, 0x0000000c },"). Writes the instructions to insns[0 ..
 * capacity) and sets *count. XXBYTE_STATUS_INVALID_INSTRUCTION when text is
 * neither (or a -ddd count does not match), XXBYTE_STATUS_OUT_OF_MEMORY
 * when capacity is too small (text_size / 8 always suffices), insns may be
 * NULL with capacity 0 to count.
 */
XXBYTE_API xxbyte_status xxbyte_cbpf_parse_text(const uint8_t *text, size_t text_size, xxbyte_cbpf_insn *insns, size_t capacity, size_t *count);

/*
 * Container listing (xxbyte_disasm_file, "xxbyte_cli -f cbpf -F"): a
 * program as raw instructions (struct sock_filter[] / struct bpf_insn[])
 * or as tcpdump -ddd / -dd text. The listing is a header line, then one
 * line per instruction with the instruction number in front, so that with
 * XXBYTE_LISTING_NO_ADDRESS | XXBYTE_LISTING_NO_BYTES the body is exactly
 * what "tcpdump -d" prints:
 *
 *     ; classic BPF, 4 instructions, raw, linux-le
 *     00000000  28 00 00 00 0C 00 00 00  (000) ldh      [12]
 *     ...
 *
 * Bytes that do not decode are "db" lines (8 bytes, or the rest). With
 * XXBYTE_MODE_AUTO a raw program is read in the byte order in which more
 * instructions decode (little-endian on a tie) and the Linux dialect; text
 * is listed little-endian.
 */

#ifdef __cplusplus
}
#endif

#endif
