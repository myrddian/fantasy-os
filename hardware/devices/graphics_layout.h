/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_GRAPHICS_LAYOUT_H
#define CONS32_GRAPHICS_LAYOUT_H

#include "internal.h"

/* Offsets of the display-side memories, which both graphics devices share. Part 1 of the device
 * array is common; part 2 has the V1 layout or the payload v11 layout (snapshot format v19). */
typedef struct {
    uint32_t extension;
    uint32_t scene_palette;
    uint32_t copper_palette;
    uint32_t copper_bank;
    uint32_t glyph_map;
    uint32_t glyph_ram;
    uint32_t region;
    uint32_t seq_device;
} GraphicsLayout;

extern const GraphicsLayout graphics_layout_v1;
extern const GraphicsLayout graphics_layout_v2;

static inline bool graphics_is_v2(const uint8_t *state)
{
    return reg_read(state, GRAPHICS_SELECT) == CONS32_GRAPHICS_V2;
}

static inline const GraphicsLayout *graphics_layout(const uint8_t *state)
{
    return graphics_is_v2(state) ? &graphics_layout_v2 : &graphics_layout_v1;
}

/* Size-dependent V2 offsets: input TRAM, map RAM, band buffer 0 or 1, and VRAM. */
uint32_t gfx2_offset_tram_input(const uint8_t *state);
uint32_t gfx2_offset_tram_map(const uint8_t *state);
uint32_t gfx2_offset_tram_output(const uint8_t *state, uint32_t buffer);
uint32_t gfx2_offset_vram(const uint8_t *state);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
