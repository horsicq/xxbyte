/* Copyright (c) 2026 hors<horsicq@gmail.com>
 * SPDX-License-Identifier: MIT */

#include "xxbyte_internal.h"

#if XXBYTE_USE_PYTHON

#define PY(minor) XXBYTE_PYTHON_MODE(3, minor)

typedef struct pyp_reader {
    const uint8_t *data;
    size_t size;
    size_t pos;
} pyp_reader;

/* Position varints use little-endian 6-bit groups. A high bit belongs to
 * the next entry's header, never to an operand byte. At most 31 value bits. */
static int pyp_varint(pyp_reader *r, uint32_t *value)
{
    uint64_t v = 0;
    unsigned shift = 0;
    uint32_t b;
    do {
        if (r->pos == r->size || shift > 30u) {
            return 0;
        }
        b = r->data[r->pos++];
        if ((b & 128u) != 0) {
            return 0;
        }
        v |= (uint64_t)(b & 63u) << shift;
        shift += 6;
    } while ((b & 64u) != 0);
    if (v > INT32_MAX) {
        return 0;
    }
    *value = (uint32_t)v;
    return 1;
}

static int64_t pyp_signed(uint32_t value)
{
    return (value & 1u) != 0 ? -(int64_t)(value >> 1) : (int64_t)(value >> 1);
}

static void pyp_emit(xxbyte_python_position *entries, size_t capacity, size_t *n, uint32_t start, uint32_t end,
                     int32_t line, int32_t end_line, int32_t column, int32_t end_column)
{
    if (start == end) {
        return;
    }
    if (*n < capacity) {
        xxbyte_python_position *p = &entries[*n];
        p->start = start;
        p->end = end;
        p->line = line;
        p->end_line = end_line;
        p->column = column;
        p->end_column = end_column;
    }
    ++*n;
}

xxbyte_status xxbyte_python_view_positions(const xxbyte_python_code_view *view,
                                          xxbyte_python_position *entries, size_t capacity, size_t *count)
{
    pyp_reader r;
    uint32_t address = 0;
    uint32_t code_size;
    int64_t line;
    size_t n = 0;
    if (count == NULL || (entries == NULL && capacity != 0)) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    *count = 0;
    if (view == NULL || (view->line_table == NULL && view->line_table_size != 0)) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    if (view->mode != XXBYTE_PYTHON_MODE(2, 7) && (view->mode < PY(6) || view->mode > PY(14))) {
        return XXBYTE_STATUS_UNSUPPORTED_MODE;
    }
    r.data = view->line_table;
    r.size = view->line_table_size;
    r.pos = 0;
    line = view->metadata.first_line;
    code_size = view->metadata.code_size;
    if (line < 0 || (view->mode >= PY(6) && (code_size & 1u) != 0)) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    if (view->mode < PY(11)) {
        if ((r.size & 1u) != 0) {
            return XXBYTE_STATUS_TRUNCATED;
        }
        while (r.pos < r.size) {
            uint32_t delta = r.data[r.pos++];
            int32_t dline = view->mode == XXBYTE_PYTHON_MODE(2, 7) ? (int32_t)r.data[r.pos++] : (int32_t)(int8_t)r.data[r.pos++];
            uint32_t end;
            if (delta > code_size - address) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION;
            }
            end = address + delta;
            if (view->mode < PY(10)) {
                pyp_emit(entries, capacity, &n, address, end, (int32_t)line, -1, -1, -1);
                line += dline;
            } else {
                if (dline != -128) {
                    line += dline;
                }
                if (line < 0 || line > INT32_MAX) {
                    return XXBYTE_STATUS_INVALID_INSTRUCTION;
                }
                pyp_emit(entries, capacity, &n, address, end, dline == -128 ? -1 : (int32_t)line, -1, -1, -1);
            }
            if (line < 0 || line > INT32_MAX) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION;
            }
            address = end;
        }
        if (view->mode < PY(10)) {
            pyp_emit(entries, capacity, &n, address, code_size, (int32_t)line, -1, -1, -1);
        } else if (address != code_size) {
            return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
    } else {
        while (r.pos < r.size) {
            uint32_t header = r.data[r.pos++];
            uint32_t form = (header >> 3) & 15u;
            uint32_t length = ((header & 7u) + 1u) * 2u;
            uint32_t a = 0, b = 0, c = 0, d = 0;
            int64_t end_line;
            int32_t column = -1, end_column = -1;
            int32_t shown_line;
            if ((header & 128u) == 0 || length > code_size - address) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION;
            }
            if (form < 10u) {
                if (r.pos == r.size) {
                    return XXBYTE_STATUS_TRUNCATED;
                }
                a = r.data[r.pos++];
                if ((a & 128u) != 0) {
                    return XXBYTE_STATUS_INVALID_INSTRUCTION;
                }
                column = (int32_t)(form * 8u + (a >> 4));
                end_column = column + (int32_t)(a & 15u);
            } else if (form < 13u) {
                if (r.size - r.pos < 2u) {
                    return XXBYTE_STATUS_TRUNCATED;
                }
                a = r.data[r.pos++];
                b = r.data[r.pos++];
                if (((a | b) & 128u) != 0) {
                    return XXBYTE_STATUS_INVALID_INSTRUCTION;
                }
                line += form - 10u;
                column = (int32_t)a;
                end_column = (int32_t)b;
            } else if (form == 13u || form == 14u) {
                if (!pyp_varint(&r, &a)) {
                    return XXBYTE_STATUS_INVALID_INSTRUCTION;
                }
                line += pyp_signed(a);
                if (form == 14u) {
                    if (!pyp_varint(&r, &b) || !pyp_varint(&r, &c) || !pyp_varint(&r, &d)) {
                        return XXBYTE_STATUS_INVALID_INSTRUCTION;
                    }
                    column = (int32_t)c - 1;
                    end_column = (int32_t)d - 1;
                }
            }
            end_line = line + (form == 14u ? b : 0u);
            if (line < 0 || line > INT32_MAX || end_line > INT32_MAX ||
                (end_line == line && column >= 0 && end_column >= 0 && end_column < column)) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION;
            }
            shown_line = form == 15u ? -1 : (int32_t)line;
            pyp_emit(entries, capacity, &n, address, address + length, shown_line,
                     form == 15u ? -1 : (int32_t)end_line, column, end_column);
            address += length;
        }
        if (address != code_size) {
            return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
    }
    *count = n;
    return XXBYTE_STATUS_OK;
}

xxbyte_status xxbyte_python_positions(const xxbyte_python_file *file, size_t index, xxbyte_python_position *entries, size_t capacity, size_t *count)
{
    xxbyte_python_code_view view;
    xxbyte_status status = xxbyte_python_get_code_view(file, index, &view);
    if (count == NULL || (entries == NULL && capacity != 0)) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    *count = 0;
    if (status != XXBYTE_STATUS_OK) {
        return status;
    }
    return xxbyte_python_view_positions(&view, entries, capacity, count);
}

#endif
