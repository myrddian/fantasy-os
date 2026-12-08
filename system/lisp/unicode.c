/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lisp.h"

bool lisp_scalar_valid(uint32_t scalar)
{
    return scalar <= 0x10ffffu && (scalar < 0xd800u || scalar > 0xdfffu);
}

uint32_t lisp_utf8_decode(const char *bytes, uint32_t available, uint32_t *scalar)
{
    if (available == 0) {
        return 0;
    }
    uint32_t lead = (uint8_t)bytes[0];
    if (lead < 0x80u) {
        *scalar = lead;
        return 1;
    }
    if (lead < 0xc2u || lead > 0xf4u) {
        return 0;
    }
    uint32_t count = lead < 0xe0u ? 2u : lead < 0xf0u ? 3u : 4u;
    if (available < count) {
        return 0;
    }
    uint32_t value = lead & (0x7fu >> count);
    for (uint32_t i = 1; i < count; i++) {
        uint32_t byte = (uint8_t)bytes[i];
        if ((byte & 0xc0u) != 0x80u) {
            return 0;
        }
        value = (value << 6) | (byte & 0x3fu);
    }
    uint32_t minimum = count == 2 ? 0x80u : count == 3 ? 0x800u : 0x10000u;
    if (value < minimum || !lisp_scalar_valid(value)) {
        return 0;
    }
    *scalar = value;
    return count;
}

uint32_t lisp_utf8_encode(uint32_t scalar, char *bytes)
{
    if (!lisp_scalar_valid(scalar)) {
        return 0;
    }
    if (scalar < 0x80u) {
        bytes[0] = (char)scalar;
        return 1;
    }
    uint32_t count = scalar < 0x800u ? 2u : scalar < 0x10000u ? 3u : 4u;
    for (uint32_t i = count - 1u; i > 0; i--) {
        bytes[i] = (char)(0x80u | (scalar & 0x3fu));
        scalar >>= 6;
    }
    bytes[0] = (char)((0xffu << (8u - count)) | scalar);
    return count;
}

bool lisp_utf8_string(const LispValue *string, char *out, uint32_t cap, uint32_t *count)
{
    uint32_t used = 0;
    for (uint32_t i = 0; i < string[0]; i++) {
        char bytes[4];
        uint32_t width = lisp_utf8_encode(string[i + 1u], bytes);
        if (width == 0 || width > cap - used || bytes[0] == 0) {
            return false;
        }
        for (uint32_t j = 0; j < width; j++) {
            out[used++] = bytes[j];
        }
    }
    *count = used;
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
