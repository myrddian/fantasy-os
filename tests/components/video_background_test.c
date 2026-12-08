/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_test.h"

#include "../../hardware/devices/video_internal.h"

#include <assert.h>
#include <stdlib.h>

static void tile_nibble_order(uint8_t *state)
{
    state[CONS32_TILE_OFFSET + 169] = 0xa3;
    assert(video_tile_pixel(state, 5, 2, 2) == 3);
    assert(video_tile_pixel(state, 5, 3, 2) == 10);
    assert(video_tile_pixel(state, 8197, 3, 2) == 10);
}

static void floor_div17_negative(void)
{
    assert(video_floor_div17(-1) == -1);
    assert(video_floor_div17(-131072) == -1);
    assert(video_floor_div17(-131073) == -2);
    assert(video_floor_div17(131071) == 0);
    assert(video_floor_div17(131072) == 1);
    assert(video_floor_div17(INT64_MIN) == -70368744177664);
}

static void nonnegative_modulus(void)
{
    assert(video_mod(-1, 256) == 255);
    assert(video_mod(-256, 256) == 0);
    assert(video_mod(-257, 256) == 255);
    assert(video_mod(257, 256) == 1);
    assert(video_mod(-1, UINT32_MAX) == UINT32_MAX - 1);
}

static void text_scroll_wrap(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(vwrite(state, 0xf005c040, 0x101) == CONS32_BUS_READY);
    put_map(state, 0, 0, 0, 0x3002);
    put_tile_pixel(state, 1026, 4, 0, 6);
    put_tile_pixel(state, 1026, 0, 0, 8);
    assert(vwrite(state, 0xf005c044, 260) == CONS32_BUS_READY);
    assert(video_background_sample(state, 0, 0, 0) == 54);

    assert(vwrite(state, 0xf005c044, 65535) == CONS32_BUS_READY);
    assert(video_background_sample(state, 0, 1, 0) == 56);

    assert(vwrite(state, 0xf005c060, 1) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c064, 0xffff0000) == CONS32_BUS_READY);
    put_map(state, 1, 0, 0, 0xf003);
    put_tile_pixel(state, 3, 0, 0, 15);
    assert(video_background_sample(state, 1, 0, 1) == 255);
}

static void map_sizes(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(vwrite(state, 0xf005c040, 0x91) == CONS32_BUS_READY);
    state[CONS32_MAP_OFFSET + 80] = 7;
    state[CONS32_MAP_OFFSET + 12800] = 9;
    put_tile_pixel(state, 7, 0, 0, 3);
    put_tile_pixel(state, 9, 0, 0, 4);
    assert(video_background_sample(state, 0, 320, 0) == 3);
    assert(vwrite(state, 0xf005c044, 400u << 16) == CONS32_BUS_READY);
    assert(video_background_sample(state, 0, 0, 400) == 4);
    assert(video_background_sample(state, 0, 0, 144) == 0);

    assert(vwrite(state, 0xf005c060, 0xa1) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c064, 0x03ff03ff) == CONS32_BUS_READY);
    state[CONS32_SPRITE_OFFSET - 1] = 0xf0;
    put_tile_pixel(state, 0, 7, 7, 15);
    assert(video_background_sample(state, 1, 0, 0) == 255);
}

static void map_flips(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(vwrite(state, 0xf005c040, 1) == CONS32_BUS_READY);
    put_map(state, 0, 0, 0, 0x0c01);
    put_map(state, 0, 1, 0, 0x0401);
    put_map(state, 0, 2, 0, 0x0801);
    put_tile_pixel(state, 1, 7, 7, 9);
    put_tile_pixel(state, 1, 7, 0, 10);
    put_tile_pixel(state, 1, 0, 7, 11);
    assert(video_background_sample(state, 0, 0, 0) == 9);
    assert(video_background_sample(state, 0, 8, 0) == 10);
    assert(video_background_sample(state, 0, 16, 0) == 11);
}

static void transparent_index_zero(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(vwrite(state, 0xf005c040, 1) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c060, 1) == CONS32_BUS_READY);
    put_map(state, 0, 0, 0, 0xf006);
    put_map(state, 1, 0, 0, 0xe007);
    for (uint32_t y = 0; y < 8; y++) {
        for (uint32_t x = 0; x < 8; x++) {
            assert(video_background_sample(state, 0, x, y) == 0);
            assert(video_background_sample(state, 1, x, y) == 0);
        }
    }
}

static void disabled_layer(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    put_map(state, 0, 0, 0, 0x1009);
    put_map(state, 1, 0, 0, 0x2009);
    put_tile_pixel(state, 9, 0, 0, 5);
    assert(video_background_sample(state, 0, 0, 0) == 0);
    assert(video_background_sample(state, 1, 0, 0) == 0);
}

void test_video_background(void)
{
    uint8_t *state = calloc(CONS32_DEVICE_BYTES, 1);
    assert(state != NULL);
    tile_nibble_order(state);
    floor_div17_negative();
    nonnegative_modulus();
    text_scroll_wrap(state);
    map_sizes(state);
    map_flips(state);
    transparent_index_zero(state);
    disabled_layer(state);
    free(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
