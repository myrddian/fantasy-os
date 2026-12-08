/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_test.h"

#include "../../hardware/devices/video_internal.h"

#include <assert.h>
#include <stdlib.h>

static void video_valid_rejects_render_state(uint8_t *state)
{
    static const struct {
        enum video_word word;
        uint32_t value;
    } invalid[] = {
        {VIDEO_STATE, 3},
        {VIDEO_STATE, VIDEO_BUSY},
        {VIDEO_REMAINING, 5},
        {VIDEO_RENDER_EDGES, 200000},
        {VIDEO_RENDER_EDGES, 100},
        {VIDEO_ACCUMULATOR, 16000000},
        {VIDEO_FRONT, 2},
        {VIDEO_SPRITE_RESULT, 100 | (29 << 16)},
        {VIDEO_SPRITE_SAMPLES, 393217},
        {VIDEO_BACK_SIZE, 0},
        {VIDEO_DISPLAY_KEY, 256},
        {VIDEO_BG0_CONTROL, 1 << 12},
        {VIDEO_BLIT_MODE, 4}, /* A reserved BLIT_MODE bit. */
        {VIDEO_BLIT_MODE, 1 << 17},
        {(enum video_word)60, 1}, /* The first reserved word after the queue words. */
        {VIDEO_DROPPED, 2},
    };

    assert(cons32_devices_valid(state) == 1);
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
        enum video_word word = invalid[i].word;
        uint32_t previous = video_read(state, word);
        video_write(state, word, invalid[i].value);
        assert(cons32_devices_valid(state) == 0);
        video_write(state, word, previous);
    }

    video_write(state, VIDEO_RENDER_EDGES, 512);
    video_write(state, VIDEO_STATE, VIDEO_BUSY);
    video_write(state, VIDEO_REMAINING, 512);
    assert(cons32_devices_valid(state) == 1);
    video_write(state, VIDEO_REMAINING, 513);
    assert(cons32_devices_valid(state) == 0);
    video_write(state, VIDEO_STATE, VIDEO_READY);
    assert(cons32_devices_valid(state) == 0);
    video_write(state, VIDEO_REMAINING, 0);
    assert(cons32_devices_valid(state) == 1);
}

static void video_valid_accepts_any_vram(uint8_t *state)
{
    uint32_t random = 0x62d07fb1;
    for (uint32_t i = CONS32_HIRES_OFFSET; i < CONS32_DEVICE_BYTES; i++) {
        if (i >= CONS32_VIDEO_EXTENSION_OFFSET && i < CONS32_COPPER_PALETTE_OFFSET) {
            continue;
        }
        random = random * UINT32_C(1664525) + UINT32_C(1013904223);
        state[i] = (uint8_t)(random >> 24);
    }
    assert(cons32_devices_valid(state) == 1);
}

typedef struct {
    enum video_extension_word word;
    uint32_t value;
} BadExtensionWord;

static void reject_extension_words(uint8_t *state, const BadExtensionWord *changes, size_t count)
{
    assert(cons32_devices_valid(state) == 1);
    for (size_t i = 0; i < count; i++) {
        enum video_extension_word word = changes[i].word;
        uint32_t previous = video_extension_read(state, word);
        video_extension_write(state, word, changes[i].value);
        assert(cons32_devices_valid(state) == 0);
        video_extension_write(state, word, previous);
    }
}

static void video_valid_checks_idle_extension(uint8_t *state)
{
    static const BadExtensionWord invalid[] = {
        {VIDEO_SCENE_COPPER_SELECT, 4},
        {VIDEO_DISPLAY_COPPER_SELECT, 4},
        {VIDEO_SCENE_COPPER_ERROR, 0x10000},
        {VIDEO_DISPLAY_COPPER_ERROR, 0x04000100},
        {VIDEO_SCENE_COPPER_EFFECTIVE, 2},
        {VIDEO_DISPLAY_COPPER_EFFECTIVE, 2},
        {VIDEO_BUFFER_REQUESTED, 4},
        {VIDEO_BUFFER_ACTIVE, 4},
        {VIDEO_BUFFER_FRONT, 4},
        {VIDEO_BUFFER_PENDING, 2},
        {VIDEO_BLIT_COLOR, 0x100},
        {VIDEO_BLIT_RESULT, 7},
        {VIDEO_BLIT_EDGES, 33},
        {VIDEO_BLIT_EDGES, 2365521}, /* The longest operation plus a descriptor read, plus 1. */
        {VIDEO_BLIT_REMAINING, 1},
        {VIDEO_BLIT_ACTIVE_SRC, 1},
        {VIDEO_EXTENSION_RESERVED, 1},
    };
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    // The low raster can have a pending flip while a disable is waiting for vertical blank.
    video_extension_write(state, VIDEO_BUFFER_ACTIVE, 1);
    video_extension_write(state, VIDEO_BUFFER_PENDING, 1);
    video_extension_write(state, VIDEO_BUFFER_FRONT, 3);
    // Working registers need not contain an admissible command.
    video_extension_write(state, VIDEO_BLIT_SRC, UINT32_MAX);
    video_extension_write(state, VIDEO_BLIT_SIZE, UINT32_MAX);
    reject_extension_words(state, invalid, sizeof(invalid) / sizeof(invalid[0]));
}

static void video_valid_checks_effective_lists(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    video_extension_write(state, VIDEO_SCENE_COPPER_EFFECTIVE, 1);
    video_extension_write(state, VIDEO_DISPLAY_COPPER_EFFECTIVE, 3);
    uint8_t *banks = state + CONS32_COPPER_BANK_OFFSET;
    assert(cons32_devices_valid(state) == 1);
    banks[3 * CONS32_COPPER_BANK_BYTES + 4] = 1;
    assert(cons32_devices_valid(state) == 0);
    banks[3 * CONS32_COPPER_BANK_BYTES + 4] = 0;

    // A retired render may have an old effective selector for a bank the guest has edited.
    video_write(state, VIDEO_STATE, VIDEO_READY);
    banks[4] = 1;
    assert(cons32_devices_valid(state) == 1);
    video_write(state, VIDEO_STATE, VIDEO_BUSY);
    video_write(state, VIDEO_RENDER_EDGES, 513);
    video_write(state, VIDEO_REMAINING, 511);
    assert(cons32_devices_valid(state) == 0);
    banks[4] = 0;
    assert(cons32_devices_valid(state) == 1);
    video_extension_write(state, VIDEO_SCENE_COPPER_ERROR, 0x100);
    assert(cons32_devices_valid(state) == 0);
}

static void video_valid_checks_active_blitter(uint8_t *state)
{
    static const BadExtensionWord invalid[] = {
        {VIDEO_BUFFER_FRONT, 0},
        {VIDEO_BLIT_EDGES, 53},
        {VIDEO_BLIT_REMAINING, 53},
        {VIDEO_BLIT_REMAINING, 0},
        {VIDEO_BLIT_ACTIVE_SRC, VIDEO_SURFACE_TILE},
        {VIDEO_BLIT_ACTIVE_SRC_OFFSET, 1},
        {VIDEO_BLIT_ACTIVE_SRC_STRIDE, 1},
        {VIDEO_BLIT_ACTIVE_DST, VIDEO_SURFACE_640_DIRECT},
        {VIDEO_BLIT_ACTIVE_DST, UINT32_MAX},
        {VIDEO_BLIT_ACTIVE_DST_OFFSET, 639},
        {VIDEO_BLIT_ACTIVE_DST_OFFSET, CONS32_FRAME_BYTES - 2},
        {VIDEO_BLIT_ACTIVE_DST_STRIDE, 2},
        {VIDEO_BLIT_ACTIVE_SIZE, 0x20000},
        {VIDEO_BLIT_ACTIVE_SIZE, 0x20401},
        {VIDEO_BLIT_ACTIVE_COMMAND, 0xaa00},
        {VIDEO_BLIT_ACTIVE_COMMAND, 0xaa06},
    };
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    // The captured destination remains the draw page after the raster mode is disabled.
    video_extension_write(state, VIDEO_BUFFER_FRONT, 1);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_DST, VIDEO_SURFACE_640_PAGE0);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_DST_STRIDE, 640);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_SIZE, 0x20002);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_COMMAND, 0xaa02);
    video_extension_write(state, VIDEO_BLIT_EDGES, 52);
    video_extension_write(state, VIDEO_BLIT_REMAINING, 49);
    reject_extension_words(state, invalid, sizeof(invalid) / sizeof(invalid[0]));

    video_write(state, VIDEO_STATE, VIDEO_BUSY);
    video_write(state, VIDEO_RENDER_EDGES, 512);
    video_write(state, VIDEO_REMAINING, 512);
    assert(cons32_devices_valid(state) == 0);
}

/* A line from (0, 0) to (3, 0) on the 640 draw page: 4 pixels, 40 edges in replace mode. */
static void video_valid_checks_active_line(uint8_t *state)
{
    static const BadExtensionWord invalid[] = {
        {VIDEO_BLIT_ACTIVE_SRC, VIDEO_SURFACE_SCRATCH},
        {VIDEO_BLIT_ACTIVE_SRC_STRIDE, 4},          /* 5 pixels. */
        {VIDEO_BLIT_ACTIVE_SRC_STRIDE, 0xffff0003}, /* To (3, -1): 2 drawn and 2 undrawn, 38. */
        {VIDEO_BLIT_ACTIVE_DST, VIDEO_SURFACE_SCRATCH},
        {VIDEO_BLIT_ACTIVE_DST, VIDEO_SURFACE_640_PAGE1},
        {VIDEO_BLIT_ACTIVE_DST_OFFSET, 1},
        {VIDEO_BLIT_ACTIVE_DST_STRIDE, 1024},
        {VIDEO_BLIT_ACTIVE_SIZE, 0x1e0027f}, /* The extent of a page is the whole page. */
        {VIDEO_BLIT_ACTIVE_COMMAND, 0xaa15}, /* XOR costs 48. */
        {VIDEO_BLIT_ACTIVE_COMMAND, 0x10aa05},
    };
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    video_extension_write(state, VIDEO_BUFFER_FRONT, 1);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_DST, VIDEO_SURFACE_640_PAGE0);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_SRC_STRIDE, 3);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_DST_STRIDE, 640);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_SIZE, 0x1e00280);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_COMMAND, 0xaa05);
    video_extension_write(state, VIDEO_BLIT_EDGES, 40);
    video_extension_write(state, VIDEO_BLIT_REMAINING, 39);
    reject_extension_words(state, invalid, sizeof(invalid) / sizeof(invalid[0]));

    video_extension_write(state, VIDEO_BLIT_ACTIVE_COMMAND, 0xaa15);
    video_extension_write(state, VIDEO_BLIT_EDGES, 48);
    assert(cons32_devices_valid(state) == 1);

    /* A raw extent of 4 x 2 in scratch with stride 8; it must fit its region. */
    video_extension_write(state, VIDEO_BLIT_ACTIVE_DST, VIDEO_SURFACE_SCRATCH);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_DST_STRIDE, 8);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_SIZE, 0x20004);
    assert(cons32_devices_valid(state) == 1);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_DST_OFFSET, CONS32_BLIT_SCRATCH_BYTES - 8);
    assert(cons32_devices_valid(state) == 0);
}

static void video_valid_checks_blitter_overlap(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_SRC, VIDEO_SURFACE_SCRATCH);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_DST, VIDEO_SURFACE_SCRATCH);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_DST_STRIDE, 4);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_SIZE, 0x20002);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_COMMAND, 1);
    video_extension_write(state, VIDEO_BLIT_REMAINING, 55);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_SRC_STRIDE, 3);
    video_extension_write(state, VIDEO_BLIT_EDGES, 58);
    assert(cons32_devices_valid(state) == 0);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_SRC_STRIDE, 4);
    video_extension_write(state, VIDEO_BLIT_EDGES, 56);
    assert(cons32_devices_valid(state) == 1);
}

void test_video_valid(void)
{
    uint8_t *state = calloc(CONS32_DEVICE_BYTES, 1);
    assert(state != NULL);
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    video_valid_rejects_render_state(state);
    video_valid_accepts_any_vram(state);
    video_valid_checks_idle_extension(state);
    video_valid_checks_effective_lists(state);
    video_valid_checks_active_blitter(state);
    video_valid_checks_active_line(state);
    video_valid_checks_blitter_overlap(state);
    free(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
