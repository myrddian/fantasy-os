/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_test.h"

#include <assert.h>
#include <stdlib.h>

#define STATUS_REG UINT32_C(0xf005c000)
#define SUBMIT_REG UINT32_C(0xf005c004)
#define PUBLISHED_REG UINT32_C(0xf005c00c)
#define SCENE_SIZE_REG UINT32_C(0xf005c014)
#define SPRITE_RESULT_REG UINT32_C(0xf005c01c)
#define SPRITE_SAMPLES_REG UINT32_C(0xf005c020)
#define RENDER_EDGES_REG UINT32_C(0xf005c024)
#define BG0_CONTROL_REG UINT32_C(0xf005c040)
#define BG1_CONTROL_REG UINT32_C(0xf005c060)

static void identity_sprite(uint8_t *state, uint32_t index, uint32_t position, uint32_t width,
                            uint32_t height, uint32_t control, uint32_t tile)
{
    uint32_t words[16] = {
        position, 0, tile,    control | 2, 0x10000,
        0,        0, 0x10000, 0,           ((height - 1) << 16) | (width - 1),
    };
    assert(put_sprite(state, index, words));
}

static void expect_word(uint8_t *state, uint32_t address, uint32_t value)
{
    assert(vread(state, address) == (CONS32_BUS_READY | value));
}

static void tick(uint8_t *state, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        cons32_devices_tick(state);
    }
}

static void budget_fixture(uint8_t *state, uint32_t second_width)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    put_tile_pixel(state, 0, 1, 0, 3);
    put_tile_pixel(state, 1, 0, 0, 7);
    put_tile_pixel(state, 2, 0, 0, 4);
    /* The first two boxes overlap and extend beyond their one-tile sources. */
    identity_sprite(state, 0, 0, 640, 480, 0x31, 0);
    identity_sprite(state, 1, 0, second_width, 256, 0x11, 2);
    identity_sprite(state, 2, 600, 8, 8, 1, 1);
    identity_sprite(state, 3, 0, 8, 8, 0, 1);
    identity_sprite(state, 4, 640, 8, 8, 1, 1);
}

static void budget_exact_fit(uint8_t *state)
{
    budget_fixture(state, 336);
    assert(vwrite(state, SUBMIT_REG, 1) == CONS32_BUS_READY);
    expect_word(state, SPRITE_SAMPLES_REG, 393216);
    expect_word(state, SPRITE_RESULT_REG, 0x00020002);
    expect_word(state, STATUS_REG, 5);
    expect_word(state, RENDER_EDGES_REG, 98816);

    const uint8_t *back = state + CONS32_SCENE_OFFSET + CONS32_SCENE_BYTES;
    assert(back[0] == 4);
    assert(back[1] == 3);
    assert(back[600] == 0);
}

static void budget_one_over(uint8_t *state)
{
    budget_fixture(state, 337);
    assert(vwrite(state, SUBMIT_REG, 1) == CONS32_BUS_READY);
    expect_word(state, SPRITE_SAMPLES_REG, 307200);
    expect_word(state, SPRITE_RESULT_REG, 0x00030001);
    expect_word(state, STATUS_REG, 5);
    expect_word(state, RENDER_EDGES_REG, 77312);
}

static void budget_clipped_sprite_drawn(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    put_tile_pixel(state, 1, 0, 0, 7);
    identity_sprite(state, 0, 640, 8, 8, 1, 1);
    identity_sprite(state, 127, (479u << 16) | 639, 8, 8, 1, 1);
    assert(vwrite(state, SUBMIT_REG, 1) == CONS32_BUS_READY);
    expect_word(state, SPRITE_SAMPLES_REG, 1);
    expect_word(state, SPRITE_RESULT_REG, 2);
    expect_word(state, STATUS_REG, 1);
    expect_word(state, RENDER_EDGES_REG, 513);

    const uint8_t *back = state + CONS32_SCENE_OFFSET + CONS32_SCENE_BYTES;
    assert(back[479 * 640 + 639] == 7);
}

static void budget_exact_fit_with_no_cost(uint8_t *state)
{
    budget_fixture(state, 336);
    identity_sprite(state, 2, 640, 8, 8, 1, 1);
    identity_sprite(state, 3, 600, 1, 1, 1, 1);
    assert(vwrite(state, SUBMIT_REG, 1) == CONS32_BUS_READY);
    expect_word(state, SPRITE_SAMPLES_REG, 393216);
    expect_word(state, SPRITE_RESULT_REG, 0x00020003);
    expect_word(state, STATUS_REG, 5);
}

static void budget_dropped_flag_resets(uint8_t *state)
{
    budget_one_over(state);
    tick(state, 266667);
    expect_word(state, PUBLISHED_REG, 1);
    expect_word(state, STATUS_REG, 4);
    assert(vwrite(state, 0xf025004c, 0) == CONS32_BUS_READY);
    assert(vwrite(state, SUBMIT_REG, 1) == CONS32_BUS_READY);
    expect_word(state, SPRITE_SAMPLES_REG, 307264);
    expect_word(state, SPRITE_RESULT_REG, 3);
    expect_word(state, STATUS_REG, 1);
    expect_word(state, RENDER_EDGES_REG, 77328);

    const uint8_t *back = state + CONS32_SCENE_OFFSET;
    assert(back[600] == 7);
}

static void render_edges_with_layers(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(vwrite(state, SCENE_SIZE_REG, 0x00f00140) == CONS32_BUS_READY);
    assert(vwrite(state, BG0_CONTROL_REG, 1) == CONS32_BUS_READY);
    assert(vwrite(state, BG1_CONTROL_REG, 0x1001) == CONS32_BUS_READY);
    assert(vwrite(state, SUBMIT_REG, 1) == CONS32_BUS_READY);
    expect_word(state, SPRITE_SAMPLES_REG, 0);
    expect_word(state, SPRITE_RESULT_REG, 0);
    expect_word(state, RENDER_EDGES_REG, 19712);
}

static void budget_ignores_transparency(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    identity_sprite(state, 0, 10, 13, 11, 1, 0);
    assert(vwrite(state, 0xf005c018, 77) == CONS32_BUS_READY);
    assert(vwrite(state, SUBMIT_REG, 1) == CONS32_BUS_READY);
    expect_word(state, SPRITE_SAMPLES_REG, 143);
    expect_word(state, SPRITE_RESULT_REG, 1);
    expect_word(state, RENDER_EDGES_REG, 548);

    const uint8_t *back = state + CONS32_SCENE_OFFSET + CONS32_SCENE_BYTES;
    assert(back[10] == 77);
}

static void render_edges_maximum(uint8_t *state)
{
    budget_fixture(state, 336);
    assert(vwrite(state, BG0_CONTROL_REG, 1) == CONS32_BUS_READY);
    assert(vwrite(state, BG1_CONTROL_REG, 0x1001) == CONS32_BUS_READY);
    assert(vwrite(state, SUBMIT_REG, 1) == CONS32_BUS_READY);
    expect_word(state, RENDER_EDGES_REG, 175616);
    tick(state, 175615);
    expect_word(state, STATUS_REG, 5);
    tick(state, 1);
    expect_word(state, STATUS_REG, 6);
    expect_word(state, PUBLISHED_REG, 0);
}

void test_video_budget(void)
{
    uint8_t *state = calloc(CONS32_DEVICE_BYTES, 1);
    assert(state != NULL);
    budget_exact_fit(state);
    budget_one_over(state);
    budget_clipped_sprite_drawn(state);
    budget_exact_fit_with_no_cost(state);
    budget_dropped_flag_resets(state);
    render_edges_with_layers(state);
    budget_ignores_transparency(state);
    render_edges_maximum(state);
    free(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
