/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/* A Bitcoin script as a file: raw bytes or hex text. */

#include "xxbyte_btcscript_internal.h"

#if XXBYTE_USE_BTCSCRIPT

#include "xxbyte/xxbyte_xxfc.h"

#include <xxfclib/memory/xx_memory.h>

#define BYTES_SHOWN 8u
#define BYTES_COLUMN 25u

static int put_prefix(xx_buf_t *out, uint32_t listing_flags, uint64_t address, const uint8_t *bytes, size_t count)
{
    size_t i;
    size_t width = 0;
    size_t shown = count < BYTES_SHOWN ? count : BYTES_SHOWN;

    if ((listing_flags & XXBYTE_LISTING_NO_ADDRESS) == 0 && !xx_buf_appendf(out, "%08llX  ", (unsigned long long)address)) {
        return 0;
    }
    if ((listing_flags & XXBYTE_LISTING_NO_BYTES) != 0) {
        return 1;
    }
    for (i = 0; i < shown; ++i) {
        if (i + 1 == BYTES_SHOWN && count > BYTES_SHOWN) {
            if (!xx_buf_append_str(out, " ..")) {
                return 0;
            }
            width += 3;
            break;
        }
        if (!xx_buf_appendf(out, i == 0 ? "%02X" : " %02X", bytes[i])) {
            return 0;
        }
        width += i == 0 ? 2u : 3u;
    }
    while (width < BYTES_COLUMN) {
        if (!xx_buf_append_char(out, ' ')) {
            return 0;
        }
        ++width;
    }
    return 1;
}

static int put_header(xx_buf_t *out, uint32_t mode, size_t size, const char *source, const xxbyte_btcscript_info *info)
{
    if (!xx_buf_appendf(out, "; Bitcoin script, %llu byte%s, %s, %s, %s", (unsigned long long)size, size == 1 ? "" : "s", source, xxbyte_btcscript_mode_name(mode),
                        xxbyte_btcscript_type_name(info->type))) {
        return 0;
    }
    if (info->type == XXBYTE_BTCSCRIPT_MULTISIG && !xx_buf_appendf(out, " %u-of-%u", (unsigned)info->multisig_required, (unsigned)info->multisig_keys)) {
        return 0;
    }
    if (info->witness_version >= 0 &&
        !xx_buf_appendf(out, " (witness v%d, %u-byte program)", info->witness_version, (unsigned)info->witness_program_size)) {
        return 0;
    }
    if (!xx_buf_appendf(out, ", %u sigop%s", (unsigned)info->sigops_accurate, info->sigops_accurate == 1 ? "" : "s")) {
        return 0;
    }
    if (info->push_only && size != 0 && !xx_buf_append_str(out, ", push only")) {
        return 0;
    }
    if (info->status == XXBYTE_STATUS_OK && !info->minimal_pushes && !xx_buf_append_str(out, ", non-minimal pushes")) {
        return 0;
    }
    if (info->unspendable && !xx_buf_append_str(out, ", unspendable")) {
        return 0;
    }
    if (info->success_count != 0 && !xx_buf_appendf(out, ", %u OP_SUCCESS", (unsigned)info->success_count)) {
        return 0;
    }
    if (info->disabled_count != 0 && !xx_buf_appendf(out, ", %u disabled opcode%s", (unsigned)info->disabled_count, info->disabled_count == 1 ? "" : "s")) {
        return 0;
    }
    return xx_buf_append_char(out, '\n');
}

xxbyte_status xxbyte_btcscript_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    const char *source = "raw";
    uint8_t *script = NULL;
    const uint8_t *code = data;
    size_t code_size = size;
    size_t n = 0;
    size_t at = 0;
    uint32_t format_flags = XXBYTE_FORMAT_DEFAULT;
    xxbyte_btcscript_info info;

    if (out == NULL || (data == NULL && size != 0)) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    if (mode == XXBYTE_MODE_AUTO) {
        mode = XXBYTE_BTCSCRIPT_MODE_DEFAULT;
    }
    if (xxbyte_btcscript_mode_name(mode) == NULL) {
        return XXBYTE_STATUS_UNSUPPORTED_MODE;
    }
    if (size != 0 && xxbyte_btcscript_parse_hex(data, size, NULL, 0, &n) == XXBYTE_STATUS_OK) {
        script = (uint8_t *)xx_mem_alloc(n);
        if (script == NULL || xxbyte_btcscript_parse_hex(data, size, script, n, &n) != XXBYTE_STATUS_OK) {
            xx_mem_free(script);
            return XXBYTE_STATUS_OUT_OF_MEMORY;
        }
        code = script;
        code_size = n;
        source = "hex text";
    }
    if ((listing_flags & XXBYTE_LISTING_UPPERCASE) != 0) {
        format_flags |= XXBYTE_FORMAT_UPPERCASE;
    }
    (void)xxbyte_btcscript_analyze(mode, code, code_size, &info);
    if (!put_header(out, mode, code_size, source, &info)) {
        xx_mem_free(script);
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    while (at < code_size) {
        xxbyte_instruction insn;
        if (xxbyte_decode(XXBYTE_FAMILY_BTCSCRIPT, mode, code + at, code_size - at, at, &insn) == XXBYTE_STATUS_OK) {
            if (!put_prefix(out, listing_flags, at, code + at, insn.size) || !xxbyte_format_buf(&insn, format_flags, NULL, NULL, out) ||
                !xx_buf_append_char(out, '\n')) {
                xx_mem_free(script);
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
            at += insn.size;
            continue;
        }
        if (!xx_buf_appendf(out, "; truncated push at 0x%llx\n", (unsigned long long)at)) {
            xx_mem_free(script);
            return XXBYTE_STATUS_OUT_OF_MEMORY;
        }
        while (at < code_size) {
            size_t count = code_size - at < BYTES_SHOWN ? code_size - at : BYTES_SHOWN;
            size_t i;
            if (!put_prefix(out, listing_flags, at, code + at, count) || !xx_buf_append_str(out, "db")) {
                xx_mem_free(script);
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
            for (i = 0; i < count; ++i) {
                if (!xx_buf_appendf(out, i == 0 ? " 0x%02X" : ", 0x%02X", code[at + i])) {
                    xx_mem_free(script);
                    return XXBYTE_STATUS_OUT_OF_MEMORY;
                }
            }
            if (!xx_buf_append_char(out, '\n')) {
                xx_mem_free(script);
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
            at += count;
        }
    }
    xx_mem_free(script);
    return xx_buf_ok(out) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
}

#endif
