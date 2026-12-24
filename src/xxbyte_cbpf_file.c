/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * Classic BPF programs as files: raw struct sock_filter / struct bpf_insn
 * arrays, and the "tcpdump -ddd" and "tcpdump -dd" text forms.
 */

#include "xxbyte_cbpf_internal.h"

#if XXBYTE_USE_CBPF

#include "xxbyte/xxbyte_xxfc.h"

#include <xxfclib/memory/xx_memory.h>

#define BYTES_COLUMN 25u

static int text_char(uint8_t c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f' || c == ',' || c == '{' || c == '}' || (c >= '0' && c <= '9') ||
           (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F') || c == 'x' || c == 'X';
}

static int digit_value(uint8_t c, int hex)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (hex && c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (hex && c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

/* The next number of text at *pos: decimal, or hex with 0x. 0 at the end,
 * -1 for anything else. */
static int next_number(const uint8_t *text, size_t size, size_t *pos, uint64_t *value)
{
    size_t i = *pos;
    int hex = 0;
    size_t digits = 0;
    uint64_t v = 0;

    while (i < size && (text[i] == ' ' || text[i] == '\t' || text[i] == '\n' || text[i] == '\r' || text[i] == '\v' || text[i] == '\f' || text[i] == ',' ||
                        text[i] == '{' || text[i] == '}')) {
        ++i;
    }
    if (i == size) {
        *pos = i;
        return 0;
    }
    if (size - i >= 2 && text[i] == '0' && (text[i + 1] == 'x' || text[i + 1] == 'X')) {
        hex = 1;
        i += 2;
    }
    for (; i < size; ++i) {
        int d = digit_value(text[i], hex);
        if (d < 0) {
            break;
        }
        v = v * (hex ? 16u : 10u) + (uint64_t)d;
        if (v > 0xFFFFFFFFu) {
            return -1;
        }
        ++digits;
    }
    if (digits == 0 || (i < size && text_char(text[i]) && digit_value(text[i], 1) >= 0)) {
        return -1;
    }
    if (i < size && (text[i] == 'x' || text[i] == 'X')) {
        return -1;
    }
    *pos = i;
    *value = v;
    return 1;
}

xxbyte_status xxbyte_cbpf_parse_text(const uint8_t *text, size_t text_size, xxbyte_cbpf_insn *insns, size_t capacity, size_t *count)
{
    size_t i;
    size_t pos = 0;
    size_t n = 0;
    size_t numbers = 0;
    size_t expected = 0;
    int braces = 0;
    uint64_t fields[4];
    int r;

    if (count != NULL) {
        *count = 0;
    }
    if ((text == NULL && text_size != 0) || (insns == NULL && capacity != 0) || count == NULL) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    for (i = 0; i < text_size; ++i) {
        if (!text_char(text[i])) {
            return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
        if (text[i] == '{') {
            braces = 1;
        }
    }
    if (!braces) {
        uint64_t total = 0;
        r = next_number(text, text_size, &pos, &total);
        if (r <= 0) {
            return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
        expected = (size_t)total;
    }
    for (;;) {
        r = next_number(text, text_size, &pos, &fields[numbers % 4u]);
        if (r < 0) {
            return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
        if (r == 0) {
            break;
        }
        ++numbers;
        if (numbers % 4u == 0) {
            if (fields[0] > 0xFFFFu || fields[1] > 0xFFu || fields[2] > 0xFFu) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION;
            }
            if (insns != NULL) {
                if (n >= capacity) {
                    return XXBYTE_STATUS_OUT_OF_MEMORY;
                }
                insns[n].code = (uint16_t)fields[0];
                insns[n].jt = (uint8_t)fields[1];
                insns[n].jf = (uint8_t)fields[2];
                insns[n].k = (uint32_t)fields[3];
            }
            ++n;
        }
    }
    if (numbers % 4u != 0 || n == 0 || (!braces && n != expected)) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    *count = n;
    return XXBYTE_STATUS_OK;
}

static int put_prefix(xx_buf_t *out, uint32_t listing_flags, uint64_t address, const uint8_t *bytes, size_t count)
{
    size_t i;
    size_t width = 0;

    if ((listing_flags & XXBYTE_LISTING_NO_ADDRESS) == 0 && !xx_buf_appendf(out, "%08llX  ", (unsigned long long)address)) {
        return 0;
    }
    if ((listing_flags & XXBYTE_LISTING_NO_BYTES) != 0) {
        return 1;
    }
    for (i = 0; i < count; ++i) {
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

static size_t count_valid(uint32_t mode, const uint8_t *code, size_t size)
{
    size_t at;
    size_t valid = 0;

    for (at = 0; at + XXBYTE_CBPF_INSN_SIZE <= size; at += XXBYTE_CBPF_INSN_SIZE) {
        xxbyte_cbpf_insn f = xxbyte_cbpf_read(mode, code + at);
        valid += xxbyte_cbpf_code_valid(f.code) ? 1u : 0u;
    }
    return valid;
}

static xxbyte_status list_program(uint32_t mode, const uint8_t *code, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    uint32_t format_flags = XXBYTE_FORMAT_DEFAULT;
    size_t at = 0;

    if ((listing_flags & XXBYTE_LISTING_UPPERCASE) != 0) {
        format_flags |= XXBYTE_FORMAT_UPPERCASE;
    }
    if ((listing_flags & XXBYTE_LISTING_EXACT) != 0) {
        format_flags |= XXBYTE_FORMAT_EXACT;
    }
    while (at < size) {
        xxbyte_instruction insn;
        xxbyte_status status = xxbyte_decode(XXBYTE_FAMILY_CBPF, mode, code + at, size - at, at, &insn);
        if (status == XXBYTE_STATUS_OK) {
            if (!put_prefix(out, listing_flags, at, code + at, insn.size) || !xx_buf_appendf(out, "(%03d) ", (int)(int32_t)(uint32_t)(at / 8u)) ||
                !xxbyte_format_buf(&insn, format_flags, NULL, NULL, out) || !xx_buf_append_char(out, '\n')) {
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
            at += insn.size;
        } else {
            size_t n = size - at < XXBYTE_CBPF_INSN_SIZE ? size - at : XXBYTE_CBPF_INSN_SIZE;
            size_t i;
            if (!put_prefix(out, listing_flags, at, code + at, n) || !xx_buf_append_str(out, "db")) {
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
            for (i = 0; i < n; ++i) {
                if (!xx_buf_appendf(out, i == 0 ? " 0x%02X" : ", 0x%02X", code[at + i])) {
                    return XXBYTE_STATUS_OUT_OF_MEMORY;
                }
            }
            if (!xx_buf_append_char(out, '\n')) {
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
            at += n;
        }
    }
    return xx_buf_ok(out) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
}

xxbyte_status xxbyte_cbpf_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    size_t count = 0;
    const char *source = "raw";
    uint8_t *program = NULL;
    const uint8_t *code = data;
    size_t code_size = size;
    xxbyte_status status;

    if (out == NULL || (data == NULL && size != 0)) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    if (size != 0 && xxbyte_cbpf_parse_text(data, size, NULL, 0, &count) == XXBYTE_STATUS_OK) {
        int dd = 0;
        size_t i;
        xxbyte_cbpf_insn *insns;
        for (i = 0; i < size; ++i) {
            dd |= data[i] == '{';
        }
        if (count > SIZE_MAX / sizeof(xxbyte_cbpf_insn) || count > SIZE_MAX / XXBYTE_CBPF_INSN_SIZE) {
            return XXBYTE_STATUS_OUT_OF_MEMORY;
        }
        insns = (xxbyte_cbpf_insn *)xx_mem_alloc(count * sizeof(*insns));
        program = (uint8_t *)xx_mem_alloc(count * XXBYTE_CBPF_INSN_SIZE);
        if (insns == NULL || program == NULL) {
            xx_mem_free(insns);
            xx_mem_free(program);
            return XXBYTE_STATUS_OUT_OF_MEMORY;
        }
        status = xxbyte_cbpf_parse_text(data, size, insns, count, &count);
        if (mode == XXBYTE_MODE_AUTO) {
            mode = XXBYTE_CBPF_MODE_DEFAULT;
        }
        if (status == XXBYTE_STATUS_OK) {
            for (i = 0; i < count; ++i) {
                xxbyte_cbpf_write(mode, &insns[i], program + i * XXBYTE_CBPF_INSN_SIZE);
            }
        }
        xx_mem_free(insns);
        if (status != XXBYTE_STATUS_OK) {
            xx_mem_free(program);
            return status;
        }
        code = program;
        code_size = count * XXBYTE_CBPF_INSN_SIZE;
        source = dd ? "tcpdump -dd text" : "tcpdump -ddd text";
    } else if (mode == XXBYTE_MODE_AUTO) {
        mode = count_valid(XXBYTE_CBPF_MODE_LINUX_BE, data, size) > count_valid(XXBYTE_CBPF_MODE_LINUX_LE, data, size) ? XXBYTE_CBPF_MODE_LINUX_BE
                                                                                                                     : XXBYTE_CBPF_MODE_LINUX_LE;
    }
    if (xxbyte_cbpf_mode_name(mode) == NULL) {
        xx_mem_free(program);
        return XXBYTE_STATUS_UNSUPPORTED_MODE;
    }
    if (!xx_buf_appendf(out, "; classic BPF, %llu instruction%s, %s, %s", (unsigned long long)(code_size / XXBYTE_CBPF_INSN_SIZE),
                        code_size / XXBYTE_CBPF_INSN_SIZE == 1 ? "" : "s", source, xxbyte_cbpf_mode_name(mode)) ||
        (code_size % XXBYTE_CBPF_INSN_SIZE != 0 &&
         !xx_buf_appendf(out, ", %u trailing byte%s", (unsigned)(code_size % XXBYTE_CBPF_INSN_SIZE), code_size % XXBYTE_CBPF_INSN_SIZE == 1 ? "" : "s")) ||
        !xx_buf_append_char(out, '\n')) {
        xx_mem_free(program);
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    status = list_program(mode, code, code_size, listing_flags, out);
    xx_mem_free(program);
    return status;
}

#endif
