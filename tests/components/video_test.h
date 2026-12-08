/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_VIDEO_TEST_H
#define CONS32_VIDEO_TEST_H

#include "cons32_devices.h"

static inline uint64_t vaccess(uint8_t *state, uint32_t command, uint32_t address, uint32_t data,
                               uint32_t lanes)
{
    if (address < CONS32_GFX_BASE) {
        return cons32_devices_bus(state, command, address, data, lanes);
    }
    return cons32_video_bus(state, command, address, data, lanes, 1);
}

static inline uint64_t vwrite(uint8_t *state, uint32_t address, uint32_t value)
{
    return vaccess(state, CONS32_BUS_WRITE, address, value, 15);
}

static inline uint64_t vread(uint8_t *state, uint32_t address)
{
    return vaccess(state, CONS32_BUS_READ, address, 0, 15);
}

static inline uint64_t vbyte(uint8_t *state, uint32_t address, uint8_t value)
{
    uint32_t lane = address & 3;
    return vaccess(state, CONS32_BUS_WRITE, address - lane, (uint32_t)value << (8 * lane),
                   1u << lane);
}

static inline void put_tile_pixel(uint8_t *state, uint32_t tile, uint32_t x, uint32_t y,
                                  uint32_t nibble)
{
    uint8_t *pixel = state + CONS32_TILE_OFFSET + 32 * tile + 4 * y + x / 2;
    uint32_t shift = 4 * (x % 2);
    *pixel = (uint8_t)((*pixel & ~(15u << shift)) | (nibble << shift));
}

/* Map fixture helper for the reset width of 32 tiles. */
static inline void put_map(uint8_t *state, uint32_t layer, uint32_t mx, uint32_t my, uint32_t entry)
{
    uint8_t *bytes = state + CONS32_MAP_OFFSET + 32768 * layer + 2 * (32 * my + mx);
    bytes[0] = (uint8_t)entry;
    bytes[1] = (uint8_t)(entry >> 8);
}

static inline const uint8_t *put_sprite(uint8_t *state, uint32_t index, const uint32_t words[16])
{
    uint32_t base = UINT32_C(0xf0250000) + 64 * index;
    for (uint32_t word = 0; word < 16; word++) {
        uint64_t reply = vwrite(state, base + 4 * word, words[word]);
        if (reply != CONS32_BUS_READY) {
            return 0;
        }
    }
    return state + CONS32_SPRITE_OFFSET + 64 * index;
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
