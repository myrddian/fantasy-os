/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "../../hardware/devices/gfx2_internal.h"
#include "gfx2_test.h"

/* Slot 0 of a set: raster pages 00000000 and 000C0000, scene pages 00180000 and 001CB000. */
static void put_frame(uint8_t *set, uint32_t flags)
{
    static const uint32_t pages[4] = {0x00000000, 0x000C0000, 0x00180000, 0x001CB000};
    for (uint32_t word = 0; word < 4; word++) {
        gfx2_le_put(set + CONS32_V2_LIST_BYTES + 4 * word, pages[word]);
    }
    gfx2_le_put(set + CONS32_V2_LIST_BYTES + 4 * 5, flags);
}

static void mask_frame_pages(void)
{
    uint8_t *state = gfx2_machine();
    uint8_t *set = gfx2_set(state, GFX2_PENDING);
    Gfx2Extent extents[GFX2_EXTENT_MAX];
    static const uint32_t first[4] = {0x00000000, 0x000C0000, 0x00180000, 0x001CB000};
    static const uint32_t bytes[4] = {786432, 786432, 307200, 307200};

    put_frame(set, 3);
    assert(gfx2_set_extents(state, set, extents) == 4);
    for (uint32_t index = 0; index < 4; index++) {
        assert(extents[index].first == first[index]);
        assert(extents[index].bytes == bytes[index]);
    }
    put_frame(set, 1);
    assert(gfx2_set_extents(state, set, extents) == 2);
    assert(extents[1].first == 0x000C0000 && extents[1].bytes == 786432);
    put_frame(set, 0);
    assert(gfx2_set_extents(state, set, extents) == 0);
    free(state);
}

static void mask_page_granularity(void)
{
    uint8_t *state = gfx2_machine();
    uint8_t *set = gfx2_set(state, GFX2_PENDING);
    put_frame(set, 3);
    assert(gfx2_set_touches(state, set, 0x000BFFFC, 4));
    assert(gfx2_set_touches(state, set, 0x0017FFFC, 8));
    assert(gfx2_set_touches(state, set, 0x0021F000, 4));
    assert(!gfx2_set_touches(state, set, 0x00220000, 4));
    assert(!gfx2_set_touches(state, set, 0x00FF0000, 65536));
    assert(!gfx2_set_touches(state, set, 0x00000000, 0));
    free(state);
}

static void mask_live_states(void)
{
    uint8_t *state = gfx2_machine();
    put_frame(gfx2_set(state, GFX2_PENDING), 3);
    put_frame(gfx2_set(state, GFX2_ACTIVE), 3);
    assert(!gfx2_live_touches(state, 0, 4));

    gfx2_word_write(state, GFX2_COMMIT_STATE, GFX2_COMMIT_PENDING);
    assert(gfx2_live_touches(state, 0, 4));
    gfx2_word_write(state, GFX2_COMMIT_STATE, GFX2_COMMIT_VALIDATING);
    assert(!gfx2_live_touches(state, 0, 4));
    gfx2_word_write(state, GFX2_COMMIT_STATE, GFX2_COMMIT_NONE);

    gfx2_word_write(state, GFX2_CONTROL, 0);
    assert(gfx2_live_touches(state, 0, 4));
    gfx2_word_write(state, GFX2_CONTROL, GFX2_CONTROL_STOP);
    assert(!gfx2_live_touches(state, 0, 4));
    gfx2_word_write(state, GFX2_FRAME_STATE, GFX2_FRAME_RUNNING);
    assert(gfx2_live_touches(state, 0, 4));
    free(state);
}

void test_gfx2_mask(void)
{
    mask_frame_pages();
    mask_page_granularity();
    mask_live_states();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
