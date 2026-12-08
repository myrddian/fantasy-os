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

#define STATUS_REG UINT32_C(0xf005c000)
#define SUBMIT_REG UINT32_C(0xf005c004)
#define FRAME_REG UINT32_C(0xf005c008)
#define PUBLISHED_REG UINT32_C(0xf005c00c)
#define RENDER_EDGES_REG UINT32_C(0xf005c024)
#define FIRST_VBLANK UINT32_C(266667)
#define SECOND_VBLANK UINT32_C(533334)

static void tick(uint8_t *state, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        cons32_devices_tick(state);
    }
}

static void expect_word(uint8_t *state, uint32_t address, uint32_t value)
{
    assert(vread(state, address) == (CONS32_BUS_READY | value));
}

static void vblank_edges(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(vwrite(state, 0xf005a004, 0x40) == CONS32_BUS_READY);
    tick(state, FIRST_VBLANK - 1);
    expect_word(state, FRAME_REG, 0);
    expect_word(state, 0xf005a000, 0);
    assert(cons32_devices_irq(state) == 0);
    tick(state, 1);
    expect_word(state, FRAME_REG, 1);
    expect_word(state, 0xf005a000, 0x40);
    assert(cons32_devices_irq(state) == 1);
    assert(vwrite(state, 0xf005a008, 0x40) == CONS32_BUS_READY);
    tick(state, SECOND_VBLANK - FIRST_VBLANK - 1);
    expect_word(state, FRAME_REG, 1);
    expect_word(state, 0xf005a000, 0);
    tick(state, 1);
    expect_word(state, FRAME_REG, 2);
    expect_word(state, 0xf005a000, 0x40);
    tick(state, 800000 - SECOND_VBLANK - 1);
    expect_word(state, FRAME_REG, 2);
    tick(state, 1);
    expect_word(state, FRAME_REG, 3);
    tick(state, 16000000 - 800000 - 1);
    expect_word(state, FRAME_REG, 59);
    tick(state, 1);
    expect_word(state, FRAME_REG, 60);
}

static void render_edges_formula(void)
{
    assert(video_render_edges(0, 0) == 512);
    assert(video_render_edges(307200, 0) == 38912);
    assert(video_render_edges(614400, 393216) == 175616);
    assert(video_render_edges(1, 1) == 514);
    assert(video_render_edges(153600, 0) == 19712);
}

static void render_edges_for_enabled_layers(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(vwrite(state, 0xf005c014, 0x00f00140) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c040, 1) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c060, 0x1001) == CONS32_BUS_READY);
    assert(vwrite(state, SUBMIT_REG, 1) == CONS32_BUS_READY);
    expect_word(state, RENDER_EDGES_REG, 19712);
}

static void submit_busy_ready(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    tick(state, 1000);
    assert(vwrite(state, 0xf005c014, 0x00f00140) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c018, 9) == CONS32_BUS_READY);
    assert(vwrite(state, SUBMIT_REG, 1) == CONS32_BUS_READY);
    expect_word(state, STATUS_REG, 1);
    expect_word(state, RENDER_EDGES_REG, 512);
    for (uint32_t i = 0; i < CONS32_SCENE_BYTES; i++) {
        assert(state[CONS32_SCENE_OFFSET + i] == 0);
        assert(state[CONS32_SCENE_OFFSET + CONS32_SCENE_BYTES + i] == 9);
    }

    tick(state, 511);
    expect_word(state, STATUS_REG, 1);
    tick(state, 1);
    expect_word(state, STATUS_REG, 2);
    expect_word(state, PUBLISHED_REG, 0);
    assert(video_read(state, VIDEO_FRONT) == 0);
}

static void publish_at_vblank(uint8_t *state)
{
    submit_busy_ready(state);
    assert(vwrite(state, 0xf005c014, 0x01e00280) == CONS32_BUS_READY);
    assert(video_read(state, VIDEO_BACK_SIZE) == 0x00f00140);
    assert(video_read(state, VIDEO_FRONT_SIZE) == 0x01e00280);
    tick(state, FIRST_VBLANK - 1000 - 512 - 1);
    expect_word(state, PUBLISHED_REG, 0);
    expect_word(state, FRAME_REG, 0);
    tick(state, 1);
    assert(video_read(state, VIDEO_FRONT) == 1);
    assert(video_read(state, VIDEO_FRONT_SIZE) == 0x00f00140);
    expect_word(state, PUBLISHED_REG, 1);
    expect_word(state, STATUS_REG, 0);
    expect_word(state, FRAME_REG, 1);
}

static void late_render_skips_vblank(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    tick(state, FIRST_VBLANK - 100);
    assert(vwrite(state, 0xf005c040, 1) == CONS32_BUS_READY);
    assert(vwrite(state, SUBMIT_REG, 1) == CONS32_BUS_READY);
    expect_word(state, RENDER_EDGES_REG, 38912);
    tick(state, 100);
    expect_word(state, FRAME_REG, 1);
    expect_word(state, PUBLISHED_REG, 0);
    expect_word(state, STATUS_REG, 1);
    tick(state, SECOND_VBLANK - FIRST_VBLANK - 1);
    expect_word(state, PUBLISHED_REG, 0);
    expect_word(state, STATUS_REG, 2);
    tick(state, 1);
    expect_word(state, FRAME_REG, 2);
    expect_word(state, PUBLISHED_REG, 1);
}

static void ready_on_vblank_edge(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    tick(state, FIRST_VBLANK - 512);
    assert(vwrite(state, SUBMIT_REG, 1) == CONS32_BUS_READY);
    tick(state, 511);
    expect_word(state, STATUS_REG, 1);
    expect_word(state, PUBLISHED_REG, 0);
    tick(state, 1);
    expect_word(state, STATUS_REG, 0);
    expect_word(state, PUBLISHED_REG, 1);
    expect_word(state, FRAME_REG, 1);
}

static void expect_refused_submit(uint8_t *state, uint32_t value)
{
    const uint32_t graphics_bytes = CONS32_DEVICE_BYTES - CONS32_VIDEO_OFFSET;
    uint8_t *saved = malloc(graphics_bytes);
    assert(saved != NULL);
    memcpy(saved, state + CONS32_VIDEO_OFFSET, graphics_bytes);
    assert(vwrite(state, SUBMIT_REG, value) == BUS_FAILURE);
    assert(memcmp(saved, state + CONS32_VIDEO_OFFSET, graphics_bytes) == 0);
    free(saved);
}

static void submit_refused_when_not_idle(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    expect_refused_submit(state, 2);

    assert(vwrite(state, 0xf005c018, 9) == CONS32_BUS_READY);
    assert(vwrite(state, SUBMIT_REG, 1) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c018, 7) == CONS32_BUS_READY);
    expect_word(state, STATUS_REG, 1);
    expect_refused_submit(state, 1);
    tick(state, 512);
    expect_word(state, STATUS_REG, 2);
    expect_refused_submit(state, 1);
}

static void busy_refuses_tile_and_map_writes(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(vbyte(state, 0xf0200000, 3) == CONS32_BUS_READY);
    assert(vbyte(state, 0xf0248000, 5) == CONS32_BUS_READY);
    assert(vwrite(state, SUBMIT_REG, 1) == CONS32_BUS_READY);
    assert(vbyte(state, 0xf0200000, 4) == BUS_FAILURE);
    assert(vbyte(state, 0xf0248000, 6) == BUS_FAILURE);
    expect_word(state, 0xf0200000, 3);
    expect_word(state, 0xf0248000, 5);
    assert(vbyte(state, 0xf0250000, 7) == CONS32_BUS_READY);
    assert(vbyte(state, 0xf0252000, 8) == CONS32_BUS_READY);
    assert(vbyte(state, 0xf0100000, 9) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c044, 10) == CONS32_BUS_READY);

    tick(state, 512);
    expect_word(state, STATUS_REG, 2);
    assert(vbyte(state, 0xf0248000, 6) == CONS32_BUS_READY);
    tick(state, FIRST_VBLANK - 512);
    expect_word(state, STATUS_REG, 0);
    assert(vbyte(state, 0xf0200000, 4) == CONS32_BUS_READY);
    expect_word(state, 0xf0200000, 4);
}

static void vblank_latches_presentation(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    const uint8_t *display_entry = state + CONS32_SCENE_PALETTE_OFFSET + 1024 + 4;
    assert(vwrite(state, 0xf005c090, 5) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf0252004, 0x123456) == CONS32_BUS_READY);
    tick(state, FIRST_VBLANK - 1);
    assert(video_read(state, VIDEO_DISPLAY_KEY) == 0);
    assert(le_read(display_entry) == 0x000055);
    assert(vwrite(state, SUBMIT_REG, 1) == CONS32_BUS_READY);
    tick(state, 1);
    expect_word(state, STATUS_REG, 1);
    assert(video_read(state, VIDEO_DISPLAY_KEY) == 5);
    assert(le_read(display_entry) == 0x123456);
}

void test_video_frame(void)
{
    uint8_t *state = calloc(CONS32_DEVICE_BYTES, 1);
    assert(state != NULL);
    vblank_edges(state);
    render_edges_formula();
    render_edges_for_enabled_layers(state);
    publish_at_vblank(state);
    late_render_skips_vblank(state);
    ready_on_vblank_edge(state);
    submit_refused_when_not_idle(state);
    busy_refuses_tile_and_map_writes(state);
    vblank_latches_presentation(state);
    free(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
