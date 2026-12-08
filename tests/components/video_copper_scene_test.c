/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_copper_test.h"

#include <stdlib.h>

static void scene_latch(uint8_t *state, uint8_t *pixels)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    copper_write(state, 0xf005c014, 0x00040003);
    copper_write(state, 0xf005c018, 3);
    copper_write(state, 0xf005c040, 1);
    copper_write(state, 0xf005c080, 1);
    copper_write(state, 0xf0252004, 0x110000);
    copper_write(state, 0xf0252008, 0x002200);
    copper_write(state, 0xf025200c, 0x000033);
    copper_write(state, 0xf0252010, 0x444400);
    copper_write(state, 0xf0252014, 0x550055);
    copper_write(state, 0xf0252018, 0x006666);
    for (uint32_t y = 0; y < 8; y++) {
        copper_write(state, 0xf0200000 + 4 * y, 0x00002010);
    }

    copper_move(state, COPPER_SCENE_BANK, 0, 1, 0, 4);
    copper_move(state, COPPER_SCENE_BANK, 1, 1, 1, 1);
    copper_move(state, COPPER_SCENE_BANK, 2, 2, 0, 5);
    copper_move(state, COPPER_SCENE_BANK, 3, 2, 1, 2);
    copper_move(state, COPPER_SCENE_BANK, 4, 479, 0, 7);
    copper_write(state, COPPER_SCENE_SELECT, 1);
    copper_write(state, 0xf005c004, 1);
    copper_word(state, COPPER_SCENE_STATUS, 1);
    copper_word(state, 0xf005c024, 525);
    copper_word(state, COPPER_SCENE_BANK + 4, 4);
    assert(vbyte(state, COPPER_SCENE_BANK + 4, 6) == (CONS32_BUS_READY | CONS32_BUS_ERROR));

    copper_move(state, COPPER_SCENE_BANK + COPPER_BANK_SIZE, 0, 0, 0, 6);
    copper_write(state, COPPER_SCENE_SELECT, 3);
    copper_write(state, 0xf005c018, 6);
    copper_word(state, 0xf005c044, 0);
    copper_word(state, COPPER_SCENE_STATUS, 1);
    copper_tick(state, 524);
    copper_word(state, 0xf005c000, 1);
    copper_tick(state, 1);
    copper_word(state, 0xf005c000, 2);
    copper_write(state, COPPER_SCENE_BANK + 4, 6);
    copper_tick(state, 266667 - 525);

    copper_compose(state, pixels, 640, 480);
    copper_rgb(pixels, 640, 0, 0, 0x000033);
    copper_rgb(pixels, 640, 1, 0, 0x110000);
    copper_rgb(pixels, 640, 0, 1, 0x110000);
    copper_rgb(pixels, 640, 1, 1, 0x444400);
    copper_rgb(pixels, 640, 2, 1, 0x002200);
    copper_rgb(pixels, 640, 0, 2, 0x550055);
    copper_rgb(pixels, 640, 1, 2, 0x002200);
    copper_rgb(pixels, 640, 0, 3, 0x550055);

    copper_write(state, 0xf005c004, 1);
    copper_word(state, COPPER_SCENE_STATUS, 3);
    copper_tick(state, 266667);
    copper_compose(state, pixels, 640, 480);
    copper_rgb(pixels, 640, 0, 0, 0x006666);
}

static void scene_affine(uint8_t *state, uint8_t *pixels)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    copper_write(state, 0xf005c014, 0x00030002);
    copper_write(state, 0xf005c018, 5);
    copper_write(state, 0xf005c060, 0x1001);
    copper_write(state, 0xf005c080, 1);
    for (uint32_t y = 0; y < 8; y++) {
        copper_write(state, 0xf0200000 + 4 * y, 0x00004321);
    }
    for (uint32_t index = 1; index <= 5; index++) {
        copper_write(state, 0xf0252000 + 4 * index, 0x10101 * index);
    }

    copper_move(state, COPPER_SCENE_BANK, 0, 1, 3, 0x00020000);
    copper_move(state, COPPER_SCENE_BANK, 1, 1, 7, 0xfffd8000);
    copper_move(state, COPPER_SCENE_BANK, 2, 2, 7, 0);
    copper_write(state, COPPER_SCENE_SELECT, 1);
    copper_write(state, 0xf005c004, 1);
    copper_tick(state, 266667);
    copper_compose(state, pixels, 640, 480);
    copper_rgb(pixels, 640, 0, 0, 0x010101);
    copper_rgb(pixels, 640, 1, 0, 0x020202);
    /* The second row samples at X = -1.5 and X = 0.5 before taking the floor. */
    copper_rgb(pixels, 640, 0, 1, 0x050505);
    copper_rgb(pixels, 640, 1, 1, 0x010101);
    copper_rgb(pixels, 640, 0, 2, 0x020202);
    copper_rgb(pixels, 640, 1, 2, 0x040404);
}

static void scene_bad_list(uint8_t *state)
{
    static const uint32_t bad_entry[][2] = {
        {0x80100001, 9},             /* reserved encoding bit */
        {0, 1},                      /* nonzero END payload */
        {0x80000001 | (9 << 10), 7}, /* unknown target */
        {0x80000001, 256},           /* invalid backdrop */
        {0x80000000 | 480, 4},       /* beyond scene height */
        {0x80000000, 9},             /* decreasing row */
    };
    for (uint32_t i = 0; i < sizeof(bad_entry) / sizeof(bad_entry[0]); i++) {
        cons32_devices_reset(state, CONS32_RAM_BYTES);
        copper_write(state, 0xf005c018, 3);
        copper_move(state, COPPER_SCENE_BANK, 0, 1, 0, 8);
        copper_write(state, COPPER_SCENE_BANK + 8, bad_entry[i][0]);
        copper_write(state, COPPER_SCENE_BANK + 12, bad_entry[i][1]);
        copper_write(state, COPPER_SCENE_SELECT, 1);
        copper_write(state, 0xf005c004, 1);
        copper_word(state, COPPER_SCENE_STATUS, 0x00010100);
        copper_word(state, 0xf005c024, 514);
        assert(state[CONS32_SCENE_OFFSET + CONS32_SCENE_BYTES + 640] == 3);
        copper_write(state, COPPER_SCENE_BANK + 4, 14);
    }

    cons32_devices_reset(state, CONS32_RAM_BYTES);
    for (uint32_t i = 0; i < 9; i++) {
        copper_move(state, COPPER_SCENE_BANK, i, 0, 0, i);
    }
    copper_write(state, COPPER_SCENE_SELECT, 1);
    copper_write(state, 0xf005c004, 1);
    copper_word(state, COPPER_SCENE_STATUS, 0x00080100);
    copper_word(state, 0xf005c024, 521);
}

static void scene_maximum_cost(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    for (uint32_t i = 0; i < 1024; i++) {
        copper_move(state, COPPER_SCENE_BANK, i, i / 8, 0, i & 0xff);
    }
    copper_write(state, COPPER_SCENE_SELECT, 1);
    copper_write(state, 0xf005c004, 1);
    copper_word(state, COPPER_SCENE_STATUS, 0x03ff0100);
    copper_word(state, 0xf005c024, 1536);
    copper_tick(state, 266667);

    const uint32_t sprite_a[16] = {0, 0, 0, 3, 0x10000, 0, 0, 0x10000, 0, 0x01df027f};
    const uint32_t sprite_b[16] = {0, 0, 0, 3, 0x10000, 0, 0, 0x10000, 0, 0x00ff014f};
    assert(put_sprite(state, 0, sprite_a));
    assert(put_sprite(state, 1, sprite_b));
    copper_write(state, 0xf005c040, 1);
    copper_write(state, 0xf005c060, 1);
    copper_write(state, COPPER_SCENE_BANK + 8192 - 8, 0);
    copper_write(state, COPPER_SCENE_BANK + 8192 - 4, 0);
    copper_write(state, 0xf005c004, 1);
    copper_word(state, COPPER_SCENE_STATUS, 1);
    copper_word(state, 0xf005c020, 393216);
    copper_word(state, 0xf005c024, 177663);
    assert(cons32_devices_valid(state));
}

void test_video_copper_scene(void)
{
    uint8_t *state = calloc(1, CONS32_DEVICE_BYTES);
    uint8_t *pixels = malloc(CONS32_COMPOSE_MAX_BYTES);
    assert(state && pixels);
    scene_latch(state, pixels);
    scene_affine(state, pixels);
    scene_bad_list(state);
    scene_maximum_cost(state);
    free(pixels);
    free(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
