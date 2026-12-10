/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_GFX2_PP_TILES_TEST_H
#define CONS32_GFX2_PP_TILES_TEST_H

#include "gfx2_draw_test.h"

#include "../../hardware/devices/gfx2_pp.h"

/* The tile set and the frame helpers of the TILE and SPR suites. Slot 3 is a 16-tile set, 4 bpp
 * with one tile to a 32-byte row, that ends on the last byte of input TRAM. Tile 1's pixel
 * (2, 0) is nibble 5 and every other nibble of the set is 0. The rest of TRAM holds FILL, and
 * tile 16 would lie in the first 32 bytes of map RAM, which hold nibble 5 everywhere: a tile
 * read past the set shows. Each case draws the backdrop program, 7, over the 16 x 8 target and
 * then its own program from slot 36. */

#define TILES 3
#define TILE_SET_BASE (GFX2_MIN_INPUT - 512)
#define TILE_SET_SIZE UINT32_C(0x00100040)
#define TILE_SET_WORD3 UINT32_C(0x80000012)
#define FILL 0xee
#define BACKDROP 7
#define PAST_SET 0x55
#define KEY0 UINT32_C(0x40080000)
#define OUT0 UINT32_C(0x5C000000)
#define PROG36 UINT32_C(0x11000124)
#define UNI(u) (UINT32_C(0x12010000) | (uint32_t)(u))
#define FULL SIZE(16, 8)

static inline void tiles_set_surface(DrawSet *set)
{
    draw_set_surface(set, TILES, TILE_SET_BASE, TILE_SET_SIZE, 32, TILE_SET_WORD3);
}

/* The program fetch / KEY R0, 0, then NOP / OUT R0, at slot 36. */
static inline void tiles_set_program(DrawSet *set, uint32_t fetch)
{
    const uint32_t words[] = {fetch, KEY0, 0, OUT0};
    draw_set_program(set, 36, words, 2);
}

static inline uint8_t *tile_byte(uint8_t *state, uint32_t tile, uint32_t offset)
{
    return gfx2_tram_input(state) + TILE_SET_BASE + 32 * tile + offset;
}

/* A machine holding the set, with its TRAM filled as above. */
static inline uint8_t *tiles_machine(const DrawSet *set)
{
    uint8_t *state = gfx2_machine();
    draw_set_put(set, state);
    memset(gfx2_tram_input(state), FILL, GFX2_MIN_INPUT + GFX2_MIN_MAP + 2 * GFX2_MIN_OUTPUT);
    memset(tile_byte(state, 0, 0), 0, 512);
    memset(tile_byte(state, 16, 0), PAST_SET, 32);
    *tile_byte(state, 1, 1) = 0x05;
    return state;
}

/* Commits and runs the frame; the frame's cost must be the pre-pass's. */
static inline void tiles_run(uint8_t *state)
{
    assert(gfx2_commit(state) == 0);
    uint32_t committed = gfx2_reg(state, COMMIT_COST);
    gfx2_run_frame(state);
    assert(gfx2_reg(state, FRAME_COST) == committed);
    assert(cons32_devices_valid(state) == 1);
}

static inline uint8_t tiles_pixel(uint8_t *state, uint32_t x, uint32_t y)
{
    return gfx2_vram(state)[TARGET_BASE + 16 * y + x];
}

/* The target holds value at each of the count points, given as XY words, and the backdrop
 * everywhere else. */
static inline void tiles_expect(uint8_t *state, const uint32_t *points, uint32_t count,
                                uint32_t value)
{
    for (uint32_t i = 0; i < 128; i++) {
        uint32_t expected = BACKDROP;
        for (uint32_t p = 0; p < count; p++) {
            if (points[p] == XY(i % 16, i / 16)) {
                expected = value;
            }
        }
        assert(tiles_pixel(state, i % 16, i / 16) == expected);
    }
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
