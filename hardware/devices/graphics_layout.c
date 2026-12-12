/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "graphics_layout.h"

#define TRAM_INPUT_MIN UINT32_C(0x10000)
#define TRAM_INPUT_MAX UINT32_C(0x100000)
#define TRAM_MAP_MIN UINT32_C(0x4000)
#define TRAM_MAP_MAX UINT32_C(0x40000)
#define TRAM_OUTPUT_MIN UINT32_C(0x8000)
#define TRAM_OUTPUT_MAX UINT32_C(0x40000)
#define VRAM_MIN UINT32_C(0x1000000)
#define VRAM_MAX UINT32_C(0x10000000)

_Static_assert(CONS32_V2_GFX_WORDS_OFFSET + 4 * CONS32_V2_GFX_WORDS == CONS32_V2_BANK_SETS_OFFSET,
               "the bank sets follow the Graphics V2 words");
_Static_assert(CONS32_V2_BANK_SETS_OFFSET + 3 * CONS32_V2_SET_BYTES == CONS32_DEVICE_V2_BASE_BYTES,
               "input TRAM follows the bank sets");

const GraphicsLayout graphics_layout_v1 = {
    CONS32_VIDEO_EXTENSION_OFFSET, CONS32_SCENE_PALETTE_OFFSET, CONS32_COPPER_PALETTE_OFFSET,
    CONS32_COPPER_BANK_OFFSET,     CONS32_GLYPH_MAP_OFFSET,     CONS32_GLYPH_RAM_OFFSET,
    CONS32_REGION_OFFSET,          CONS32_SEQ_DEVICE_OFFSET,
};

const GraphicsLayout graphics_layout_v2 = {
    CONS32_V2_EXTENSION_OFFSET,  CONS32_V2_SCENE_PALETTE_OFFSET, CONS32_V2_COPPER_PALETTE_OFFSET,
    CONS32_V2_COPPER_BANK_OFFSET, CONS32_V2_GLYPH_MAP_OFFSET,    CONS32_V2_GLYPH_RAM_OFFSET,
    CONS32_V2_REGION_OFFSET,     CONS32_V2_SEQ_DEVICE_OFFSET,
};

static bool power_in(uint32_t value, uint32_t low, uint32_t high)
{
    return value >= low && value <= high && (value & (value - 1)) == 0;
}

uint32_t cons32_devices_bytes(uint32_t graphics, uint32_t tram_input, uint32_t tram_map,
                              uint32_t tram_output, uint32_t vram)
{
    if (graphics == CONS32_GRAPHICS_V1) {
        bool zero = (tram_input | tram_map | tram_output | vram) == 0;
        return zero ? CONS32_DEVICE_BYTES : 0;
    }
    if (graphics != CONS32_GRAPHICS_V2 || !power_in(tram_input, TRAM_INPUT_MIN, TRAM_INPUT_MAX) ||
        !power_in(tram_map, TRAM_MAP_MIN, TRAM_MAP_MAX) ||
        !power_in(tram_output, TRAM_OUTPUT_MIN, TRAM_OUTPUT_MAX) ||
        !power_in(vram, VRAM_MIN, VRAM_MAX)) {
        return 0;
    }
    return CONS32_DEVICE_V2_BASE_BYTES + tram_input + tram_map + 2 * tram_output + vram;
}

uint32_t cons32_devices_configure(uint8_t *state, uint32_t capacity, uint32_t graphics,
                                  uint32_t tram_input, uint32_t tram_map,
                                  uint32_t tram_output, uint32_t vram)
{
    uint32_t bytes = cons32_devices_bytes(graphics, tram_input, tram_map, tram_output, vram);
    if (bytes == 0 || capacity < bytes) {
        return 0;
    }
    if (graphics == CONS32_GRAPHICS_V2) {
        reg_write(state, GRAPHICS_SELECT, graphics);
        reg_write(state, TRAM_INPUT_BYTES, tram_input);
        reg_write(state, TRAM_MAP_BYTES, tram_map);
        reg_write(state, TRAM_OUTPUT_BYTES, tram_output);
        reg_write(state, VRAM_BYTES, vram);
    }
    return bytes;
}

uint32_t cons32_devices_config(const uint8_t *state, uint32_t *words)
{
    uint32_t config[5];
    for (uint32_t i = 0; i < 5; i++) {
        config[i] = reg_read(state, GRAPHICS_SELECT + i);
    }
    /* A V1 array stores zero words: an explicit 1 is not a stored selection (format v19). */
    if (config[0] == CONS32_GRAPHICS_V1) {
        return 0;
    }
    if (config[0] == 0) {
        config[0] = CONS32_GRAPHICS_V1;
    }
    if (cons32_devices_bytes(config[0], config[1], config[2], config[3], config[4]) == 0) {
        return 0;
    }
    for (uint32_t i = 0; i < 5; i++) {
        words[i] = config[i];
    }
    return 1;
}

uint32_t gfx2_offset_tram_input(const uint8_t *state)
{
    (void)state;
    return CONS32_DEVICE_V2_BASE_BYTES;
}

uint32_t gfx2_offset_tram_map(const uint8_t *state)
{
    return gfx2_offset_tram_input(state) + reg_read(state, TRAM_INPUT_BYTES);
}

uint32_t gfx2_offset_tram_output(const uint8_t *state, uint32_t buffer)
{
    return gfx2_offset_tram_map(state) + reg_read(state, TRAM_MAP_BYTES) +
           buffer * reg_read(state, TRAM_OUTPUT_BYTES);
}

uint32_t gfx2_offset_vram(const uint8_t *state)
{
    return gfx2_offset_tram_output(state, 2);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
