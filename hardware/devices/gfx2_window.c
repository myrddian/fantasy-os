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
 * and answer ERROR with no wait edge. Inside it every access takes one wait edge, except a
 * working-bank access first presented in a copy window, which takes two (peripherals v14). */
#define WINDOW_BASE UINT32_C(0xf0250000)
#define WINDOW_END UINT32_C(0xf02c0000)
#define SCENE_PALETTE_BASE UINT32_C(0xf0252000)
#define DESCRIPTOR_BANK_BASE UINT32_C(0xf0260000)
#define DESCRIPTOR_BANK_BYTES (CONS32_V2_SET_BYTES - CONS32_V2_LIST_BYTES)
#define LIST_BANK_BASE UINT32_C(0xf0264000)
#define UPLOAD_WINDOW_BASE UINT32_C(0xf0270000)
#define UPLOAD_WINDOW_BYTES UINT32_C(0x10000)

/* The plain byte memories of the window, or NULL. The Copper banks carry their locks and are
 * served apart, and so is the upload window. */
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

static bool working_bank(uint32_t address)
{
    return address >= DESCRIPTOR_BANK_BASE && address < LIST_BANK_BASE + CONS32_V2_LIST_BYTES;
}

/* The wait edges of an access. The decision is made on its first presented edge and kept in
 * format v19 word 18 until the access completes, even if the window ends meanwhile. */
static uint32_t wait_edges(uint8_t *state, uint32_t address, uint32_t waited)
{
    if (!working_bank(address)) {
        return 1;
    }
    if (waited == 0) {
        gfx2_word_write(state, GFX2_LONG_ACCESS, gfx2_copy_window_open(state) ? 1 : 0);
    }
    return 1 + gfx2_word(state, GFX2_LONG_ACCESS);
}

/* Ruling H6: word 18 is set only between the first and the last edge of a two-edge working-bank
 * access, so by a latched read or write of F0260000-F0264FFF that has waited one or two edges. */
bool gfx2_long_access_valid(const uint8_t *state, uint32_t command, uint32_t address,
                            uint32_t waited)
{
    return gfx2_word(state, GFX2_LONG_ACCESS) == 0 ||
           ((command == CONS32_BUS_READ || command == CONS32_BUS_WRITE) && working_bank(address) &&
            waited >= 1 && waited <= 2);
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
    if (waited < wait_edges(state, address, waited)) {
        return 0;
    }
    gfx2_word_write(state, GFX2_LONG_ACCESS, 0);
    if ((address & 3u) || lanes == 0 || lanes > 15) {
        return BUS_FAILURE;
    }

    bool write = command == CONS32_BUS_WRITE;
    if (address >= UPLOAD_WINDOW_BASE && address - UPLOAD_WINDOW_BASE < UPLOAD_WINDOW_BYTES) {
        return gfx2_upload_push(state, write, data, lanes, waited);
    }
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
