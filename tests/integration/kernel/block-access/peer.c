/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <string.h>

static uint32_t src[33];
static uint32_t dst[33];

int main(void)
{
    uint32_t word;
    if (__builtin_fillw(src, 0x12345678u, 33) || __builtin_movew(dst, src, 33)) {
        return 1;
    }
    if (memcmp(src, dst, sizeof(src)) || __builtin_mmio_read32(CONS32_IRQ_ACK, &word) != 1) {
        return 2;
    }
    return word == 0xffffffffu ? 85 : 3;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
