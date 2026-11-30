/* Copyright (c) 2026 hors<horsicq@gmail.com>
 * SPDX-License-Identifier: MIT */
#include <xxbyte/xxbyte_python.h>
#if XXBYTE_USE_PYTHON
xxbyte_python_dialect xxbyte_python_dialect_from_header(const uint8_t *bytes, size_t size)
{
    uint16_t magic;
    if (!bytes || size < 4) return XXBYTE_PYTHON_DIALECT_UNKNOWN;
    /* Before Python 1.3, the complete magic did not end in CR/LF. */
    if ((bytes[0] == 2 || bytes[0] == 3) && bytes[1] == 0x99 && bytes[2] == 0x99 && bytes[3] == 0)
        return XXBYTE_PYTHON_DIALECT_PYTHON1;
    if (bytes[2] != '\r' || bytes[3] != '\n') return XXBYTE_PYTHON_DIALECT_UNKNOWN;
    magic = (uint16_t)((uint16_t)bytes[0] | (uint16_t)bytes[1] << 8);
    switch (magic)
    {
    case 11913: case 5892: case 20121: case 50428:
        return XXBYTE_PYTHON_DIALECT_PYTHON1;
    case 62218: case 48: case 3187: case 64: case 112: case 160: case 192:
    case 224: case 240: case 256: case 320: case 336: case 384: case 416:
        return XXBYTE_PYTHON_DIALECT_PYPY;
    default:
        return xxbyte_python_mode_from_magic(magic) ? XXBYTE_PYTHON_DIALECT_CPYTHON : XXBYTE_PYTHON_DIALECT_UNKNOWN;
    }
}
#endif
