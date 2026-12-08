/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_test.h"

#include "../../hardware/devices/video_internal.h"

#include <assert.h>
#include <stdlib.h>

static void pattern(uint8_t *state, uint32_t side)
{
    for (uint32_t y = 0; y < 8 * side; y++) {
        for (uint32_t x = 0; x < 8 * side; x++) {
            put_tile_pixel(state, 40 + side * (y / 8) + x / 8, x % 8, y % 8, 1 + (x + 3 * y) % 15);
        }
    }
}

static const uint8_t *submit(uint8_t *state)
{
    assert(vwrite(state, 0xf005c004, 1) == CONS32_BUS_READY);
    return state + CONS32_SCENE_OFFSET + CONS32_SCENE_BYTES;
}

static void sprite_plain_pivot(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    pattern(state, 2);
    uint32_t words[16] = {0x00320064, 0x00080008, 0x01010028, 0x201};
    assert(put_sprite(state, 0, words));
    assert(vwrite(state, 0xf005c018, 77) == CONS32_BUS_READY);
    const uint8_t *back = submit(state);
    assert(back[42 * 640 + 92] == 33);
    assert(back[57 * 640 + 107] == 33);
    assert(back[50 * 640 + 105] == 40);
    assert(back[42 * 640 + 91] == 77);
    assert(back[50 * 640 + 108] == 77);
}

static void sprite_flips(uint8_t *state, uint32_t control, uint8_t next_pixel)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    pattern(state, 2);
    uint32_t words[16] = {0x00320064, 0x00080008, 0x01010028, control};
    assert(put_sprite(state, 0, words));
    const uint8_t *back = submit(state);
    assert(back[42 * 640 + 92] == 33);
    assert(back[43 * 640 + 93] == next_pixel);
}

static void sprite_viewport_clip(uint8_t *state, uint32_t position, uint32_t size,
                                 uint32_t visible_pixel, uint32_t clear_pixel, uint8_t color,
                                 uint32_t expected_area, Video_Box expected)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    pattern(state, 4);
    uint32_t words[16] = {position, 0, 0x03030028, 0x201};
    const uint8_t *descriptor = put_sprite(state, 0, words);
    assert(descriptor != NULL);
    Video_Box box;
    assert(video_sprite_box(descriptor, size, &box) == expected_area);
    assert(box.left == expected.left && box.top == expected.top);
    assert(box.right == expected.right && box.bottom == expected.bottom);
    assert(vwrite(state, 0xf005c014, size) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c018, 77) == CONS32_BUS_READY);
    const uint8_t *back = submit(state);
    assert(back[visible_pixel] == color);
    assert(back[clear_pixel] == 77);
}

static void sprite_extreme_coordinates(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    uint32_t words[16] = {0x8000, 0x7fff, 0x3f3f0028, 0x201};
    for (uint32_t tile = 40; tile < 4136; tile++) {
        for (uint32_t y = 0; y < 8; y++) {
            for (uint32_t x = 0; x < 8; x++) {
                put_tile_pixel(state, tile, x, y, 7);
            }
        }
    }
    const uint8_t *descriptor = put_sprite(state, 0, words);
    assert(descriptor != NULL);
    Video_Box box;
    assert(video_sprite_box(descriptor, 0x01e00280, &box) == 0);
    assert(video_sprite_sample(state, descriptor, INT32_MIN, INT32_MAX) == 0);
    const uint8_t *back = submit(state);
    for (uint32_t i = 0; i < CONS32_SCENE_BYTES; i++) {
        assert(back[i] == 0);
    }
}

static void sprite_disabled(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    pattern(state, 2);
    uint32_t words[16] = {0x00320064, 0x00080008, 0x01010028, 0x200};
    const uint8_t *descriptor = put_sprite(state, 0, words);
    assert(descriptor != NULL);
    Video_Box box;
    assert(video_sprite_box(descriptor, 0x01e00280, &box) == 0);
    assert(vwrite(state, 0xf005c018, 77) == CONS32_BUS_READY);
    assert(submit(state)[42 * 640 + 92] == 77);
}

static void sprite_tiles_wrap(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    uint32_t words[16] = {0, 0, 0x01011fff, 0xf01};
    put_tile_pixel(state, 8191, 0, 0, 1);
    put_tile_pixel(state, 0, 0, 0, 2);
    put_tile_pixel(state, 1, 0, 0, 3);
    put_tile_pixel(state, 2, 0, 0, 15);
    assert(put_sprite(state, 127, words));
    const uint8_t *back = submit(state);
    assert(back[0] == 241);
    assert(back[8] == 242);
    assert(back[8 * 640] == 243);
    assert(back[8 * 640 + 8] == 255);
}

void test_video_sprite(void)
{
    uint8_t *state = calloc(CONS32_DEVICE_BYTES, 1);
    assert(state != NULL);
    sprite_plain_pivot(state);
    sprite_flips(state, 0x205, 35);
    sprite_flips(state, 0x20d, 44);
    sprite_viewport_clip(state, 0xffecfff6, 0x01e00280, 0, 22, 43, 264, (Video_Box){0, 0, 22, 12});
    sprite_viewport_clip(state, 630, 0x01e00280, 639, 629, 42, 320, (Video_Box){630, 0, 640, 32});
    sprite_viewport_clip(state, 0x00e6012c, 0x00f00140, 239 * 640 + 319, 230 * 640 + 320, 34, 200,
                         (Video_Box){300, 230, 320, 240});
    sprite_extreme_coordinates(state);
    sprite_disabled(state);
    sprite_tiles_wrap(state);
    free(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
