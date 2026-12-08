/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>

static U32 words[33];
static U32 out[33];

I32 main()
{
    U32 value;
    if (__builtin_fillw(words, 0x4A52544Du, 33) || __builtin_movew(out, words, 33)) {
        return 1;
    }
    if (out[32] != 0x4A52544Du || __builtin_mmio_read32(CONS32_IRQ_ACK, &value) != 1 ||
        value != 0xffffffffu || __builtin_rdctx(7) != 1) {
        return 2;
    }
    asm {
        LIT &out
        LIT 0x42
        LIT 33
        FILLW
        DROP
    }
    return out[32] == 0x42 ? 84 : 3;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
