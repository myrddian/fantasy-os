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

static void compose(uint8_t *state, uint8_t *pixels, uint32_t expected_width,
                    uint32_t expected_height)
{
    uint32_t width = 0, height = 0;
    assert(cons32_video_compose(state, pixels, 3 * expected_width * expected_height, &width,
                                &height) == 1);
    assert(width == expected_width && height == expected_height);
}

static void expect_pixel(const uint8_t *pixels, uint32_t width, uint32_t x, uint32_t y, uint8_t red,
                         uint8_t green, uint8_t blue)
{
    const uint8_t *pixel = pixels + 3 * (width * y + x);
    assert(pixel[0] == red && pixel[1] == green && pixel[2] == blue);
}

static void compose_legacy_sizes(uint8_t *state, uint8_t *pixels)
{
    const uint32_t required = 921600;
    uint32_t width = 17, height = 19;
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    memset(pixels, 0xa5, required + 1);

    assert(cons32_video_compose(state, pixels, required - 1, &width, &height) == 0);
    assert(width == 17 && height == 19);
    for (uint32_t i = 0; i <= required; i++) {
        assert(pixels[i] == 0xa5);
    }

    assert(vbyte(state, 0xf0000001, 3) == CONS32_BUS_READY);
    assert(cons32_video_compose(state, pixels, required + 1, &width, &height) == 1);
    assert(width == 640 && height == 480);
    expect_pixel(pixels, 640, 1, 0, 0, 0, 255);
    assert(pixels[required] == 0xa5);
}

static void compose_hires(uint8_t *state, uint8_t *pixels)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(vwrite(state, 0xf005c010, 1) == CONS32_BUS_READY);
    assert(vbyte(state, 0xf01bffff, 0xe0) == CONS32_BUS_READY);
    compose(state, pixels, 1024, 768);
    expect_pixel(pixels, 1024, 1023, 767, 255, 0, 0);

    assert(vwrite(state, 0xf0056000, 1) == CONS32_BUS_READY);
    assert(vbyte(state, 0xf0100000, 0xe0) == CONS32_BUS_READY);
    compose(state, pixels, 1024, 768);
    expect_pixel(pixels, 1024, 0, 0, 255, 0, 0);
    expect_pixel(pixels, 1024, 1023, 767, 255, 0, 0);
}

static void present(uint8_t *state, uint32_t control, uint32_t origin, uint32_t clip_origin,
                    uint32_t clip_size, uint32_t key)
{
    assert(vwrite(state, 0xf005c080, control) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c084, origin) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c088, clip_origin) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c08c, clip_size) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c090, key) == CONS32_BUS_READY);
}

static void tick_to_blank(uint8_t *state)
{
    video_write(state, VIDEO_ACCUMULATOR, 15999940);
    cons32_devices_tick(state);
}

static void compose_scene_key_clip_scale(uint8_t *state, uint8_t *pixels)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(vwrite(state, 0xf005c010, 1) == CONS32_BUS_READY);
    memset(state + CONS32_HIRES_OFFSET, 7, 786432);
    assert(vwrite(state, 0xf005001c, 0x000102) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf0252050, 0xaabbcc) == CONS32_BUS_READY);
    for (uint32_t row = 0; row < 4; row++) {
        memset(state + CONS32_SCENE_OFFSET + 640 * row, 20, 4);
    }
    video_write(state, VIDEO_FRONT_SIZE, 0x00040004);
    present(state, 3, 0x0014000a, 0x0014000c, 0x00640004, 7);

    compose(state, pixels, 1024, 768);
    expect_pixel(pixels, 1024, 12, 20, 0, 1, 2);
    tick_to_blank(state);
    assert(vwrite(state, 0xf0252050, 0x123456) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c080, 0) == CONS32_BUS_READY);
    assert(vbyte(state, 0xf010540d, 8) == CONS32_BUS_READY);
    compose(state, pixels, 1024, 768);

    expect_pixel(pixels, 1024, 10, 20, 0, 1, 2);
    expect_pixel(pixels, 1024, 12, 20, 0xaa, 0xbb, 0xcc);
    expect_pixel(pixels, 1024, 15, 27, 0xaa, 0xbb, 0xcc);
    expect_pixel(pixels, 1024, 16, 20, 0, 1, 2);
    expect_pixel(pixels, 1024, 13, 28, 0, 1, 2);
    expect_pixel(pixels, 1024, 13, 21, 0, 72, 0);
}

static void compose_window_offscreen(uint8_t *state, uint8_t *pixels)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(vwrite(state, 0xf005c010, 1) == CONS32_BUS_READY);
    state[CONS32_SCENE_OFFSET + 1] = 0xe0;
    state[CONS32_SCENE_OFFSET + 640 * 384 + 513] = 3;
    present(state, 3, 0xfffffffd, 0xff9cff9c, 0xffffffff, 0);
    tick_to_blank(state);

    compose(state, pixels, 1024, 768);
    expect_pixel(pixels, 1024, 0, 0, 255, 0, 0);
    expect_pixel(pixels, 1024, 1023, 767, 0, 0, 255);
    assert(vwrite(state, 0xf005c010, 0) == CONS32_BUS_READY);
    compose(state, pixels, 640, 480);
    expect_pixel(pixels, 640, 0, 0, 255, 0, 0);
}

static void compose_uses_front_size(uint8_t *state, uint8_t *pixels)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(vwrite(state, 0xf005c014, 0x00040004) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c018, 3) == CONS32_BUS_READY);
    present(state, 1, 0, 0, 0x01e00280, 0);
    assert(vwrite(state, 0xf005c004, 1) == CONS32_BUS_READY);
    for (uint32_t edge = 0; edge < 511; edge++) {
        cons32_devices_tick(state);
    }
    tick_to_blank(state);
    assert(vread(state, 0xf005c00c) == (CONS32_BUS_READY | 1));
    assert(vwrite(state, 0xf005c014, 0x01e00280) == CONS32_BUS_READY);
    state[CONS32_SCENE_OFFSET + CONS32_SCENE_BYTES + 4] = 3;
    compose(state, pixels, 640, 480);
    expect_pixel(pixels, 640, 3, 3, 0, 0, 255);
    expect_pixel(pixels, 640, 4, 0, 0, 0, 0);
}

static void compose_text_over_scene(uint8_t *state, uint8_t *pixels)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    memset(state + CONS32_SCENE_OFFSET, 0xe0, 8);
    present(state, 1, 0, 0, 0x01e00280, 0);
    tick_to_blank(state);

    assert(vwrite(state, 0xf0057000, 0x00002100) == CONS32_BUS_READY);
    assert(vbyte(state, 0xf0059000, 0x80) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf0056008, 0) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf0056000, 2) == CONS32_BUS_READY);
    compose(state, pixels, 640, 480);
    expect_pixel(pixels, 640, 0, 0, 0, 0, 85);
    expect_pixel(pixels, 640, 1, 0, 255, 0, 0);

    assert(vwrite(state, 0xf0056000, 1) == CONS32_BUS_READY);
    compose(state, pixels, 640, 480);
    expect_pixel(pixels, 640, 0, 0, 0, 0, 85);
    expect_pixel(pixels, 640, 1, 0, 0, 0, 170);
}

void test_video_compose(void)
{
    uint8_t *state = calloc(1, CONS32_DEVICE_BYTES);
    uint8_t *pixels = malloc(CONS32_COMPOSE_MAX_BYTES);
    assert(state && pixels);
    compose_legacy_sizes(state, pixels);
    compose_hires(state, pixels);
    compose_scene_key_clip_scale(state, pixels);
    compose_window_offscreen(state, pixels);
    compose_uses_front_size(state, pixels);
    compose_text_over_scene(state, pixels);
    free(pixels);
    free(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
