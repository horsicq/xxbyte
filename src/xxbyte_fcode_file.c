/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * FCode files: raw FCode programs (IEEE Std 1275-1994) and PCI expansion
 * ROM images (PCI Local Bus Specification; PCI Bus Binding to IEEE 1275:
 * code type 1, the FCode pointer at offset 2 of the ROM header).
 */

#include "xxbyte_fcode_internal.h"

#if XXBYTE_USE_FCODE

#include "xxbyte/xxbyte_xxfc.h"

#include <xxfclib/memory/xx_memory.h>

#define BYTES_SHOWN 8u
#define BYTES_COLUMN 25u
#define NAME_SLOTS 0x1000u /* FCode numbers 0x000 .. 0xFFF */

typedef struct fc_name {
    const uint8_t *text;
    uint8_t length;
    uint8_t defined;
} fc_name;

typedef struct fc_listing {
    const uint8_t *data;
    size_t size;
    uint32_t listing_flags;
    uint32_t format_flags;
    xx_buf_t *out;
    fc_name *names; /* NAME_SLOTS entries */
} fc_listing;

static int put_prefix(const fc_listing *l, uint64_t address, const uint8_t *bytes, size_t count)
{
    size_t i;
    size_t width = 0;
    size_t shown = count < BYTES_SHOWN ? count : BYTES_SHOWN;

    if ((l->listing_flags & XXBYTE_LISTING_NO_ADDRESS) == 0 && !xx_buf_appendf(l->out, "%08llX  ", (unsigned long long)address)) {
        return 0;
    }
    if ((l->listing_flags & XXBYTE_LISTING_NO_BYTES) != 0) {
        return 1;
    }
    for (i = 0; i < shown; ++i) {
        if (i + 1 == BYTES_SHOWN && count > BYTES_SHOWN) {
            if (!xx_buf_append_str(l->out, " ..")) {
                return 0;
            }
            width += 3;
            break;
        }
        if (!xx_buf_appendf(l->out, i == 0 ? "%02X" : " %02X", bytes[i])) {
            return 0;
        }
        width += i == 0 ? 2u : 3u;
    }
    while (width < BYTES_COLUMN) {
        if (!xx_buf_append_char(l->out, ' ')) {
            return 0;
        }
        ++width;
    }
    return 1;
}

/* data[from .. to) as "db" lines. */
static int put_db(const fc_listing *l, size_t from, size_t to)
{
    while (from < to) {
        size_t count = to - from < BYTES_SHOWN ? to - from : BYTES_SHOWN;
        size_t i;
        if (!put_prefix(l, from, l->data + from, count) || !xx_buf_append_str(l->out, "db")) {
            return 0;
        }
        for (i = 0; i < count; ++i) {
            if (!xx_buf_appendf(l->out, i == 0 ? " 0x%02X" : ", 0x%02X", l->data[from + i])) {
                return 0;
            }
        }
        if (!xx_buf_append_char(l->out, '\n')) {
            return 0;
        }
        from += count;
    }
    return 1;
}

/* A name as comment text: printable characters only. */
static int put_name(const fc_listing *l, const uint8_t *text, size_t length)
{
    size_t i;

    for (i = 0; i < length; ++i) {
        uint8_t c = text[i];
        if (!xx_buf_append_char(l->out, c >= 0x20u && c <= 0x7Eu ? (char)c : '?')) {
            return 0;
        }
    }
    return 1;
}

/* " ; name" for the FCode number of an operand or of an unnamed token. */
static int put_token_comment(const fc_listing *l, uint32_t fcode, int standard_too)
{
    const char *name = fcode <= XXBYTE_FCODE_LAST ? xxbyte_fcode_token_name(fcode) : NULL;

    if (fcode < NAME_SLOTS && l->names[fcode].defined) {
        return xx_buf_append_str(l->out, " ; ") && put_name(l, l->names[fcode].text, l->names[fcode].length);
    }
    if (standard_too && name != NULL) {
        return xx_buf_append_str(l->out, " ; ") && xx_buf_append_str(l->out, name);
    }
    return 1;
}

/*
 * Lists data[start .. limit) as tokens. With stop_at_end the listing ends
 * after the first end0 or end1. Returns the offset after the last listed
 * byte in *end; bytes of a truncated last token are listed as db lines.
 */
static int list_tokens(fc_listing *l, size_t start, size_t limit, uint32_t mode, int stop_at_end, size_t *end)
{
    size_t at = start;

    while (at < limit) {
        xxbyte_instruction insn;
        uint32_t fcode, i;

        if (xxbyte_decode(XXBYTE_FAMILY_FCODE, mode, l->data + at, limit - at, at, &insn) != XXBYTE_STATUS_OK) {
            if (!xx_buf_appendf(l->out, "; truncated token at 0x%llx\n", (unsigned long long)at) || !put_db(l, at, limit)) {
                return 0;
            }
            at = limit;
            break;
        }
        fcode = XXBYTE_FCODE_NUMBER(&insn);
        if (!put_prefix(l, at, l->data + at, insn.size) || !xxbyte_format_buf(&insn, l->format_flags, NULL, NULL, l->out)) {
            return 0;
        }
        if (xxbyte_fcode_token_name(fcode) == NULL) {
            if (!put_token_comment(l, fcode, 0)) {
                return 0;
            }
        } else if (fcode == XXBYTE_FCODE_B_TICK || fcode == XXBYTE_FCODE_B_TO) {
            if (!put_token_comment(l, (uint32_t)insn.operands[0].value, 1)) {
                return 0;
            }
        }
        if (!xx_buf_append_char(l->out, '\n')) {
            return 0;
        }
        if (fcode == XXBYTE_FCODE_NAMED_TOKEN || fcode == XXBYTE_FCODE_EXTERNAL_TOKEN || fcode == XXBYTE_FCODE_NEW_TOKEN) {
            /* the last operand is the number; a new-token drops an older name */
            fc_name *name = &l->names[(uint32_t)insn.operands[insn.operand_count - 1u].value & (NAME_SLOTS - 1u)];
            name->defined = 0;
            for (i = 0; i < insn.operand_count; ++i) {
                if (insn.operands[i].type == XXBYTE_OPERAND_BYTES && insn.operands[i].size != 0) {
                    name->text = l->data + at + (size_t)insn.operands[i].value;
                    name->length = (uint8_t)insn.operands[i].size;
                    name->defined = 1;
                }
            }
        }
        mode = xxbyte_fcode_next_mode(mode, fcode);
        at += insn.size;
        if (stop_at_end && (fcode == XXBYTE_FCODE_END0 || fcode == XXBYTE_FCODE_END1)) {
            break;
        }
    }
    *end = at;
    return 1;
}

/*
 * One program with a header at data[start], within data[start .. limit).
 * *end receives the end of the program: start + length, or where the data
 * ran out.
 */
static int list_program(fc_listing *l, size_t start, size_t limit, size_t *end)
{
    xxbyte_fcode_header header;
    size_t body_end, at = start;

    memset(l->names, 0, NAME_SLOTS * sizeof(*l->names)); /* names are per program */
    if (xxbyte_fcode_read_header(l->data + start, limit - start, &header) != XXBYTE_STATUS_OK) {
        /* fewer than 8 bytes of header */
        if (!xx_buf_appendf(l->out, "; FCode program at 0x%08llx: truncated header\n", (unsigned long long)start) || !put_db(l, start, limit)) {
            return 0;
        }
        *end = limit;
        return 1;
    }
    if (!xx_buf_appendf(l->out, "; FCode program at 0x%08llx: %s, format 0x%02x, length %u, checksum 0x%04x", (unsigned long long)start,
                        xxbyte_fcode_token_name(header.start), (unsigned)header.format, (unsigned)header.length, (unsigned)header.checksum)) {
        return 0;
    }
    if (header.checksum_ok) {
        if (!xx_buf_append_str(l->out, " (ok)\n")) {
            return 0;
        }
    } else if (header.length < XXBYTE_FCODE_HEADER_SIZE) {
        if (!xx_buf_append_str(l->out, " (length is less than the header)\n")) {
            return 0;
        }
    } else if (!header.length_ok) {
        if (!xx_buf_appendf(l->out, " (only %llu bytes present)\n", (unsigned long long)(limit - start))) {
            return 0;
        }
    } else if (!xx_buf_appendf(l->out, " (computed 0x%04x)\n", (unsigned)header.computed_checksum)) {
        return 0;
    }
    /* a length below 8 bounds nothing: decode to the end of the data */
    body_end = header.length >= XXBYTE_FCODE_HEADER_SIZE ? start + XXBYTE_FCODE_HEADER_SIZE + header.body_size : limit;
    if (!list_tokens(l, start, body_end, XXBYTE_FCODE_MODE_DEFAULT, 1, &at)) {
        return 0;
    }
    if (at < body_end) {
        if (!xx_buf_appendf(l->out, "; %llu byte%s of the program after its end token\n", (unsigned long long)(body_end - at), body_end - at == 1 ? "" : "s") ||
            !put_db(l, at, body_end)) {
            return 0;
        }
    }
    *end = body_end;
    return 1;
}

static int is_start(uint8_t b)
{
    return (b >= XXBYTE_FCODE_START0 && b <= XXBYTE_FCODE_START4) || b == XXBYTE_FCODE_VERSION1;
}

static int list_raw(fc_listing *l, uint32_t mode)
{
    size_t at = 0;

    if (l->size == 0) {
        return xx_buf_append_str(l->out, "; empty FCode file\n");
    }
    if (!is_start(l->data[0])) {
        if (!xx_buf_appendf(l->out, "; FCode fragment, %llu byte%s, no header, %s\n", (unsigned long long)l->size, l->size == 1 ? "" : "s",
                            xxbyte_fcode_mode_name(mode))) {
            return 0;
        }
        return list_tokens(l, 0, l->size, mode, 0, &at);
    }
    while (at < l->size && is_start(l->data[at])) {
        if (!list_program(l, at, l->size, &at)) {
            return 0;
        }
    }
    if (at < l->size) {
        if (!xx_buf_appendf(l->out, "; %llu byte%s after the last program\n", (unsigned long long)(l->size - at), l->size - at == 1 ? "" : "s") ||
            !put_db(l, at, l->size)) {
            return 0;
        }
    }
    return 1;
}

const char *xxbyte_fcode_pci_code_type_name(uint32_t code_type)
{
    static const char *const names[] = {"x86", "Open Firmware", "HP PA-RISC", "EFI"};
    return code_type < sizeof(names) / sizeof(names[0]) ? names[code_type] : "unknown";
}

xxbyte_status xxbyte_fcode_pci_image_at(const uint8_t *data, size_t size, uint64_t offset, xxbyte_fcode_pci_image *image)
{
    const uint8_t *rom, *pcir;
    size_t left;
    uint32_t pointer;

    if (image == NULL || (data == NULL && size != 0)) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    memset(image, 0, sizeof(*image));
    image->offset = offset;
    if (offset >= size || size - offset < 2) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    rom = data + (size_t)offset;
    left = size - (size_t)offset;
    if (rom[0] != 0x55u || rom[1] != 0xAAu) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    if (left < 0x1Au) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    pointer = xxbyte_u16le(rom + 0x18);
    image->pcir_offset = pointer;
    if (pointer > left || left - pointer < 4) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    pcir = rom + pointer;
    if (pcir[0] != 'P' || pcir[1] != 'C' || pcir[2] != 'I' || pcir[3] != 'R') {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    if (left - pointer < XXBYTE_FCODE_PCIR_SIZE) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    image->vendor_id = xxbyte_u16le(pcir + 4);
    image->device_id = xxbyte_u16le(pcir + 6);
    image->vpd_offset = xxbyte_u16le(pcir + 8);
    image->pcir_length = xxbyte_u16le(pcir + 0x0A);
    image->pcir_revision = pcir[0x0C];
    image->class_code = ((uint32_t)pcir[0x0F] << 16) | ((uint32_t)pcir[0x0E] << 8) | pcir[0x0D];
    image->image_size = (uint64_t)xxbyte_u16le(pcir + 0x10) * 512u;
    image->code_revision = xxbyte_u16le(pcir + 0x12);
    image->code_type = pcir[0x14];
    image->indicator = pcir[0x15];
    image->last = (pcir[0x15] & 0x80u) != 0;
    image->fcode_offset = image->code_type == XXBYTE_FCODE_PCI_CODE_OPEN_FIRMWARE ? xxbyte_u16le(rom + 2) : 0u;
    return XXBYTE_STATUS_OK;
}

static xxbyte_status list_rom(fc_listing *l)
{
    uint64_t offset = 0;
    unsigned index = 0;

    for (;;) {
        xxbyte_fcode_pci_image image;
        xxbyte_status status = xxbyte_fcode_pci_image_at(l->data, l->size, offset, &image);
        size_t image_end, start, end = 0;

        if (status != XXBYTE_STATUS_OK) {
            if (index == 0) {
                return status == XXBYTE_STATUS_TRUNCATED ? XXBYTE_STATUS_TRUNCATED : XXBYTE_STATUS_INVALID_INSTRUCTION;
            }
            if (!xx_buf_appendf(l->out, "; no PCI expansion ROM image at 0x%08llx (%s), %llu byte%s left\n", (unsigned long long)offset,
                                status == XXBYTE_STATUS_TRUNCATED ? "truncated" : "no ROM signature or PCIR", (unsigned long long)(l->size - (size_t)offset),
                                l->size - (size_t)offset == 1 ? "" : "s")) {
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
            break;
        }
        if (!xx_buf_appendf(l->out,
                            "; PCI expansion ROM image %u at 0x%08llx: PCIR at 0x%04x, vendor 0x%04x, device 0x%04x, class 0x%06x, "
                            "PCIR revision %u, image length 0x%llx, code revision 0x%04x, code type %u (%s)%s\n",
                            index, (unsigned long long)offset, (unsigned)image.pcir_offset, (unsigned)image.vendor_id, (unsigned)image.device_id,
                            (unsigned)image.class_code, (unsigned)image.pcir_revision, (unsigned long long)image.image_size, (unsigned)image.code_revision,
                            (unsigned)image.code_type, xxbyte_fcode_pci_code_type_name(image.code_type), image.last ? ", last image" : "")) {
            return XXBYTE_STATUS_OUT_OF_MEMORY;
        }
        image_end = l->size;
        if (image.image_size != 0 && image.image_size < l->size - (size_t)offset) {
            image_end = (size_t)offset + (size_t)image.image_size;
        } else if (image.image_size > l->size - (size_t)offset &&
                   !xx_buf_appendf(l->out, "; the image length runs past the end of the file (%llu bytes present)\n",
                                   (unsigned long long)(l->size - (size_t)offset))) {
            return XXBYTE_STATUS_OUT_OF_MEMORY;
        }
        if (image.code_type != XXBYTE_FCODE_PCI_CODE_OPEN_FIRMWARE) {
            if (!xx_buf_append_str(l->out, "; not an Open Firmware image: skipped\n")) {
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
        } else {
            start = (size_t)offset + image.fcode_offset;
            if (image.fcode_offset < 0x1Au || start >= image_end) {
                if (!xx_buf_appendf(l->out, "; the FCode pointer 0x%04x is outside the image\n", (unsigned)image.fcode_offset)) {
                    return XXBYTE_STATUS_OUT_OF_MEMORY;
                }
            } else if (!is_start(l->data[start])) {
                if (!xx_buf_appendf(l->out, "; no FCode start token at 0x%08llx (byte 0x%02x)\n", (unsigned long long)start, (unsigned)l->data[start])) {
                    return XXBYTE_STATUS_OUT_OF_MEMORY;
                }
            } else {
                if (!list_program(l, start, image_end, &end)) {
                    return XXBYTE_STATUS_OUT_OF_MEMORY;
                }
            }
        }
        if (image.last) {
            break;
        }
        if (image.image_size == 0) {
            if (!xx_buf_append_str(l->out, "; image length 0: no next image\n")) {
                return XXBYTE_STATUS_OUT_OF_MEMORY;
            }
            break;
        }
        if (image.image_size >= l->size - (size_t)offset) {
            break;
        }
        offset += image.image_size;
        ++index;
    }
    return XXBYTE_STATUS_OK;
}

xxbyte_status xxbyte_fcode_list_file(uint32_t mode, const uint8_t *data, size_t size, uint32_t listing_flags, xx_buf_t *out)
{
    fc_listing l;
    xxbyte_status status = XXBYTE_STATUS_OK;

    if (out == NULL || (data == NULL && size != 0)) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    if (mode == XXBYTE_MODE_AUTO) {
        mode = XXBYTE_FCODE_MODE_DEFAULT;
    }
    if (xxbyte_fcode_mode_name(mode) == NULL) {
        return XXBYTE_STATUS_UNSUPPORTED_MODE;
    }
    memset(&l, 0, sizeof(l));
    l.data = data;
    l.size = size;
    l.listing_flags = listing_flags;
    l.format_flags = (listing_flags & XXBYTE_LISTING_UPPERCASE) != 0 ? XXBYTE_FORMAT_UPPERCASE : XXBYTE_FORMAT_DEFAULT;
    l.out = out;
    l.names = (fc_name *)xx_mem_alloc(NAME_SLOTS * sizeof(*l.names));
    if (l.names == NULL) {
        return XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    memset(l.names, 0, NAME_SLOTS * sizeof(*l.names));
    if (size >= 2 && data[0] == 0x55u && data[1] == 0xAAu) {
        status = list_rom(&l);
    } else if (!list_raw(&l, mode)) {
        status = XXBYTE_STATUS_OUT_OF_MEMORY;
    }
    xx_mem_free(l.names);
    if (status != XXBYTE_STATUS_OK) {
        return status;
    }
    return xx_buf_ok(out) ? XXBYTE_STATUS_OK : XXBYTE_STATUS_OUT_OF_MEMORY;
}

#endif
