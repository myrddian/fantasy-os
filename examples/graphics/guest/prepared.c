/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_copper_blitter.h>
#include <cons32_gfx.h>
#include <kernel.h>

enum { ROOM_FIRST_TILE = 2048, ROOM_TILE_WORDS = 16384, PALETTE_ENTRY = 5 };

#define OLD_COLOR 0x2040c0u
#define NEW_COLOR 0xe07020u
#define OLD_ORIGIN CONS32_PACK_XY(16, 16)
#define NEW_ORIGIN CONS32_PACK_XY(32, 24)
#define GUARD_WORD 0x83a4175cu
#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)
#define OK(call) CHECK((call) == CONS32_DEVICE_OK)

static uint32_t room_tiles[ROOM_TILE_WORDS];

static uint32_t tile_word(uint32_t index)
{
    return (0x819e37b5u + index * 0x634a5u) ^ (index << 21);
}

static uint32_t plan_room(void)
{
    uint32_t checksum = 0x321675aau;
    for (uint32_t cell = 0; cell < 4096u; cell++) {
        uint32_t collision = ((cell >> 6) ^ (cell >> 3)) & 7u;
        checksum = (checksum << 3) ^ (checksum >> 3) ^ collision;
    }
    return checksum;
}

static int32_t upload_next_room(void)
{
    const uint32_t marker[8] = {GUARD_WORD};
    const volatile uint32_t *tiles = (const volatile uint32_t *)CONS32_TILE_RAM + ROOM_FIRST_TILE * 8u;
    uint32_t job, fence = GUARD_WORD;
    Cons32GfxPreparedStatus before, after;

    for (uint32_t i = 0; i < ROOM_TILE_WORDS; i++) {
        room_tiles[i] = tile_word(i);
    }
    OK(gfx_tile_upload(ROOM_FIRST_TILE, (const uint8_t *)marker, sizeof(marker)));
    OK(gfx_tile_upload(ROOM_FIRST_TILE + ROOM_TILE_WORDS / 8u, (const uint8_t *)marker,
                       sizeof(marker)));

    /* Stage the asset outside the work interval. The source buffer can then be reused. */
    OK(gfx_tile_upload_prepare(ROOM_FIRST_TILE, (const uint8_t *)room_tiles, sizeof(room_tiles), &job));
    room_tiles[0] = 0;
    OK(gfx_prepared_status(job, &before));
    CHECK(before.state == CONS32_GFX_PREPARED_STAGED && before.words == 0 && tiles[0] == GUARD_WORD);
    CHECK(gfx_prepared_wait(job, 0, &before) == CONS32_DEVICE_PENDING);
    CHECK(gfx_tile_upload_prepare(ROOM_FIRST_TILE, (const uint8_t *)marker, sizeof(marker), &fence) ==
          CONS32_DEVICE_BUSY && fence == GUARD_WORD);

    OK(gfx_scene_size(320, 240, 0));
    OK(gfx_scene_submit(&fence));
    CHECK(gfx_prepared_start(job) == CONS32_DEVICE_BUSY);
    OK(gfx_prepared_status(job, &before));
    CHECK(before.state == CONS32_GFX_PREPARED_STAGED && before.words == 0);
    OK(gfx_scene_wait(fence));

    OK(gfx_prepared_start(job));
    fence = GUARD_WORD;
    CHECK(gfx_scene_submit(&fence) == CONS32_DEVICE_BUSY && fence == GUARD_WORD);
    CHECK(gfx_tile_upload(ROOM_FIRST_TILE, (const uint8_t *)marker, sizeof(marker)) ==
          CONS32_DEVICE_BUSY);
    OK(gfx_prepared_status(job, &before));
    CHECK(plan_room() == 0x6f01edf7u);
    OK(gfx_prepared_status(job, &after));
    CHECK(after.words > before.words);

    uint32_t overlapped = after.words - before.words;
    OK(gfx_prepared_wait(job, 1000, &after));
    CHECK(after.state == CONS32_GFX_PREPARED_DONE && after.words == ROOM_TILE_WORDS && after.error == 0);
    OK(gfx_prepared_status(job, &after));
    CHECK(after.state == CONS32_GFX_PREPARED_DONE && after.words == ROOM_TILE_WORDS);
    OK(gfx_prepared_close(job));
    CHECK(gfx_prepared_status(job, &after) == CONS32_DEVICE_INVALID);
    for (uint32_t i = 0; i < ROOM_TILE_WORDS; i++) {
        CHECK(tiles[i] == tile_word(i));
    }
    CHECK(tiles[ROOM_TILE_WORDS] == GUARD_WORD);
    Print("Tile upload overlapped room planning (%u words)\n", overlapped);
    return 0;
}

static int32_t show_room(void)
{
    Cons32GfxComposition view = {1, 16, 16, {0, 0, 640, 480}, 0};
    Cons32GfxSprite marker = {
        40, 24, 4, 4, ROOM_FIRST_TILE, 1, 1, CONS32_GFX_SPRITE_ENABLE,
        1, 0, {0, 0, 0, 0}, {0, 0, 0, 0},
    };
    uint32_t scene_fence = 0;
    OK(gfx_fill(0, 0, 640, 480, 0));
    OK(gfx_scene_size(80, 48, PALETTE_ENTRY));
    OK(gfx_scene_palette_set(PALETTE_ENTRY, OLD_COLOR));
    OK(gfx_scene_sprite(0, &marker));
    OK(gfx_scene_compose(&view));
    OK(gfx_scene_submit(&scene_fence));
    OK(gfx_scene_wait(scene_fence));
    OK(gfx_present(0));
    return 0;
}

static int32_t publish_room_view(void)
{
    Cons32GfxDisplayBank bank;
    Cons32GfxPreparedStatus status;
    uint32_t job, frame;

    /* Capture the rest of the working bank so the change preserves those settings. */
    OK(gfx_display_capture(&bank));
    CHECK(bank.palette[PALETTE_ENTRY] == OLD_COLOR && bank.present_origin == OLD_ORIGIN);
    bank.palette[PALETTE_ENTRY] = NEW_COLOR;
    bank.present_origin = NEW_ORIGIN;
    uint32_t target = *CONS32_VIDEO_FRAME + 6u;
    OK(gfx_display_prepare(&bank, target, &job));
    bank.palette[PALETTE_ENTRY] = 0;
    bank.present_origin = 0;
    CHECK(CONS32_SCENE_PALETTE[PALETTE_ENTRY] == OLD_COLOR && *CONS32_PRESENT_ORIGIN == OLD_ORIGIN);

    OK(gfx_prepared_start(job));
    CHECK(gfx_scene_palette_set(PALETTE_ENTRY, 0) == CONS32_DEVICE_BUSY);
    do {
        OK(gfx_wait_frame(&frame));
        CHECK((int32_t)(target - frame) > 0);
        CHECK(CONS32_SCENE_PALETTE[PALETTE_ENTRY] == OLD_COLOR && *CONS32_PRESENT_ORIGIN == OLD_ORIGIN);
        OK(gfx_prepared_status(job, &status));
    } while (frame != target - 1u);
    CHECK(status.state == CONS32_GFX_PREPARED_ARMED && status.published == 0);

    OK(gfx_wait_frame(&frame));
    CHECK(frame == target);
    CHECK(CONS32_SCENE_PALETTE[PALETTE_ENTRY] == NEW_COLOR && *CONS32_PRESENT_ORIGIN == NEW_ORIGIN);
    OK(gfx_prepared_wait(job, 1000, &status));
    CHECK(status.state == CONS32_GFX_PREPARED_DONE && status.error == 0 && status.published != 0);
    OK(gfx_prepared_status(job, &status));
    CHECK(status.state == CONS32_GFX_PREPARED_DONE && status.words == 328u && status.published != 0);
    OK(gfx_prepared_close(job));
    Print("Palette and scene position published on frame %u\n", frame);
    return 0;
}

static int32_t cancel_room_change(void)
{
    Cons32GfxDisplayBank bank;
    Cons32GfxPreparedStatus status;
    uint32_t job, frame;

    OK(gfx_display_capture(&bank));
    bank.palette[PALETTE_ENTRY] = OLD_COLOR;
    uint32_t target = *CONS32_VIDEO_FRAME + 6u;
    OK(gfx_display_prepare(&bank, target, &job));
    OK(gfx_prepared_start(job));
    do {
        OK(gfx_wait_frame(&frame));
        CHECK((int32_t)(target - frame) > 0);
        OK(gfx_prepared_status(job, &status));
        CHECK(status.state < CONS32_GFX_PREPARED_DONE && status.published == 0);
    } while (status.state != CONS32_GFX_PREPARED_ARMED);
    OK(gfx_prepared_close(job));
    CHECK(gfx_prepared_start(job) == CONS32_DEVICE_INVALID);
    do {
        OK(gfx_wait_frame(&frame));
    } while ((int32_t)(target - frame) > 0);
    CHECK(CONS32_SCENE_PALETTE[PALETTE_ENTRY] == NEW_COLOR);
    Print("Armed publication cancelled before its target\n");
    return 0;
}

static int32_t reject_late_change(void)
{
    Cons32GfxDisplayBank bank;
    Cons32GfxPreparedStatus status;
    uint32_t job, frame;

    OK(gfx_display_capture(&bank));
    bank.palette[PALETTE_ENTRY] = OLD_COLOR;
    OK(gfx_wait_frame(&frame));
    uint32_t target = frame + 1u;
    OK(gfx_display_prepare(&bank, target, &job));
    OK(gfx_wait_frame(&frame));
    CHECK(frame == target && gfx_prepared_start(job) == CONS32_DEVICE_REFUSED);
    OK(gfx_prepared_status(job, &status));
    CHECK(status.state == CONS32_GFX_PREPARED_STAGED && status.words == 0);
    OK(gfx_prepared_close(job));
    CHECK(CONS32_SCENE_PALETTE[PALETTE_ENTRY] == NEW_COLOR);
    return 0;
}

int32_t main(void)
{
    if (gfx_open(CONS32_GFX_BUFFERED_640, CONS32_GFX_TEXT_OVERLAY) != CONS32_DEVICE_OK) {
        Print("Could not open the prepared graphics example\n");
        return 1;
    }
    int32_t failure = upload_next_room();
    if (failure == 0) {
        failure = show_room();
    }
    if (failure == 0) {
        failure = publish_room_view();
    }
    if (failure == 0) {
        failure = cancel_room_change();
    }
    if (failure == 0) {
        failure = reject_late_change();
    }
    if (gfx_close() != CONS32_DEVICE_OK || failure != 0) {
        Print("Prepared graphics check failed at line %d\n", failure);
        return 1;
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
