/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_internal.h"

uint32_t video_tile_pixel(const uint8_t *state, uint32_t tile, uint32_t x, uint32_t y)
{
    uint32_t offset = 32 * (tile % 8192) + 4 * y + x / 2;
    uint32_t shift = 4 * (x % 2);
    return (state[CONS32_TILE_OFFSET + offset] >> shift) & 0xfu;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
