/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_internal.h"

#include "gfx2_internal.h"
#include "video_extension_internal.h"

typedef struct {
    uint32_t base;
    uint32_t bytes;
    uint32_t offset;
} VideoRegion;

static const VideoRegion regions[] = {
    {0xf0250000, CONS32_SCENE_PALETTE_OFFSET - CONS32_SPRITE_OFFSET, CONS32_SPRITE_OFFSET},
    {0xf0252000, VIDEO_PALETTE_BYTES, CONS32_SCENE_PALETTE_OFFSET},
    {CONS32_GLYPH_MAP_BASE, CONS32_GLYPH_MAP_BYTES, CONS32_GLYPH_MAP_OFFSET},
    {CONS32_GLYPH_RAM_BASE, CONS32_GLYPH_RAM_BYTES, CONS32_GLYPH_RAM_OFFSET},
};

static bool copper_bank_locked(const uint8_t *state, uint32_t slot)
{
    uint32_t select;
    if (slot < 2) {
        if (video_read(state, VIDEO_STATE) != VIDEO_BUSY) {
            return false;
        }
        select = video_extension_read(state, VIDEO_SCENE_COPPER_EFFECTIVE);
    } else {
        select = video_extension_read(state, VIDEO_DISPLAY_COPPER_EFFECTIVE);
    }
    return select == (1u | ((slot & 1) << 1));
}

uint64_t video_copper_window(uint8_t *state, uint32_t offset, bool write, uint32_t data,
                             uint32_t lanes)
{
    if (write && copper_bank_locked(state, offset / CONS32_COPPER_BANK_BYTES)) {
        return BUS_REFUSAL(LOCKED);
    }
    uint8_t *banks = state + graphics_layout(state)->copper_bank;
    return device_transfer_bytes(banks + offset, write, data, lanes);
}

static uint64_t video_access(uint8_t *state, uint32_t command, uint32_t address, uint32_t data,
                             uint32_t lanes, uint32_t waited)
{
    if (graphics_is_v2(state)) {
        return gfx2_window_access(state, command, address, data, lanes, waited);
    }
    if (command == CONS32_BUS_IDLE) {
        return 0;
    }
    if (command != CONS32_BUS_READ && command != CONS32_BUS_WRITE) {
        return BUS_FAILURE;
    }
    if (waited < 1) {
        return 0;
    }
    if (address < CONS32_GFX_BASE || address >= CONS32_GFX_END || (address & 3u) || lanes == 0 ||
        lanes > 15) {
        return BUS_FAILURE;
    }

    bool write = command == CONS32_BUS_WRITE;
    uint32_t relative;
    enum video_surface surface = video_surface_resolve(state, address, &relative);
    if (surface != VIDEO_SURFACE_NONE) {
        return video_surface_transfer(state, surface, relative, write, data, lanes);
    }
    if (address >= CONS32_COPPER_BANK_BASE &&
        address - CONS32_COPPER_BANK_BASE < 4 * CONS32_COPPER_BANK_BYTES) {
        return video_copper_window(state, address - CONS32_COPPER_BANK_BASE, write, data, lanes);
    }
    for (uint32_t i = 0; i < sizeof(regions) / sizeof(regions[0]); i++) {
        const VideoRegion *region = &regions[i];
        if (address < region->base || address - region->base >= region->bytes) {
            continue;
        }
        return device_transfer_bytes(state + region->offset + (address - region->base), write, data,
                                     lanes);
    }
    return BUS_FAILURE;
}

uint64_t cons32_video_bus_profile(uint8_t *state, uint32_t command, uint32_t address,
                                  uint32_t data, uint32_t lanes, uint32_t waited,
                                  uint32_t profile)
{
    uint64_t reply = video_access(state, command, address, data, lanes, waited);
    return device_bus_reply(reply == CONS32_BUS_LOCK_WAIT ? 0 : reply, profile,
                            command == CONS32_BUS_WRITE, lanes);
}

uint64_t cons32_video_bus_v8(uint8_t *state, uint32_t command, uint32_t address,
                            uint32_t data, uint32_t lanes, uint32_t waited, bool list)
{
    uint64_t reply = video_access(state, command, address, data, lanes, waited);
    return device_bus_v8_reply(reply, list, command == CONS32_BUS_WRITE, lanes);
}

uint64_t cons32_video_bus(uint8_t *state, uint32_t command, uint32_t address, uint32_t data,
                          uint32_t lanes, uint32_t waited)
{
    return cons32_video_bus_profile(state, command, address, data, lanes, waited,
                                    CONS32_BUS_PROFILE_LEGACY);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
