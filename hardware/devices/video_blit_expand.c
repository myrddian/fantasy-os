/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_blit.h"

/* The expand operation of the Blitter, peripherals v11. A bit select over the fetched source byte
 * picks BLIT_COLOR or the BLIT_MODE background, and the byte goes through the logic stage. A clear
 * bit with a transparent background writes nothing. */

void video_blit_expand_row(const VideoBlit *blit, uint8_t *destination, const uint8_t *source)
{
    for (uint32_t column = 0; column < blit->width; column++) {
        uint32_t bit = blit->source_shift + column;
        bool set = (source[bit >> 3] >> (7 - (bit & 7)) & 1) != 0;
        if (!set && blit->transparent) {
            continue;
        }
        uint8_t incoming = set ? blit->color : blit->background;
        destination[column] = video_blit_logic(blit->mode, destination[column], incoming);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
