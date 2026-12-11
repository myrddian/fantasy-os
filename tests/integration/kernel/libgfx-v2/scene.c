/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "scene.h"

/* Scenes through LIBGFX's public calls (Graphics V2 Stage 7, Task 8), as the boot session of a
 * V1 machine and of a V2 machine with the oracle sizes: the sprite budget as gfx_frame_status
 * reports it and scene admission on both, and on the V2 machine what only its driver has
 * (scene_v2.c). cons32-gfxdiff compares what the scenes draw. */

int32_t scene_shown(void)
{
    uint32_t fence = 0;

    OK(gfx_scene_submit(&fence));
    OK(gfx_scene_wait(fence));
    return 0;
}

static Cons32GfxSprite plain(int32_t x, int32_t y, uint32_t tiles)
{
    Cons32GfxSprite sprite = {x, y, 0, 0, 0, tiles, tiles, CONS32_GFX_SPRITE_ENABLE, 0, 0,
                              {65536, 0, 0, 65536}, {0, 0, 0, 0}};
    return sprite;
}

static int32_t budget_is(uint32_t drawn, uint32_t dropped, uint32_t samples)
{
    Cons32GfxFrame frame;

    PART(scene_shown());
    OK(gfx_frame_status(&frame));
    CHECK(frame.sprites_drawn == drawn && frame.sprites_dropped == dropped);
    CHECK(frame.samples == samples && frame.streamed == 0);
    return 0;
}

/* budget_rule. 127 sprites of 64 x 64 inside the viewport: the 96th reaches the budget of
 * 393,216 samples exactly and is accepted, and the 31 after it are dropped, as is sprite 127,
 * which is clipped away and costs nothing but follows the first dropped sprite. Then the costs
 * one at a time: a plain box, a sprite clipped away, which counts as drawn, a disabled sprite,
 * the affine box of words 8 and 9, and a box that the viewport cuts. */
static int32_t budget_rule(void)
{
    Cons32GfxSprite sprite;

    OK(gfx_scene_size(640, 480, 0));
    for (uint32_t i = 0; i < 127u; i++) {
        sprite = plain(64 * (int32_t)(i % 9u), 64 * (int32_t)((i / 9u) % 7u), 8);
        OK(gfx_scene_sprite(i, &sprite));
    }
    sprite = plain(2000, 0, 8);
    OK(gfx_scene_sprite(127, &sprite));
    PART(budget_is(96, 32, 393216));

    OK(gfx_sprites_disable(0, 128));
    PART(budget_is(0, 0, 0));
    sprite = plain(0, 0, 8);
    OK(gfx_scene_sprite(0, &sprite));
    sprite = plain(2000, 0, 8);
    OK(gfx_scene_sprite(1, &sprite));
    sprite = plain(100, 100, 8);
    sprite.flags = 0;
    OK(gfx_scene_sprite(2, &sprite));
    sprite = plain(10, 10, 2);
    sprite.flags |= CONS32_GFX_SPRITE_AFFINE;
    sprite.box.x = -4;
    sprite.box.y = -4;
    sprite.box.width = 100;
    sprite.box.height = 50;
    OK(gfx_scene_sprite(3, &sprite));
    sprite = plain(-32, 100, 8);
    OK(gfx_scene_sprite(4, &sprite));
    PART(budget_is(4, 0, 4096u + 5000u + 2048u));
    OK(gfx_sprites_disable(0, 128));
    return 0;
}

/* scene_admission: a second submit before the first scene is shown is busy and leaves its fence
 * alone, the poll is pending until the publication and then OK, and only the last fence is
 * live. The submit follows a vertical blank, so none falls before the first poll. */
static int32_t scene_admission(void)
{
    uint32_t fence = 0, other = 0x12345678u;
    Cons32DeviceStatus status = CONS32_DEVICE_PENDING;

    WaitFrame();
    OK(gfx_scene_submit(&fence));
    CHECK(gfx_scene_submit(&other) == CONS32_DEVICE_BUSY && other == 0x12345678u);
    CHECK(gfx_scene_poll(fence) == CONS32_DEVICE_PENDING);
    CHECK(gfx_scene_poll(fence + 1u) == CONS32_DEVICE_CONFLICT);
    for (uint32_t i = 0; i < 600u && status == CONS32_DEVICE_PENDING; i++) {
        WaitFrame();
        status = gfx_scene_poll(fence);
    }
    CHECK(status == CONS32_DEVICE_OK);
    OK(gfx_scene_poll(fence));
    OK(gfx_scene_wait(fence));

    OK(gfx_scene_submit(&other));
    CHECK(other != fence && gfx_scene_poll(fence) == CONS32_DEVICE_CONFLICT);
    OK(gfx_scene_wait(other));
    OK(gfx_scene_poll(other));
    return 0;
}

/* The boot session is started again when it ends, so the probe parks once it has printed. */
int32_t main(void)
{
    Cons32GfxCaps caps;
    int32_t result = 1, test = 0;

    if (gfx_open(CONS32_GFX_BUFFERED_640, 0) == CONS32_DEVICE_OK &&
        gfx_caps(&caps) == CONS32_DEVICE_OK) {
        result = budget_rule();
        if (result == 0) {
            test = 1;
            result = scene_admission();
        }
        if (result == 0 && caps.driver == CONS32_GFX_DRIVER_V2) {
            test = 2;
            result = scene_v2();
        }
        if (result == 0 && gfx_close() != CONS32_DEVICE_OK) {
            result = __LINE__;
        }
    }
    if (result != 0) {
        Print("LIBGFX scene test %d check %d\n", test, result);
    } else {
        Print("LIBGFX scene checks passed on driver %u\n", caps.driver);
    }
    for (;;) {
        WaitFrame();
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
