/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x2001
#include <cons32.h>

int main(void)
{
    *CONS32_SOUND_SRAM_ADDR = 0;
    for (uint32_t point = 1; point <= 32; point += 4) {
        *CONS32_SOUND_SRAM_DATA = point | (point + 1) << 8 | (point + 2) << 16 |
                                  (point + 3) << 24;
    }

    *CONS32_CHANNEL_START(0) = 0;
    *CONS32_CHANNEL_LENGTH(0) = 32;
    *CONS32_CHANNEL_RATE(0) = 0x10000;
    *CONS32_CHANNEL_VOLUME(0) = 255;
    *CONS32_CHANNEL_CONTROL(0) = CONS32_CHANNEL_PLAY | CONS32_CHANNEL_IRQ;
    while ((*CONS32_IRQ_PENDING & CONS32_IRQ_SOUND) == 0) {
    }
    return (*CONS32_CHANNEL_POSITION(0) << 8) | *CONS32_SOUND_STATUS;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
