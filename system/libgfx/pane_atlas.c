/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <stdlib.h>

/* The pane backend's glyph atlases (spec/abi/libgfx-v2.md). Like the hardware atlases of v1, two
 * slots keep the glyphs of the two colour pairs used last, expanded from Font RAM on first use,
 * but in the program's heap: 32 KiB a slot, 8 × 16 bytes a glyph with a stride of 8. An opaque
 * pair holds the background in the clear pixels; a transparent one holds a key byte, which a
 * keyed copy skips. gfx_font_reload and close free both. */

#define ATLAS_GLYPH_BYTES (GFX_GLYPH_WIDTH * GFX_GLYPH_HEIGHT)
#define ATLAS_BYTES (256u * ATLAS_GLYPH_BYTES)

/* A nibble of a glyph row as a word mask: bit 3, the leftmost pixel, is byte lane 0. */
static const uint32_t nibble_mask[16] = {
    0x00000000u, 0xFF000000u, 0x00FF0000u, 0xFFFF0000u,
    0x0000FF00u, 0xFF00FF00u, 0x00FFFF00u, 0xFFFFFF00u,
    0x000000FFu, 0xFF0000FFu, 0x00FF00FFu, 0xFFFF00FFu,
    0x0000FFFFu, 0xFF00FFFFu, 0x00FFFFFFu, 0xFFFFFFFFu,
};

/* Each row byte's two word masks, entries 2b and 2b + 1, built from the nibbles once. */
static uint32_t row_masks[512];
static bool row_masks_ready;

const uint32_t *gfx_pane_row_masks(void)
{
    if (!row_masks_ready) {
        for (uint32_t b = 0; b < 256u; ++b) {
            row_masks[2u * b] = nibble_mask[b >> 4];
            row_masks[2u * b + 1u] = nibble_mask[b & 15u];
        }
        row_masks_ready = true;
    }
    return row_masks;
}

/* A byte that is not fg, which a transparent atlas holds in its clear pixels. */
uint32_t gfx_pane_atlas_key(uint32_t fg)
{
    return (fg + 1u) & 0xFFu;
}

/* The slot for foreground fg on background bg (CONS32_GFX_TRANSPARENT for none), or
 * GFX_PANE_NO_ATLAS when the heap has no room for one. */
uint32_t gfx_pane_atlas(uint32_t fg, uint32_t bg)
{
    uint32_t pair = fg | (bg << 8);
    for (uint32_t i = 0; i < 2u; ++i) {
        if (gfx_state.atlases[i].valid && gfx_state.atlases[i].color == pair) {
            gfx_state.recent_atlas = i;
            return i;
        }
    }
    uint32_t chosen = gfx_state.recent_atlas ^ 1u;
    if (!gfx_state.atlases[0].valid) {
        chosen = 0;
    } else if (!gfx_state.atlases[1].valid) {
        chosen = 1;
    }
    if (gfx_state.pane_atlas[chosen] == NULL) {
        gfx_state.pane_atlas[chosen] = malloc(ATLAS_BYTES);
        if (gfx_state.pane_atlas[chosen] == NULL) {
            return GFX_PANE_NO_ATLAS;
        }
    }
    GfxAtlas *atlas = &gfx_state.atlases[chosen];
    for (uint32_t i = 0; i < 8u; ++i) {
        atlas->glyphs[i] = 0;
    }
    atlas->color = pair;
    atlas->valid = true;
    gfx_state.recent_atlas = chosen;
    return chosen;
}

/* Glyph `glyph` of slot `slot`, expanded first if this is its first use: two words a row. */
const uint8_t *gfx_pane_atlas_glyph(uint32_t slot, uint32_t glyph)
{
    GfxAtlas *atlas = &gfx_state.atlases[slot];
    uint32_t *words = (uint32_t *)(gfx_state.pane_atlas[slot] + glyph * ATLAS_GLYPH_BYTES);
    uint32_t bit = 1u << (glyph & 31u);
    if ((atlas->glyphs[glyph / 32u] & bit) == 0) {
        const uint32_t *table = gfx_pane_row_masks();
        uint32_t fg = (atlas->color & 0xFFu) * 0x01010101u;
        uint32_t bg = atlas->color >> 8;
        uint32_t clear = (bg == CONS32_GFX_TRANSPARENT ? gfx_pane_atlas_key(fg & 0xFFu) : bg) *
                         0x01010101u;
        uint32_t mix = fg ^ clear;
        for (uint32_t row = 0; row < GFX_GLYPH_HEIGHT; ++row) {
            const uint32_t *m = table + 2u * CONS32_FONT_RAM[glyph * GFX_GLYPH_HEIGHT + row];
            words[2u * row] = clear ^ (mix & m[0]);
            words[2u * row + 1u] = clear ^ (mix & m[1]);
        }
        atlas->glyphs[glyph / 32u] |= bit;
    }
    return (const uint8_t *)words;
}

void gfx_pane_atlas_drop(void)
{
    for (uint32_t i = 0; i < 2u; ++i) {
        free(gfx_state.pane_atlas[i]);
        gfx_state.pane_atlas[i] = NULL;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
