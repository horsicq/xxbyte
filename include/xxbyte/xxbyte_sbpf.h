/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_SBPF_H
#define XXBYTE_XXBYTE_SBPF_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_SBPF
#error "the Solana sBPF decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Solana sBPF (XXBYTE_FAMILY_SBPF): the instruction set of Solana on-chain
 * programs, SBPFv0 to SBPFv4, as the anza-xyz solana-sbpf crate 0.32.0
 * (Apache-2.0) defines it: opcodes from ebpf.rs, the per-version gates of
 * SBPFVersion (program.rs), the instruction checks of RequisiteVerifier
 * (verifier.rs) and the text of disassembler.rs; the crate was read for
 * facts and runs as the test oracle (tools/sbpf/README.md). This family is
 * independent of XXBYTE_FAMILY_EBPF (whose sBPF modes follow crate 0.28).
 *
 *   v0  the original "BPF loader" ISA: 64- and 32-bit ALU, neg, le/be,
 *       lddw (two slots), ldx/st/stx, the JMP class, call by hash, callx
 *       with the register number in imm, exit
 *   v1  SIMD-0166: also "add64 r10, imm" (imm a multiple of 64)
 *   v2  v1 with SIMD-0174 (the PQR class lmul/uhmul/shmul/udiv/urem/sdiv/
 *       srem replaces mul, div and mod; neg is gone) and SIMD-0173 (lddw
 *       and le are gone, hor64 appears, the loads move to the ALU32 class
 *       and the stores to the ALU64 class, callx takes src_reg)
 *   v3  the v0 encoding without add64 r10, plus SIMD-0178 static syscalls
 *       (call src_reg 0 = syscall by hash, src_reg 1 = pc-relative call),
 *       SIMD-0377 JMP32 (jeq32 .. jsle32) and callx taking dst_reg
 *   v4  v3's instruction set (SIMD-0177 changes memory alignment only)
 *
 * Modes: bits 0..3 the version (XXBYTE_SBPF_MODE_V0 .. V4), plus
 * XXBYTE_SBPF_MODE_STRICT. Without STRICT an instruction decodes whenever
 * the crate's disassembler has a text for it (any register numbers and
 * immediates); with STRICT it must also pass RequisiteVerifier's checks
 * for one instruction: src_reg <= r10; dst_reg <= r9, or r10 as the base of
 * a store or (v1, v2) in "add64 r10, imm" with imm % 64 == 0; no division
 * or remainder by an immediate 0; shift immediates 0..31 / 0..63; le/be
 * widths 16, 32, 64; callx registers r0..r9; the second slot of lddw has
 * opcode 0 and exists. Jump targets are a program property:
 * xxbyte_sbpf_verify checks a whole program as the crate does.
 *
 * Text (disassemble_instruction; immediates signed decimal, offsets signed
 * hex, the lddw value unsigned hex):
 *
 *   add64 r1, -5        mov32 r2, r3        neg64 r1       le16 r1
 *   lddw r1, 0x100000020                    hor64 r1, 16   lmul64 r1, r2
 *   ldxw r1, [r2+0x4]   stdw [r10-0x8], 5   stxb [r1+0x0], r2
 *   jeq r1, 5, lbb_7    ja lbb_3            jsle32 r1, r2, lbb_9
 *   syscall sol_log_    syscall -12         call lbb_12    callx r3   exit
 *
 * Branch targets print as the crate's block label "lbb_<slot>", slot =
 * target address / 8 (so decode at address 8 * instruction index, the
 * program starting at 0); a negative target prints "[invalid]". le/be with
 * a width other than 16, 32, 64 print as the crate prints them ("le7 r1",
 * mnemonic "le"/"be"). callx shows src_reg (v2), dst_reg (v3, v4) or the
 * low byte of imm (v0, v1). A call by hash is "syscall" with the name of
 * one of the syscalls the Agave loader registers (xxbyte_sbpf_syscall_name)
 * or the signed immediate; in v3/v4 src_reg 0 is such a syscall, src_reg 1
 * "call lbb_<slot>" with slot = (index + imm + 1) mod 2^32, and any other
 * src_reg "call <imm>".
 *
 * Operands: REGISTER (value = number 0..15, size 1), IMMEDIATE (imm, size 4,
 * SIGNED; the lddw value, size 8; the le/be width, IMPLICIT when it is part
 * of the mnemonic), MEMORY (kind = base register, value = signed offset,
 * size = access width), BRANCH (value = absolute target address, extra =
 * the encoded offset or call immediate) and INDEX XXBYTE_SBPF_INDEX_SYSCALL
 * (value = the hash as a signed 32-bit number). The resolver sees BRANCH
 * and INDEX operands and replaces the label or syscall text.
 * Groups: ja JUMP|STOP, conditional jumps CONDITIONAL, call/syscall/callx
 * CALL, exit RETURN|STOP. lddw is 16 bytes (v0, v1, v3, v4), everything
 * else 8; opcodes the crate prints as "unknown" are
 * XXBYTE_STATUS_INVALID_INSTRUCTION.
 *
 * Containers (xxbyte_disasm_file):
 *
 *   - an ELF file (\x7FELF): what the crate prints for
 *     Executable::load + Analysis::from_executable + Analysis::disassemble
 *     with symbol and section labels enabled: a "; version Vn" line, then
 *     the program with function labels (preceded by an empty line), block
 *     labels where the crate prints them and four-space indented
 *     instructions. v0..v2: the .text section with the loader's relocations
 *     applied (R_BPF_64_64 / R_BPF_64_RELATIVE lddw addresses, calls patched
 *     to function and syscall hashes, pc-relative calls registered as
 *     "function_<pc>", .symtab functions, "entrypoint"); v3, v4: the
 *     bytecode PT_LOAD with .symtab labels. Functions the control-flow
 *     analysis finds get "function_<pc>", Rust legacy symbols are demangled
 *     as the crate's labels are. The version is e_flags (0..4; another value
 *     lists as the single line "; error: UnsupportedSBPFVersion", as the
 *     crate's ElfError); the mode argument's version is ignored for ELF
 *     files. A file that is not ELF64 little-endian, or has no .text (v0..
 *     v2) or bytecode segment (v3, v4), lists as one "; error: ..." line.
 *     Limitation: the rest of the loader's ELF validation is not repeated,
 *     so other files the crate rejects (ElfError) are still listed.
 *   - anything else: a raw program in the mode's version, one line
 *     "<index>: <text>" per instruction as disassemble_instruction prints
 *     it with every slot labelled lbb_<index> (targets outside the program
 *     "[invalid]", v3 calls to slots outside it print their immediate);
 *     opcodes without an instruction print "unknown opcode=0x..", an lddw
 *     in the last slot "<truncated lddw>"; bytes after the last whole slot
 *     are ignored.
 *
 * The listing flags do not apply.
 */

#define XXBYTE_SBPF_MODE_VERSION_MASK 0x0Fu
#define XXBYTE_SBPF_MODE_V0 0u
#define XXBYTE_SBPF_MODE_V1 1u
#define XXBYTE_SBPF_MODE_V2 2u
#define XXBYTE_SBPF_MODE_V3 3u
#define XXBYTE_SBPF_MODE_V4 4u
#define XXBYTE_SBPF_MODE_STRICT 0x10u
#define XXBYTE_SBPF_MODE_DEFAULT XXBYTE_SBPF_MODE_V3
#define XXBYTE_SBPF_VERSION_MAX 4u

#define XXBYTE_SBPF_SLOT_SIZE 8u

/* Index kinds. */
#define XXBYTE_SBPF_INDEX_SYSCALL (XXBYTE_INDEX_FAMILY_FIRST + 0)

/* Instruction formats (xxbyte_sbpf_opcode_format). */
#define XXBYTE_SBPF_FMT_NONE 0u
#define XXBYTE_SBPF_FMT_ALU_K 1u   /* add64 r1, 5 */
#define XXBYTE_SBPF_FMT_ALU_X 2u   /* add64 r1, r2 */
#define XXBYTE_SBPF_FMT_NEG 3u     /* neg64 r1 */
#define XXBYTE_SBPF_FMT_END 4u     /* le16 r1 */
#define XXBYTE_SBPF_FMT_LDDW 5u    /* lddw r1, 0x10 */
#define XXBYTE_SBPF_FMT_LDX 6u     /* ldxw r1, [r2+0x4] */
#define XXBYTE_SBPF_FMT_ST 7u      /* stw [r1+0x4], 5 */
#define XXBYTE_SBPF_FMT_STX 8u     /* stxw [r1+0x4], r2 */
#define XXBYTE_SBPF_FMT_JA 9u      /* ja lbb_5 */
#define XXBYTE_SBPF_FMT_JCC_K 10u  /* jeq r1, 5, lbb_5 */
#define XXBYTE_SBPF_FMT_JCC_X 11u  /* jeq r1, r2, lbb_5 */
#define XXBYTE_SBPF_FMT_CALL 12u   /* syscall sol_log_ / call lbb_5 / call 5 */
#define XXBYTE_SBPF_FMT_CALLX 13u  /* callx r1 */
#define XXBYTE_SBPF_FMT_EXIT 14u   /* exit */

/* The crate's mnemonic of an opcode byte in a version ("add64", "le" for
 * the byte-swaps, "call" for the call by immediate), or NULL when the
 * disassembler prints it as "unknown". */
XXBYTE_API const char *xxbyte_sbpf_opcode_name(uint32_t version, uint32_t opcode);
/* XXBYTE_SBPF_FMT_* of an opcode in a version, 0 for unknown ones. */
XXBYTE_API uint32_t xxbyte_sbpf_opcode_format(uint32_t version, uint32_t opcode);

/* murmur3-32 with seed 0 (ebpf::hash_symbol_name): the key of a syscall
 * name, and of a function pc (its 8 little-endian bytes) in v0..v2. */
XXBYTE_API uint32_t xxbyte_sbpf_hash(const void *data, size_t size);
/* The name of the syscall with this hash, one of the names the Agave
 * loader registers (for example 0x207559BD "sol_log_"), or NULL. */
XXBYTE_API const char *xxbyte_sbpf_syscall_name(uint32_t hash);
/* The number of known syscall names and the i-th one (or NULL). */
XXBYTE_API size_t xxbyte_sbpf_syscall_count(void);
XXBYTE_API const char *xxbyte_sbpf_syscall_at(size_t index);

/* "v0" .. "v4", with "-strict"; NULL for an invalid mode. */
XXBYTE_API const char *xxbyte_sbpf_mode_name(uint32_t mode);
/* Parses "sbpf" (v3), "v0".."v4" or "sbpfv0".."sbpfv4", optionally with
 * "-strict" (case-insensitive). */
XXBYTE_API xxbyte_status xxbyte_sbpf_mode_from_name(const char *name, uint32_t *mode);

/*
 * RequisiteVerifier::verify on a whole program (version 0..4, the mode's
 * STRICT bit ignored), with the crate's default Config (unregistered static
 * syscalls allowed). Returns XXBYTE_STATUS_OK, or
 * XXBYTE_STATUS_INVALID_INSTRUCTION and the VerifierError as the crate's
 * Debug prints it ("DivisionByZero(3)", "JumpOutOfCode(7, 2)",
 * "UnknownOpCode(255, 0)", "NoProgram", ...) in error (when not NULL,
 * NUL-terminated, truncated to error_size).
 */
XXBYTE_API xxbyte_status xxbyte_sbpf_verify(uint32_t version, const uint8_t *program, size_t size, char *error, size_t error_size);

#ifdef __cplusplus
}
#endif

#endif
