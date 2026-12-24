/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#ifndef XXBYTE_XXBYTE_BTCSCRIPT_H
#define XXBYTE_XXBYTE_BTCSCRIPT_H

#include "xxbyte_common.h"

#if !XXBYTE_USE_BTCSCRIPT
#error "the Bitcoin Script decoder is disabled in this xxbyte build"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Bitcoin Script: the stack language of Bitcoin output scripts
 * (scriptPubKey), input scripts (scriptSig), P2SH redeem scripts, P2WSH
 * witness scripts and BIP 342 tapscript leaves. One decoded instruction is
 * one opcode byte and, for the push opcodes, its length field and data.
 *
 * Modes:
 *   XXBYTE_BTCSCRIPT_MODE_BASE       legacy, P2SH and witness v0 scripts
 *                                    (default)
 *   XXBYTE_BTCSCRIPT_MODE_TAPSCRIPT  BIP 342 tapscript: 0xBA is
 *                                    OP_CHECKSIGADD, and the opcodes 80, 98,
 *                                    126-129, 131-134, 137-138, 141-142,
 *                                    149-153 and 187-254 are OP_SUCCESSx
 *                                    (OP_SUCCESS80 ... OP_SUCCESS254)
 *
 * Every byte decodes; a push whose length field or data runs past the end
 * is XXBYTE_STATUS_TRUNCATED.
 *
 * Mnemonics: Bitcoin Core's opcode names (OP_0, OP_1NEGATE, OP_1 ...
 * OP_16, OP_NOP, OP_IF, ..., OP_CHECKLOCKTIMEVERIFY, OP_CHECKSEQUENCEVERIFY,
 * OP_NOP1, OP_NOP4 ... OP_NOP10, OP_CHECKSIGADD, OP_INVALIDOPCODE), the
 * disabled opcodes by name (OP_CAT ... OP_RSHIFT), the old template
 * pseudo-opcodes OP_SMALLINTEGER, OP_PUBKEYS, OP_PUBKEYHASH and OP_PUBKEY
 * (0xFA, 0xFB, 0xFD, 0xFE), OP_PUSHBYTES_1 ... OP_PUSHBYTES_75 for the
 * direct pushes, and OP_UNKNOWN<n> (decimal, as btcd names them) for the
 * other bytes without a name.
 *
 * Text: the mnemonic, then the pushed data in lowercase hexadecimal (none
 * for an empty push):
 *
 *     OP_DUP
 *     OP_HASH160
 *     OP_PUSHBYTES_20 89abcdefabbaabbaabbaabbaabbaabbaabbaabba
 *     OP_EQUALVERIFY
 *     OP_CHECKSIG
 *     OP_PUSHDATA1 0102
 *
 * The push opcode is part of the text, so non-minimal pushes read back
 * exactly (xxasm).
 *
 * Operands:
 *   OP_PUSHBYTES_n          BYTES: the data (value = 1, size = n)
 *   OP_PUSHDATA1/2/4        IMMEDIATE length (size 1/2/4), then BYTES
 *   OP_1NEGATE, OP_1..OP_16 IMMEDIATE -1, 1 .. 16 (IMPLICIT)
 * Groups: OP_IF and OP_NOTIF are CONDITIONAL, OP_ELSE JUMP (no target
 * operands: the matching OP_ELSE / OP_ENDIF follows from nesting),
 * OP_RETURN, and OP_SUCCESSx in tapscript, RETURN | STOP; OP_VERIFY, the
 * ...VERIFY opcodes, OP_CHECKLOCKTIMEVERIFY and OP_CHECKSEQUENCEVERIFY are
 * THROW (they may end the script); OP_VERIF, OP_VERNOTIF and the disabled
 * opcodes (outside tapscript) are THROW | STOP.
 */
#define XXBYTE_BTCSCRIPT_MODE_BASE 0u
#define XXBYTE_BTCSCRIPT_MODE_TAPSCRIPT 1u
#define XXBYTE_BTCSCRIPT_MODE_DEFAULT XXBYTE_BTCSCRIPT_MODE_BASE

#define XXBYTE_BTCSCRIPT_OP_0 0x00u
#define XXBYTE_BTCSCRIPT_OP_PUSHDATA1 0x4Cu
#define XXBYTE_BTCSCRIPT_OP_PUSHDATA2 0x4Du
#define XXBYTE_BTCSCRIPT_OP_PUSHDATA4 0x4Eu
#define XXBYTE_BTCSCRIPT_OP_1NEGATE 0x4Fu
#define XXBYTE_BTCSCRIPT_OP_1 0x51u
#define XXBYTE_BTCSCRIPT_OP_16 0x60u
#define XXBYTE_BTCSCRIPT_OP_RETURN 0x6Au
#define XXBYTE_BTCSCRIPT_OP_CHECKSIG 0xACu
#define XXBYTE_BTCSCRIPT_OP_CHECKMULTISIG 0xAEu
#define XXBYTE_BTCSCRIPT_OP_CHECKSIGADD 0xBAu

/* Properties of an opcode (xxbyte_btcscript_opcode_flags). */
#define XXBYTE_BTCSCRIPT_OPF_PUSH 0x0001u        /* pushes data: 0x00 .. 0x4E */
#define XXBYTE_BTCSCRIPT_OPF_NUMBER 0x0002u      /* OP_1NEGATE, OP_1 .. OP_16 */
#define XXBYTE_BTCSCRIPT_OPF_DISABLED 0x0004u    /* OP_CAT .. OP_RSHIFT: fail even when not executed (not in tapscript) */
#define XXBYTE_BTCSCRIPT_OPF_ALWAYS_FAIL 0x0008u /* OP_VERIF, OP_VERNOTIF: fail even when not executed */
#define XXBYTE_BTCSCRIPT_OPF_RESERVED 0x0010u    /* fails when executed (OP_RESERVED, OP_VER, ...; every unknown opcode) */
#define XXBYTE_BTCSCRIPT_OPF_SUCCESS 0x0020u     /* tapscript OP_SUCCESSx */
#define XXBYTE_BTCSCRIPT_OPF_NOP 0x0040u         /* OP_NOP and the upgradable OP_NOP1, OP_NOP4 .. OP_NOP10 */
#define XXBYTE_BTCSCRIPT_OPF_SIGOP 0x0080u       /* counted by the sigop limits */
#define XXBYTE_BTCSCRIPT_OPF_UNKNOWN 0x0100u     /* no consensus meaning in this mode */
#define XXBYTE_BTCSCRIPT_OPF_TAPSCRIPT_OFF 0x0200u /* OP_CHECKMULTISIG(VERIFY) in tapscript: fails */
#define XXBYTE_BTCSCRIPT_OPF_COUNTED 0x0400u     /* counts towards the 201 non-push opcode limit (not tapscript) */

/* Mnemonic of an opcode in mode, or NULL for an invalid mode. */
XXBYTE_API const char *xxbyte_btcscript_opcode_name(uint32_t mode, uint8_t opcode);
/*
 * Opcode of a mnemonic in mode, case-insensitive. Also takes the aliases
 * OP_FALSE, OP_TRUE, OP_NOP2, OP_NOP3, OP_CHECKLOCKTIMEVERIFY's "OP_CLTV"
 * and "OP_CSV", OP_UNKNOWN<n> for any byte, and in tapscript the base
 * names of the OP_SUCCESSx bytes. Returns 0 when the name is unknown.
 */
XXBYTE_API int xxbyte_btcscript_opcode_from_name(uint32_t mode, const char *name, uint8_t *opcode);
XXBYTE_API uint32_t xxbyte_btcscript_opcode_flags(uint32_t mode, uint8_t opcode);

/* Mode names "base" and "tapscript" (from_name also takes "legacy",
 * "segwit", "p2sh", "p2wsh" and "tapleaf"). */
XXBYTE_API const char *xxbyte_btcscript_mode_name(uint32_t mode);
XXBYTE_API xxbyte_status xxbyte_btcscript_mode_from_name(const char *name, uint32_t *mode);

/* Output script templates, after Bitcoin Core's Solver. */
typedef enum xxbyte_btcscript_type {
    XXBYTE_BTCSCRIPT_NONSTANDARD = 0,
    XXBYTE_BTCSCRIPT_P2PK,             /* <33 or 65-byte key> OP_CHECKSIG */
    XXBYTE_BTCSCRIPT_P2PKH,            /* OP_DUP OP_HASH160 <20> OP_EQUALVERIFY OP_CHECKSIG */
    XXBYTE_BTCSCRIPT_P2SH,             /* OP_HASH160 <20> OP_EQUAL (exactly 23 bytes) */
    XXBYTE_BTCSCRIPT_MULTISIG,         /* OP_m <keys> OP_n OP_CHECKMULTISIG */
    XXBYTE_BTCSCRIPT_NULL_DATA,        /* OP_RETURN, then pushes only */
    XXBYTE_BTCSCRIPT_P2WPKH,           /* OP_0 <20> */
    XXBYTE_BTCSCRIPT_P2WSH,            /* OP_0 <32> */
    XXBYTE_BTCSCRIPT_P2TR,             /* OP_1 <32> */
    XXBYTE_BTCSCRIPT_P2A,              /* OP_1 <4e73>, pay to anchor */
    XXBYTE_BTCSCRIPT_WITNESS_UNKNOWN   /* another witness version 1..16 program */
} xxbyte_btcscript_type;

typedef struct xxbyte_btcscript_info {
    xxbyte_status status;      /* OK, or TRUNCATED where a push runs past the end */
    uint64_t end;              /* where decoding stopped: the size, or the start of the bad push */
    uint32_t op_count;         /* opcodes decoded */
    uint32_t counted_ops;      /* opcodes above OP_16 (the 201 limit of legacy scripts) */
    int push_only;             /* Core IsPushOnly: only opcodes <= OP_16; 0 when truncated */
    int minimal_pushes;        /* every push minimal (BIP 62 rule 3, Core CheckMinimalPush); 0 when truncated */
    uint32_t sigops;           /* Core GetSigOpCount(false): CHECKMULTISIG counts 20 */
    uint32_t sigops_accurate;  /* GetSigOpCount(true): OP_n before CHECKMULTISIG counts n */
    int unspendable;           /* starts with OP_RETURN, or longer than 10000 bytes */
    xxbyte_btcscript_type type;
    int witness_version;       /* 0 .. 16 for a witness program (Core IsWitnessProgram), else -1 */
    uint32_t witness_program_size;
    uint32_t multisig_required, multisig_keys; /* MULTISIG */
    uint32_t success_count;    /* tapscript OP_SUCCESSx opcodes */
    uint32_t disabled_count;   /* base mode: disabled or always-failing opcodes */
} xxbyte_btcscript_info;

/*
 * Decodes a whole script and fills *info. The sigop counts and op counts
 * cover the opcodes before a decoding error, as Core counts them. Returns
 * info->status, or XXBYTE_STATUS_INVALID_ARGUMENT / _UNSUPPORTED_MODE.
 */
XXBYTE_API xxbyte_status xxbyte_btcscript_analyze(uint32_t mode, const uint8_t *script, size_t size, xxbyte_btcscript_info *info);
/* "P2PKH", "MULTISIG", ...; "NONSTANDARD" for an unknown value. */
XXBYTE_API const char *xxbyte_btcscript_type_name(xxbyte_btcscript_type type);

/*
 * Reads hexadecimal text (optional "0x", whitespace anywhere) into
 * script[0 .. capacity). Same statuses as xxbyte_evm_parse_hex: INVALID_
 * INSTRUCTION for other characters, no digits or an odd count, OUT_OF_MEMORY
 * when capacity (size / 2 suffices) is too small; script may be NULL with
 * capacity 0 to count.
 */
XXBYTE_API xxbyte_status xxbyte_btcscript_parse_hex(const uint8_t *text, size_t size, uint8_t *script, size_t capacity, size_t *script_size);

/*
 * Container listing (xxbyte_disasm_file, "xxbyte_cli -f btcscript -F"): one
 * script, as raw bytes or as hex text (a file that is entirely hex text):
 *
 *     ; Bitcoin script, 25 bytes, raw, base, P2PKH, 1 sigop
 *     00000000  76                       OP_DUP
 *     00000001  A9                       OP_HASH160
 *     00000002  14 89 AB CD EF AB BA ..  OP_PUSHBYTES_20 89abcdef...
 *
 * The header gives the size, the source, the mode, the template (with m-of-n
 * for multisig, the witness version and size for other programs) and the
 * accurate sigop count, and ", push only", ", unspendable", ", N OP_SUCCESS"
 * or ", N disabled opcodes" where they apply. A truncated push at the end
 * is listed as "db" lines after a "; truncated push" line. XXBYTE_MODE_AUTO
 * is the base mode.
 */

#ifdef __cplusplus
}
#endif

#endif
