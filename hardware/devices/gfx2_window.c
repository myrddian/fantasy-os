/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_internal.h"

#include "video_extension_internal.h"
#include "video_internal.h"

#include <stddef.h>

/* The graphics block-RAM window of bus memory v9. Addresses outside it are retired or unmapped
 * and answer ERROR with no wait edge. Inside it every access takes one wait edge. */
#define WINDOW_BASE UINT32_C(0xf0250000)
#define WINDOW_END UINT32_C(0xf02c0000)
#define SCENE_PALETTE_BASE UINT32_C(0xf0252000)
#define DESCRIPTOR_BANK_BASE UINT32_C(0xf0260000)
#define DESCRIPTOR_BANK_BYTES (CONS32_V2_SET_BYTES - CONS32_V2_LIST_BYTES)
#define LIST_BANK_BASE UINT32_C(0xf0264000)

/* The plain byte memories of the window, or NULL. The Copper banks carry their locks and are
 * served apart. The upload window F0270000-F027FFFF arrives with stage 2 and is unmapped. */
static uint8_t *window_bytes(uint8_t *state, uint32_t address)
{
    const GraphicsLayout *layout = graphics_layout(state);
    if (address >= SCENE_PALETTE_BASE && address - SCENE_PALETTE_BASE < VIDEO_PALETTE_BYTES) {
        return state + layout->scene_palette + (address - SCENE_PALETTE_BASE);
    }
    if (address >= DESCRIPTOR_BANK_BASE && address - DESCRIPTOR_BANK_BASE < DESCRIPTOR_BANK_BYTES) {
        uint8_t *bank = gfx2_set(state, GFX2_WORKING) + CONS32_V2_LIST_BYTES;
        return bank + (address - DESCRIPTOR_BANK_BASE);
    }
    if (address >= LIST_BANK_BASE && address - LIST_BANK_BASE < CONS32_V2_LIST_BYTES) {
        return gfx2_set(state, GFX2_WORKING) + (address - LIST_BANK_BASE);
    }
    if (address >= CONS32_GLYPH_MAP_BASE &&
        address - CONS32_GLYPH_MAP_BASE < CONS32_GLYPH_MAP_BYTES) {
        return state + layout->glyph_map + (address - CONS32_GLYPH_MAP_BASE);
    }
    if (address >= CONS32_GLYPH_RAM_BASE &&
        address - CONS32_GLYPH_RAM_BASE < CONS32_GLYPH_RAM_BYTES) {
        return state + layout->glyph_ram + (address - CONS32_GLYPH_RAM_BASE);
    }
    return NULL;
}

uint64_t gfx2_window_access(uint8_t *state, uint32_t command, uint32_t address, uint32_t data,
                            uint32_t lanes, uint32_t waited)
{
    if (command == CONS32_BUS_IDLE) {
        return 0;
    }
    if ((command != CONS32_BUS_READ && command != CONS32_BUS_WRITE) || address < WINDOW_BASE ||
        address >= WINDOW_END) {
        return BUS_FAILURE;
    }
    if (waited < 1) {
        return 0;
    }
    if ((address & 3u) || lanes == 0 || lanes > 15) {
        return BUS_FAILURE;
    }

    bool write = command == CONS32_BUS_WRITE;
    if (address >= CONS32_COPPER_BANK_BASE &&
        address - CONS32_COPPER_BANK_BASE < 4 * CONS32_COPPER_BANK_BYTES) {
        return video_copper_window(state, address - CONS32_COPPER_BANK_BASE, write, data, lanes);
    }
    uint8_t *bytes = window_bytes(state, address);
    if (bytes == NULL) {
        return BUS_FAILURE;
    }
    return device_transfer_bytes(bytes, write, data, lanes);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
