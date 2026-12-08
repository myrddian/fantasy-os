/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_blit.h"

/* The destination logic stage of the Blitter, peripherals v11. Every byte a blit writes passes
 * through it together with the byte already in the destination. A mode other than replace reads
 * that byte first, which the cost counts as a second transfer. */

uint8_t video_blit_logic(uint32_t mode, uint8_t old, uint8_t incoming)
{
    switch (mode) {
    case VIDEO_BLIT_LOGIC_XOR:
        return (uint8_t)(old ^ incoming);
    case VIDEO_BLIT_LOGIC_AND:
        return (uint8_t)(old & incoming);
    case VIDEO_BLIT_LOGIC_OR:
        return (uint8_t)(old | incoming);
    default:
        return incoming;
    }
}

void video_blit_logic_row(const VideoBlit *blit, uint8_t *destination, const uint8_t *source,
                          bool reverse)
{
    for (uint32_t column = 0; column < blit->width; column++) {
        uint32_t index = reverse ? blit->width - 1 - column : column;
        uint8_t incoming = blit->operation == VIDEO_BLIT_FILL ? blit->color : source[index];
        if (blit->operation == VIDEO_BLIT_COLOR_KEY && incoming == blit->color) {
            continue;
        }
        destination[index] = video_blit_logic(blit->mode, destination[index], incoming);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
