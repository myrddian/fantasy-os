/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "session.h"

#define UNPORTED(call) CHECK((call) == CONS32_DEVICE_FAULT_UNAVAILABLE)

/* The calls a later task ports. Each reaches a V1 engine, a retired register or V1 graphics
 * memory under the V1 driver, so under the V2 driver it refuses before that: on this machine a
 * retired address is a bus refusal that ends the program, and scratch is the working bank. */
static int32_t unported_calls(void)
{
    static const uint8_t bytes[32] = {1, 2, 3, 4};
    Cons32GfxBlit copy = {0, 0, 0, 0, 16, 16, 8, 8, 0};

    UNPORTED(gfx_text(0, 0, bytes, 4, 1, 2));
    UNPORTED(gfx_text_begin(0, 0, 4, 1, 2));
    UNPORTED(gfx_queue_begin());
    UNPORTED(gfx_queue_add(&copy, CONS32_GFX_QUEUE_COPY));
    CHECK(gfx_queue_submit(0) == CONS32_DEVICE_INVALID);
    OK(gfx_font_reload());
    return 0;
}

/* The calls of Task 5 once each, with the checks they share with the V1 driver. The identity
 * programs compare what they draw. */
static int32_t raster_calls(void)
{
    static const uint8_t bytes[32] = {1, 2, 3, 4};
    Cons32GfxBlit copy = {0, 0, 0, 0, 16, 16, 8, 8, 0};
    uint32_t handle = 0;

    OK(gfx_line(0, 0, 5, 5, 1));
    OK(gfx_line_begin(5, 5, 0, 9, 1));
    OK(gfx_blit(&copy));
    OK(gfx_blit_key(&copy));
    OK(gfx_blit_begin(&copy, 0));
    CHECK(gfx_expand(0, 0, 0, 8, 8, 1, 2) == CONS32_DEVICE_INVALID);
    OK(gfx_bitmap_alloc(8, 4, &handle));
    CHECK(gfx_bitmap_upload(handle, bytes, 31, 8) == CONS32_DEVICE_INVALID);
    OK(gfx_bitmap_upload(handle, bytes, 32, 8));
    OK(gfx_expand(3, 3, handle, 64, 4, 1, 2));
    copy.source = handle;
    OK(gfx_blit(&copy));
    OK(gfx_raster_copy(0, 0, bytes, 4, 4, 4));
    CHECK(gfx_raster_copy(1021, 0, bytes, 4, 4, 4) == CONS32_DEVICE_INVALID);
    OK(gfx_bitmap_free(handle));
    CHECK(gfx_bitmap_free(handle) == CONS32_DEVICE_INVALID);
    return 0;
}

static int32_t scene_calls(void)
{
    static const uint32_t tile[8] = {0x11111111u};
    static const uint16_t entries[2] = {1, 2};
    Cons32GfxBackground background = {0, 0, 0, {0x10000, 0, 0, 0x10000}, 0, 0};
    Cons32GfxSprite sprite = {0, 0, 0, 0, 0, 1, 1, 0, 0, 0, {0x10000, 0, 0, 0x10000}, {0, 0, 0, 0}};
    uint32_t fence = 0, job = 0;

    UNPORTED(gfx_tile_upload(0, (const uint8_t *)tile, 32));
    UNPORTED(gfx_map_upload(0, 0, entries, 4));
    UNPORTED(gfx_scene_size(320, 240, 0));
    UNPORTED(gfx_scene_background(0, &background));
    UNPORTED(gfx_scene_sprite(0, &sprite));
    UNPORTED(gfx_sprites_disable(0, 1));
    UNPORTED(gfx_scene_submit(&fence));
    UNPORTED(gfx_scene_poll(0));
    UNPORTED(gfx_scene_wait(0));
    UNPORTED(gfx_tile_upload_prepare(0, (const uint8_t *)tile, 32, &job));
    /* The scene Copper is drafted in RAM as under V1; committing it needs the scene builder. */
    OK(gfx_copper_begin(CONS32_GFX_COPPER_SCENE));
    OK(gfx_copper_move(4, CONS32_COPPER_BACKDROP, 3));
    UNPORTED(gfx_copper_commit(NULL));
    UNPORTED(gfx_copper_commit_begin());
    UNPORTED(gfx_copper_disable(CONS32_GFX_COPPER_SCENE, NULL));
    UNPORTED(gfx_copper_off_begin(CONS32_GFX_COPPER_SCENE));
    CHECK(fence == 0 && job == 0);
    return 0;
}

/* The shared code: memories and registers both devices keep at the same addresses. */
static int32_t shared_calls(void)
{
    Cons32GfxComposition placed = {0, 0, 0, {0, 0, 640, 480}, 0};
    Cons32GfxRegion region = {8, 8, 64, 48, 0, 0, 1, 1}, off = {0, 0, 0, 0, 0, 0, 0, 0};
    Cons32GfxGlyphs glyphs = {0, CONS32_GFX_GLYPH_8X16, 0, 0, 0};
    Cons32GfxRect mark = {10, 20, 4, 5}, areas[CONS32_GFX_DAMAGE_LIMIT];
    uint32_t rgb = 0, prior = 0, count = 0, generation = 0, frame = 0;

    OK(gfx_palette_get(92, &prior));
    OK(gfx_palette_set(92, 0x012345u));
    OK(gfx_palette_get(92, &rgb));
    CHECK(rgb == 0x012345u);
    OK(gfx_palette_set(92, prior));
    OK(gfx_scene_palette_get(7, &prior));
    OK(gfx_scene_palette_set(7, 0x0A0B0Cu));
    OK(gfx_scene_palette_get(7, &rgb));
    CHECK(rgb == 0x0A0B0Cu);
    OK(gfx_scene_palette_set(7, prior));

    OK(gfx_scene_compose(&placed));
    OK(gfx_region_set(1, &region));
    OK(gfx_region_set(1, &off));
    OK(gfx_glyphs(&glyphs));
    CHECK(gfx_reveal() == CONS32_DEVICE_INVALID);
    OK(gfx_damage_add(&mark));
    OK(gfx_damage_read(areas, CONS32_GFX_DAMAGE_LIMIT, &count, &generation));
    OK(gfx_damage_ack(generation));

    OK(gfx_copper_begin(CONS32_GFX_COPPER_DISPLAY));
    OK(gfx_copper_move(100, CONS32_COPPER_RASTER_RGB(3), 0x102030u));
    OK(gfx_copper_commit(&frame));
    OK(gfx_copper_disable(CONS32_GFX_COPPER_DISPLAY, &frame));
    return 0;
}

/* More shared code: the glyph font and map, and a prepared display bank, which the sequencer
 * copies into the display stage that peripherals v14 keeps (ruling L7). */
static int32_t prepared_calls(void)
{
    static const uint8_t glyph[16] = {0x81, 0x42, 0x24, 0x18};
    static Cons32GfxDisplayBank bank;
    Cons32GfxPreparedStatus status = {0, 0, 0, 0, 0};
    uint32_t cells[4] = {0x101u, 0x102u, 0x103u, 0x104u};
    uint32_t job = 0;

    OK(gfx_glyph_load(200, glyph, 16));
    OK(gfx_glyph_rows(10, 60, cells, 4, 4, 1));
    OK(gfx_glyph_move(10, 61, 10, 60, 4, 1));
    CHECK(CONS32_GLYPH_MAP[61u * 128u + 13u] == 0x104u);

    OK(gfx_display_capture(&bank));
    bank.palette[7] = 0x0D0E0Fu;
    OK(gfx_display_prepare(&bank, *CONS32_VIDEO_FRAME + 6u, &job));
    OK(gfx_prepared_status(job, &status));
    CHECK(status.state == CONS32_GFX_PREPARED_STAGED);
    OK(gfx_prepared_start(job));
    OK(gfx_prepared_wait(job, 2000, &status));
    CHECK(status.state == CONS32_GFX_PREPARED_DONE && status.published == 1u);
    OK(gfx_prepared_close(job));
    CHECK(gfx_prepared_close(job) == CONS32_DEVICE_INVALID);
    CHECK(CONS32_SCENE_PALETTE[7] == 0x0D0E0Fu);
    return 0;
}

int32_t session_calls(void)
{
    OK(gfx_open(CONS32_GFX_BUFFERED_1024, 0));
    static int32_t (*const groups[])(void) = {unported_calls, raster_calls, scene_calls,
                                              shared_calls, prepared_calls};
    int32_t result = 0;

    for (uint32_t i = 0; result == 0 && i < sizeof(groups) / sizeof(groups[0]); i++) {
        result = groups[i]();
    }
    if (result != 0) {
        return result;
    }
    OK(gfx_close());
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
