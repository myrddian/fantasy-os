/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_test.h"

#include "../../hardware/devices/video_internal.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

static const uint32_t affine_sprite[16] = {
    0x00320064, 0x00080008, 0x01010028, 0x203, 0x10000, 0, 0, 0x10000, 0xfff4fff4, 0x00170017,
};

static void reset_sprite(uint8_t *state, uint32_t words[16])
{
    memcpy(words, affine_sprite, sizeof(affine_sprite));
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(vwrite(state, 0xf005c018, 77) == CONS32_BUS_READY);
    for (uint32_t y = 0; y < 16; y++) {
        for (uint32_t x = 0; x < 16; x++) {
            put_tile_pixel(state, 40 + 2 * (y / 8) + x / 8, x % 8, y % 8, 1 + (x + 3 * y) % 15);
        }
    }
}

static const uint8_t *submit(uint8_t *state)
{
    assert(vwrite(state, 0xf005c004, 1) == CONS32_BUS_READY);
    return state + CONS32_SCENE_OFFSET + CONS32_SCENE_BYTES;
}

static void sprite_affine_identity_matches_plain(uint8_t *state)
{
    uint32_t words[16];
    reset_sprite(state, words);
    words[3] = 0x201;
    const uint8_t *descriptor = put_sprite(state, 0, words);
    assert(descriptor != NULL);
    Video_Box box;
    assert(video_sprite_box(descriptor, 0x01e00280, &box) == 256);
    const uint8_t *back = submit(state);
    uint8_t plain[24][24];
    for (uint32_t y = 0; y < 24; y++) {
        memcpy(plain[y], back + (38 + y) * CONS32_SCENE_STRIDE + 88, 24);
    }

    reset_sprite(state, words);
    descriptor = put_sprite(state, 0, words);
    assert(descriptor != NULL);
    assert(video_sprite_box(descriptor, 0x01e00280, &box) == 576);
    assert(box.left == 88 && box.top == 38 && box.right == 112 && box.bottom == 62);
    back = submit(state);
    for (uint32_t y = 0; y < 24; y++) {
        assert(memcmp(plain[y], back + (38 + y) * CONS32_SCENE_STRIDE + 88, 24) == 0);
    }
}

static void rotate_90(uint32_t words[16])
{
    words[4] = 0;
    words[5] = 0xffff0000;
    words[6] = 0x10000;
    words[7] = 0;
}

static void sprite_rotate_90(uint8_t *state)
{
    uint32_t words[16];
    reset_sprite(state, words);
    rotate_90(words);
    assert(put_sprite(state, 0, words));
    const uint8_t *back = submit(state);
    assert(back[50 * CONS32_SCENE_STRIDE + 100] == 34); /* Source (7, 8). */
    assert(back[42 * CONS32_SCENE_STRIDE + 92] == 33);  /* Source (15, 0). */
    assert(back[57 * CONS32_SCENE_STRIDE + 107] == 33); /* Source (0, 15). */
}

static void sprite_rotate_45(uint8_t *state)
{
    uint32_t words[16];
    reset_sprite(state, words);
    words[4] = 46341;
    words[5] = UINT32_C(0) - 46341;
    words[6] = 46341;
    words[7] = 46341;
    assert(put_sprite(state, 0, words));
    const uint8_t *back = submit(state);
    assert(back[50 * CONS32_SCENE_STRIDE + 100] == 35); /* Source (8, 8). */
    assert(back[50 * CONS32_SCENE_STRIDE + 103] == 43); /* Source (10, 10). */
    assert(back[53 * CONS32_SCENE_STRIDE + 100] == 38); /* Source (5, 10). */
    assert(back[50 * CONS32_SCENE_STRIDE + 91] == 40);  /* Source (1, 2). */
    assert(back[38 * CONS32_SCENE_STRIDE + 88] == 77);  /* Negative source Y. */
}

static void sprite_scale_2(uint8_t *state)
{
    uint32_t words[16];
    reset_sprite(state, words);
    words[4] = 0x8000;
    words[7] = 0x8000;
    assert(put_sprite(state, 0, words));
    const uint8_t *back = submit(state);
    assert(back[47 * CONS32_SCENE_STRIDE + 105] == 46); /* Source (10, 6). */
}

static void sprite_floor_not_truncate(uint8_t *state)
{
    uint32_t words[16];
    reset_sprite(state, words);
    words[1] = 0x00080000;
    assert(put_sprite(state, 0, words));
    const uint8_t *back = submit(state);
    assert(back[50 * CONS32_SCENE_STRIDE + 99] == 77);  /* Source X is -1. */
    assert(back[50 * CONS32_SCENE_STRIDE + 100] == 42); /* Source (0, 8). */
}

static void sprite_affine_flip(uint8_t *state)
{
    uint32_t words[16];
    reset_sprite(state, words);
    rotate_90(words);
    words[3] = 0x207;
    assert(put_sprite(state, 0, words));
    const uint8_t *back = submit(state);
    assert(back[50 * CONS32_SCENE_STRIDE + 100] == 35); /* Source (8, 8). */
}

static void sprite_512_source(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    uint32_t words[16] = {0, 0, 0x3f3f1000, 0x201};
    put_tile_pixel(state, 7935, 7, 7, 7);
    const uint8_t *descriptor = put_sprite(state, 0, words);
    assert(descriptor != NULL);
    Video_Box box;
    assert(video_sprite_box(descriptor, 0x01e00280, &box) == 245760);
    assert(box.left == 0 && box.top == 0 && box.right == 512 && box.bottom == 480);
    const uint8_t *back = submit(state);
    assert(back[479 * CONS32_SCENE_STRIDE + 511] == 39);
    assert(back[479 * CONS32_SCENE_STRIDE + 512] == 0);

    cons32_devices_reset(state, CONS32_RAM_BYTES);
    words[2] = 0x3f3f1f40;
    put_tile_pixel(state, 0, 0, 0, 9);
    assert(put_sprite(state, 0, words));
    back = submit(state);
    assert(back[24 * CONS32_SCENE_STRIDE] == 41);
}

static void sprite_affine_extreme_matrix(uint8_t *state)
{
    uint32_t words[16];
    reset_sprite(state, words);
    for (uint32_t word = 4; word <= 7; word++) {
        words[word] = 0x80000000;
    }
    words[8] = 0xfc00fc00;
    words[9] = 0x07ff07ff;
    const uint8_t *descriptor = put_sprite(state, 0, words);
    assert(descriptor != NULL);
    Video_Box box;
    assert(video_sprite_box(descriptor, 0x01e00280, &box) == 307200);
    assert(video_sprite_sample(state, descriptor, INT32_MIN, INT32_MAX) == 0);
    const uint8_t *back = submit(state);
    for (uint32_t y = 0; y < 480; y++) {
        for (uint32_t x = 0; x < 640; x++) {
            /* The matrix maps x + y = 149 to (8, 8), and every other point outside the source. */
            assert(back[y * CONS32_SCENE_STRIDE + x] == (x + y == 149 ? 35 : 77));
        }
    }
}

void test_video_rotate(void)
{
    uint8_t *state = calloc(CONS32_DEVICE_BYTES, 1);
    assert(state != NULL);
    sprite_affine_identity_matches_plain(state);
    sprite_rotate_90(state);
    sprite_rotate_45(state);
    sprite_scale_2(state);
    sprite_floor_not_truncate(state);
    sprite_affine_flip(state);
    sprite_512_source(state);
    sprite_affine_extreme_matrix(state);
    free(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
