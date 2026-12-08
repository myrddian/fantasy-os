/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "output.h"

#include <cons32.h>

void lisp_put_scalar(LispOutput *out, uint32_t scalar)
{
    if (out->truncated) {
        return;
    }
    if (out->bytes == NULL) {
        int32_t cell = scalar == '\n' ? '\n' : lisp_console_cell(scalar);
        if (cell < 0) {
            cell = '?';
            lisp_error(out->world, "print-error: value has no console glyph");
        }
        cons32_putc(cell);
        return;
    }
    char encoded[4];
    uint32_t count = lisp_utf8_encode(scalar, encoded);
    if (count == 0 || count > out->capacity - out->length) {
        if (out->preview) {
            out->truncated = true;
        } else {
            lisp_error(out->world, "storage-condition: formatted string too large");
        }
        return;
    }
    for (uint32_t i = 0; i < count; i++) {
        out->bytes[out->length++] = encoded[i];
    }
}

void lisp_put_text(LispOutput *out, const char *text)
{
    for (; *text != 0 && !out->truncated; text++) {
        lisp_put_scalar(out, (uint8_t)*text);
    }
}

void lisp_put_unsigned(LispOutput *out, uint32_t value, uint32_t base)
{
    char digits[12];
    uint32_t count = 0;
    do {
        digits[count++] = "0123456789ABCDEF"[value % base];
        value /= base;
    } while (value != 0);
    while (count != 0) {
        lisp_put_scalar(out, (uint8_t)digits[--count]);
    }
}

void lisp_put_number(LispOutput *out, int32_t value, uint32_t base)
{
    if (value < 0) {
        lisp_put_scalar(out, '-');
    }
    lisp_put_unsigned(out, value < 0 ? 0u - (uint32_t)value : (uint32_t)value, base);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
