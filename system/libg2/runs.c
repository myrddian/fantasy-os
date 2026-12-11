/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* Runs of words and bytes between RAM and block RAM (spec/abi/libg2-v1.md#guarded-spans): each
 * run of at most 16 palette, region, glyph or Display Copper words is one guarded span, so a
 * lender that runs on while its screen is lent writes nothing after the span that fails. */

#define RUN_WORDS 16u
#define RUN_BYTES 64u

Cons32DeviceStatus g2_copy_words(volatile uint32_t *to, const volatile uint32_t *from,
                                 uint32_t count)
{
    Cons32DeviceStatus status = CONS32_DEVICE_OK;

    while (count != 0 && status == CONS32_DEVICE_OK) {
        uint32_t run = count < RUN_WORDS ? count : RUN_WORDS;
        uint32_t enabled = g2_guard_begin(&status);
        if (status == CONS32_DEVICE_OK) {
            for (uint32_t i = 0; i < run; i++) {
                to[i] = from[i];
            }
        }
        g2_guard_end(enabled);
        to += run;
        from += run;
        count -= run;
    }
    return status;
}

Cons32DeviceStatus g2_copy_bytes(volatile uint8_t *to, const volatile uint8_t *from,
                                 uint32_t count)
{
    Cons32DeviceStatus status = CONS32_DEVICE_OK;

    while (count != 0 && status == CONS32_DEVICE_OK) {
        uint32_t run = count < RUN_BYTES ? count : RUN_BYTES;
        uint32_t enabled = g2_guard_begin(&status);
        if (status == CONS32_DEVICE_OK) {
            for (uint32_t i = 0; i < run; i++) {
                to[i] = from[i];
            }
        }
        g2_guard_end(enabled);
        to += run;
        from += run;
        count -= run;
    }
    return status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
