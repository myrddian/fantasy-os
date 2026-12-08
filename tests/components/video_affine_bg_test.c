/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_test.h"

#include "../../hardware/devices/video_internal.h"

#include <assert.h>
#include <stdlib.h>

static uint32_t expected(uint32_t mx, uint32_t my)
{
    return 17 + (mx + 3 * my) % 15;
}

static void reset_affine_map(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(vwrite(state, 0xf005c060, 0x1001) == CONS32_BUS_READY);
    for (uint32_t ty = 0; ty < 32; ty++) {
        for (uint32_t tx = 0; tx < 32; tx++) {
            uint32_t tile = 32 * ty + tx;
            put_map(state, 1, tx, ty, 0x1000 | tile);
            for (uint32_t y = 0; y < 8; y++) {
                for (uint32_t x = 0; x < 8; x++) {
                    uint32_t nibble = expected(8 * tx + x, 8 * ty + y) - 16;
                    put_tile_pixel(state, tile, x, y, nibble);
                }
            }
        }
    }
}

static void affine_identity(uint8_t *state)
{
    reset_affine_map(state);
    assert(vwrite(state, 0xf005c064, 0x00010001) == CONS32_BUS_READY);
    assert(video_background_sample(state, 1, 17, 9) == expected(17, 9));

    assert(vwrite(state, 0xf005c014, 0x000a0012) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c004, 1) == CONS32_BUS_READY);
    const uint8_t *back = state + CONS32_SCENE_OFFSET + CONS32_SCENE_BYTES;
    assert(back[9 * CONS32_SCENE_STRIDE + 17] == 31);
}

static void affine_rotate_90(uint8_t *state)
{
    reset_affine_map(state);
    assert(vwrite(state, 0xf005c068, 0) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c06c, 0xffff0000) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c070, 0x00010000) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c074, 0) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c078, 0x00400000) == CONS32_BUS_READY);

    assert(video_background_sample(state, 1, 5, 0) == expected(63, 5));
    assert(video_background_sample(state, 1, 0, 10) == expected(53, 0));
    assert(video_background_sample(state, 1, 0, 64) == 0);
    assert(vwrite(state, 0xf005c060, 0x3001) == CONS32_BUS_READY);
    assert(video_background_sample(state, 1, 0, 64) == expected(255, 0));
    assert(video_background_sample(state, 1, 0, 65) == expected(254, 0));
}

static void affine_scale_half(uint8_t *state)
{
    reset_affine_map(state);
    assert(vwrite(state, 0xf005c068, 0x00008000) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c074, 0x00008000) == CONS32_BUS_READY);
    assert(video_background_sample(state, 1, 9, 4) == expected(4, 2));
}

static void affine_negative_ref(uint8_t *state)
{
    reset_affine_map(state);
    assert(vwrite(state, 0xf005c078, 0xffff8000) == CONS32_BUS_READY);
    assert(video_background_sample(state, 1, 0, 0) == expected(0, 0));

    assert(vwrite(state, 0xf005c078, 0xffff0000) == CONS32_BUS_READY);
    assert(video_background_sample(state, 1, 0, 0) == 0);
    assert(vwrite(state, 0xf005c060, 0x3001) == CONS32_BUS_READY);
    assert(video_background_sample(state, 1, 0, 0) == expected(255, 0));

    assert(vwrite(state, 0xf005c078, 0) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c07c, 0xfffe0000) == CONS32_BUS_READY);
    assert(video_background_sample(state, 1, 0, 0) == expected(0, 254));
}

void test_video_affine_bg(void)
{
    uint8_t *state = calloc(CONS32_DEVICE_BYTES, 1);
    assert(state != NULL);
    affine_identity(state);
    affine_rotate_90(state);
    affine_scale_half(state);
    affine_negative_ref(state);
    free(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
