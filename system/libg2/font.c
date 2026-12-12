/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"
#include "atlas.h"

#include <string.h>

/* The font of text commands (spec/abi/libg2-v1.md#text-commands): Font RAM read into a 4,096-byte
 * RAM cache, a glyph's 16 rows at its first use after the open or a g2_font_reload, as LIBGFX's
 * font copy keeps them (libgfx-v3 ruling L10). */

#define GLYPHS 256u

static uint8_t font[GLYPHS * G2_GLYPH_ROWS];
static uint32_t loaded[GLYPHS / 32u];

void g2_font_reset(void)
{
    memset(loaded, 0, sizeof(loaded));
}

const uint8_t *g2_font_rows(uint32_t glyph)
{
    uint8_t *rows = font + (glyph & (GLYPHS - 1u)) * G2_GLYPH_ROWS;
    uint32_t bit = 1u << (glyph & 31u);

    glyph &= GLYPHS - 1u;
    if ((loaded[glyph / 32u] & bit) == 0) {
        const volatile uint8_t *source = CONS32_FONT_RAM + glyph * G2_GLYPH_ROWS;
        for (uint32_t row = 0; row < G2_GLYPH_ROWS; row++) {
            rows[row] = source[row];
        }
        loaded[glyph / 32u] |= bit;
    }
    return rows;
}

/* The cache is emptied and every text command is drawn again from Font RAM: each place is
 * uploaded again to both atlas copies. */
Cons32DeviceStatus g2_font_reload(void)
{
    if (!g2_state.open || g2_state.owner != TaskId()) {
        return CONS32_DEVICE_INVALID;
    }
    g2_font_reset();
    g2_atlas_changed();
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
