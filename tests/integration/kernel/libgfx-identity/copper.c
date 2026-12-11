/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "scene_assets.h"

/* identity_scene_copper, display_copper_shared and display_copper_during_frame (Graphics V2
 * Stage 7, Task 10), sixteen checkpoints in a buffered 640 session. The V1 scene engine runs a
 * committed scene-domain list as it renders. The V2 driver keeps the list in RAM and compiles it
 * into row tables at each submit: the backdrop's, BG0's, and BG1's of one word a row or of
 * eight. The scenes fit the minimum machine too, which streams those of two layers. The Display
 * Copper is the same hardware on both machines, and under the V2 driver it latches only when no
 * frame is running. */

#define SCENE CONS32_GFX_COPPER_SCENE
#define DISPLAY CONS32_GFX_COPPER_DISPLAY
#define MOVE(line, target, value) OK(gfx_copper_move(line, target, (uint32_t)(value)))

/* A triangle wave of period 64 and height 16. */
static uint32_t wave(uint32_t y)
{
    uint32_t phase = y & 63u;

    return phase < 32u ? phase / 2u : (63u - phase) / 2u;
}

/* Checkpoint 1: a backdrop gradient of 480 moves over the backdrop alone. Checkpoint 2: BG0
 * over it, whose transparent pixels show the gradient. */
static int32_t gradient(void)
{
    OK(gfx_scene_size(640, 480, 0x53));
    PART(whole_screen());
    OK(gfx_copper_begin(SCENE));
    for (uint32_t y = 0; y < 480u; y++) {
        MOVE(y, CONS32_COPPER_BACKDROP, (3u * y + 17u) & 255u);
    }
    OK(gfx_copper_commit(NULL));
    PART(scene_show(1));
    PART(layer_set(0, BG_ON(2, 0, 0), 13, 7, NULL));
    return scene_show(2);
}

/* Checkpoint 3: the scroll wave of system/graphics/copper.c on BG0's first 200 rows. The list
 * replaces the gradient, so the backdrop is the submitted one again. */
static int32_t scroll_wave(void)
{
    OK(gfx_copper_begin(SCENE));
    for (uint32_t y = 0; y < 200u; y++) {
        MOVE(y, CONS32_COPPER_BG0_SCROLL, CONS32_PACK_XY(13u + wave(y), 7u));
    }
    OK(gfx_copper_commit(NULL));
    return scene_show(3);
}

/* Checkpoint 4: BG1 affine with wrap, tilted from row 100 by a matrix that changes on every
 * row, under BG0 without a list of its own. Checkpoint 5: BG1 plain, with BG1_SCROLL alone. */
static int32_t plane(void)
{
    PART(layer_set(1, BG_ON(1, 1, 1) | BG_AFFINE | BG_WRAP, 0, 0, &turned));
    OK(gfx_copper_begin(SCENE));
    MOVE(100, CONS32_COPPER_BG1_PB, 0x3000);
    MOVE(100, CONS32_COPPER_BG1_PD, 0x14000);
    MOVE(100, CONS32_COPPER_BG1_REF_X, 90 << 16);
    MOVE(100, CONS32_COPPER_BG1_REF_Y, 300 << 16);
    for (uint32_t y = 100; y < 480u; y++) {
        MOVE(y, CONS32_COPPER_BG1_PA, 0x8000u + 0x180u * (y - 100u));
        MOVE(y, CONS32_COPPER_BG1_PC, 0u - 0x40u * (y - 100u));
    }
    OK(gfx_copper_commit(NULL));
    PART(scene_show(4));

    PART(layer_set(1, BG_ON(1, 1, 1), 5, 9, NULL));
    OK(gfx_copper_begin(SCENE));
    for (uint32_t y = 0; y < 480u; y += 4u) {
        MOVE(y, CONS32_COPPER_BG1_SCROLL, CONS32_PACK_XY(5u + 2u * wave(y), 9u + y / 8u));
    }
    OK(gfx_copper_commit(NULL));
    return scene_show(5);
}

/* The three tables at once, from row 40 on: the rows above it show the submitted values. */
static int32_t every_target(void)
{
    OK(gfx_copper_begin(SCENE));
    for (uint32_t y = 40; y < 480u; y += 2u) {
        if ((y & 15u) == 8u) {
            MOVE(y, CONS32_COPPER_BACKDROP, (y + 0x80u) & 255u);
        }
        MOVE(y, CONS32_COPPER_BG0_SCROLL, CONS32_PACK_XY(500u + wave(y), 250u));
        MOVE(y, CONS32_COPPER_BG1_PA, 0x28000u - 0x100u * y);
    }
    return gfx_copper_commit(NULL) == CONS32_DEVICE_OK ? 0 : __LINE__;
}

/* Checkpoint 6: all three tables with eight sprites of every priority, two of them affine,
 * whose matrices a BG1 table must not replace. Checkpoint 7: the same list over other submitted
 * values, which a table holds in the rows before its first move and in the words that no move
 * names. Checkpoint 8: the same list committed again and the same scene, unchanged. */
static int32_t tables_and_sprites(void)
{
    static const Cons32GfxMatrix wide = {0x20000, 0x2000, -0x2000, 0x20000};

    for (uint32_t i = 0; i < 8u; i++) {
        uint32_t affine = (i & 3u) == 1u ? CONS32_GFX_SPRITE_AFFINE : 0u;
        Cons32GfxSprite sprite = {120 + 50 * (int32_t)i, 20 + 55 * (int32_t)i, 20, 20,
                                  SPRITE_TILE + i, 5, 5, CONS32_GFX_SPRITE_ENABLE | affine,
                                  i & 3u, i + 1u, {0xC000, 0x5000, -0x5000, 0xC000}, {0, 0, 0, 0}};
        if (affine != 0) {
            OK(gfx_sprite_box(&sprite.matrix, 40, 40, 20, 20, &sprite.box));
        }
        OK(gfx_scene_sprite(i, &sprite));
    }
    PART(layer_set(0, BG_ON(1, 0, 0), 500, 250, NULL));
    PART(layer_set(1, BG_ON(1, 1, 1) | BG_AFFINE | BG_WRAP, 0, 0, &shrunk));
    PART(every_target());
    PART(scene_show(6));

    OK(gfx_scene_size(640, 480, 0x21));
    PART(layer_set(0, BG_ON(3, 0, 0), 40, 90, NULL));
    PART(layer_set(1, BG_ON(1, 1, 1) | BG_AFFINE, 0, 0, &wide));
    PART(scene_show(7));
    PART(every_target());
    return scene_show(8);
}

/* Checkpoint 9: moves on rows 0 and 479 of a 480-row scene; row 600 is no scene row, and the
 * call refuses it under both drivers. Checkpoint 10: a scene of 240 rows with moves on rows 0,
 * 239 and 300, the last below the viewport, where it writes nothing: BG1's scroll is named by
 * that move alone. */
static int32_t edges(void)
{
    Cons32GfxComposition window = {1, 100, 60, {120, 80, 320, 240}, KEY};

    OK(gfx_sprites_disable(0, 128));
    PART(layer_set(1, BG_ON(1, 1, 1), 5, 9, NULL));
    OK(gfx_copper_begin(SCENE));
    MOVE(0, CONS32_COPPER_BACKDROP, 0x91);
    MOVE(0, CONS32_COPPER_BG0_SCROLL, CONS32_PACK_XY(3, 3));
    MOVE(479, CONS32_COPPER_BACKDROP, 0x17);
    MOVE(479, CONS32_COPPER_BG0_SCROLL, CONS32_PACK_XY(200, 100));
    IS(gfx_copper_move(600, CONS32_COPPER_BACKDROP, 1), CONS32_DEVICE_INVALID);
    OK(gfx_copper_commit(NULL));
    PART(scene_show(9));

    OK(gfx_scene_size(320, 240, 0x2E));
    OK(gfx_scene_compose(&window));
    OK(gfx_copper_begin(SCENE));
    MOVE(0, CONS32_COPPER_BG0_SCROLL, CONS32_PACK_XY(9, 1));
    MOVE(239, CONS32_COPPER_BACKDROP, 0x6D);
    MOVE(239, CONS32_COPPER_BG0_SCROLL, CONS32_PACK_XY(70, 30));
    MOVE(300, CONS32_COPPER_BG1_SCROLL, CONS32_PACK_XY(100, 100));
    MOVE(300, CONS32_COPPER_BACKDROP, 0xFE);
    OK(gfx_copper_commit(NULL));
    PART(scene_show(10));
    OK(gfx_scene_size(640, 480, 0x53));
    return whole_screen();
}

/* Finishes a step form. */
static int32_t stepped(Cons32DeviceStatus status)
{
    while (status == CONS32_DEVICE_PENDING) {
        status = gfx_step(NULL, 0, NULL);
    }
    OK(status);
    return 0;
}

/* Checkpoint 11: an empty list, which moves nothing. Checkpoint 12: a list committed by the
 * step form. Checkpoint 13: the list disabled by the step form, and 14: one committed again
 * and disabled by gfx_copper_disable, both the picture of the submitted values. */
static int32_t off_and_on(void)
{
    OK(gfx_copper_begin(SCENE));
    OK(gfx_copper_commit(NULL));
    PART(scene_show(11));

    OK(gfx_copper_begin(SCENE));
    for (uint32_t y = 0; y < 480u; y += 3u) {
        MOVE(y, CONS32_COPPER_BACKDROP, (5u * y) & 255u);
        MOVE(y, CONS32_COPPER_BG1_SCROLL, CONS32_PACK_XY(5u + wave(2u * y), 9u));
    }
    PART(stepped(gfx_copper_commit_begin()));
    PART(scene_show(12));
    PART(stepped(gfx_copper_off_begin(SCENE)));
    PART(scene_show(13));

    uint32_t frame = 0;
    PART(every_target());
    IS(gfx_copper_disable(SCENE, &frame), CONS32_DEVICE_INVALID);
    OK(gfx_copper_disable(SCENE, NULL));
    return scene_show(14);
}

/* A display-domain list: the key off for the top rows, so the raster covers the scene there,
 * and a colour of each palette changed from row to row. */
static int32_t display_list(uint32_t salt)
{
    OK(gfx_copper_begin(DISPLAY));
    MOVE(0, CONS32_COPPER_PRESENT_CONTROL, 0);
    MOVE(96, CONS32_COPPER_PRESENT_CONTROL, 1);
    for (uint32_t y = 100; y < 480u; y += 2u) {
        MOVE(y, CONS32_COPPER_RASTER_RGB(0x20), (0x010203u * y + salt) & 0xFFFFFFu);
        MOVE(y, CONS32_COPPER_SCENE_RGB(0x53), ((0x030201u * y) ^ salt) & 0xFFFFFFu);
    }
    return 0;
}

/* display_copper_shared, checkpoint 15: with no frame running, the commit returns within three
 * vertical blanks, with the frame at which the list went live. */
static int32_t display_shared(void)
{
    uint32_t before = *CONS32_VIDEO_FRAME, frame = 0;

    PART(display_list(0x400000u));
    OK(gfx_copper_commit(&frame));
    CHECK(frame - before >= 1u && frame - before <= 3u && *CONS32_VIDEO_FRAME - before <= 3u);
    (void)gfx_checkpoint(15);
    return 0;
}

/* display_copper_during_frame, checkpoint 16: two fills of the page and the bars over them are
 * a frame of more than two intervals under the V2 driver. A list committed while it runs goes
 * live at the frame's publication, so the commit returns only then. */
static int32_t display_during_frame(void)
{
    Cons32GfxFrame status;
    uint32_t fence = 0, frame = 0;

    OK(gfx_fill(0, 0, 640, 480, 0x77));
    OK(gfx_fill(0, 0, 640, 480, KEY));
    for (int32_t i = 0; i < 8; i++) {
        OK(gfx_fill(80 * i + 10, 0, 12, 480, 0x20u + 9u * (uint32_t)i));
        OK(gfx_fill(0, 60 * i + 20, 640, 3, 0x90u + 5u * (uint32_t)i));
    }
    OK(gfx_flush(CONS32_GFX_FLIP, &fence));
    PART(display_list(0x104070u));
    OK(gfx_frame_wait(fence, CONS32_GFX_FRAME_STARTED, 0xffffffffu));
    if (v2_driver()) {
        OK(gfx_frame_status(&status));
        CHECK(status.state == 1 && status.cost > 2u * 266667u);
    }
    OK(gfx_copper_commit(&frame));
    if (v2_driver()) {
        OK(gfx_frame_wait(fence, CONS32_GFX_FRAME_PUBLISHED, 0));
    }
    OK(gfx_frame_wait(fence, CONS32_GFX_FRAME_PUBLISHED, 0xffffffffu));
    (void)gfx_checkpoint(16);
    OK(gfx_copper_disable(DISPLAY, NULL));
    return 0;
}

static int32_t session(void)
{
    PART(scene_session());
    PART(gradient());
    PART(scroll_wave());
    PART(plane());
    PART(tables_and_sprites());
    PART(edges());
    PART(off_and_on());
    PART(display_shared());
    PART(display_during_frame());
    OK(gfx_close());
    return 0;
}

int32_t main(void)
{
    static int32_t (*const tests[1])(void) = {session};

    return identity_run("copper", tests, 1);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
