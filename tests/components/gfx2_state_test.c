/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_test.h"

#include <string.h>

#define ZERO_COST UINT32_C(4161)

static uint8_t *set_bytes(uint8_t *state, uint32_t role)
{
    return state + CONS32_V2_BANK_SETS_OFFSET + CONS32_V2_SET_BYTES * role;
}

static bool valid_with(uint8_t *state, uint32_t word, uint32_t value)
{
    uint8_t *field = gfx2_gfx_word(state, word);
    uint32_t saved = gfx2_le(field);
    gfx2_le_put(field, value);
    bool valid = cons32_devices_valid(state) == 1;
    gfx2_le_put(field, saved);
    return valid;
}

/* The machine is valid between a COMMIT's bus transaction and the tick of its edge. */
static void commit_edge_valid(void)
{
    uint8_t *state = gfx2_machine();
    assert(gfx2_write(state, GFX2_PAGE + 0x30c, 1) == CONS32_BUS_READY);
    assert(gfx2_le(gfx2_gfx_word(state, 16)) <= GFX2_COPY_EDGES);
    assert(cons32_devices_valid(state) == 1);
    cons32_devices_tick(state);
    assert(gfx2_le(gfx2_gfx_word(state, 16)) == GFX2_COPY_EDGES);
    assert(cons32_devices_valid(state) == 1);

    /* A distance or a release mark without a VALIDATING commit is invalid. */
    gfx2_ticks(state, GFX2_COPY_EDGES);
    assert(gfx2_commit_state(state) == 2 && cons32_devices_valid(state) == 1);
    assert(!valid_with(state, 16, 5));
    assert(!valid_with(state, 17, 1));
    assert(!valid_with(state, 8, ZERO_COST + 1));
    assert(!valid_with(state, 7, 1));
    gfx2_free(state);
}

static void invalid_sets(void)
{
    /* An active set that does not validate makes the machine invalid and is never started. */
    uint8_t *state = gfx2_machine();
    gfx2_le_put(set_bytes(state, 2), 0xff000000);
    assert(cons32_devices_valid(state) == 0);
    assert(gfx2_write(state, GFX2_PAGE + 0x304, 0) == CONS32_BUS_READY);
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
    assert(gfx2_frame_state(state) == 0 && gfx2_reg(state, 0x320) == 0);
    assert(gfx2_reg(state, 0x328) == 0 && gfx2_reg(state, 0x32c) == 0);
    assert((gfx2_read(state, GFX2_IRQ_PENDING) & (UINT32_C(1) << 9)) == 0);
    free(state);

    /* So is a PENDING set that does not validate: it is neither activated nor started. */
    state = gfx2_machine();
    gfx2_le_put(gfx2_gfx_word(state, 2), 2);
    gfx2_le_put(gfx2_gfx_word(state, 8), ZERO_COST);
    assert(cons32_devices_valid(state) == 1);
    gfx2_le_put(set_bytes(state, 1), 0x04000000);
    assert(cons32_devices_valid(state) == 0);
    assert(gfx2_write(state, GFX2_PAGE + 0x304, 0) == CONS32_BUS_READY);
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
    assert(gfx2_frame_state(state) == 0 && gfx2_commit_state(state) == 2);
    assert(gfx2_le(set_bytes(state, 2)) == 0 && gfx2_reg(state, 0x31c) == 0);
    free(state);
}

static void frame_counts(void)
{
    uint8_t *state = gfx2_machine();
    assert(gfx2_write(state, GFX2_PAGE + 0x304, 2) == CONS32_BUS_READY);
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
    assert(gfx2_frame_state(state) == 1 && cons32_devices_valid(state) == 1);
    assert(!valid_with(state, 13, 0));
    assert(!valid_with(state, 13, ZERO_COST + 1));
    assert(valid_with(state, 13, ZERO_COST));
    assert(!valid_with(state, 12, ZERO_COST + 1));
    assert(!valid_with(state, 10, 2));

    /* A RUNNING frame with no edges left never wraps FRAME_REMAINING. */
    gfx2_le_put(gfx2_gfx_word(state, 13), 0);
    cons32_devices_tick(state);
    assert(gfx2_frame_state(state) == 2 && gfx2_reg(state, 0x32c) == 0);
    assert(cons32_devices_valid(state) == 1);
    assert(!valid_with(state, 13, 1));
    gfx2_free(state);
}

static void latched_bindings(void)
{
    uint8_t *state = gfx2_machine();
    uint32_t capacity = 3 * 1024 * 768;
    uint8_t *rgb = malloc(capacity);
    assert(rgb != NULL);
    uint32_t width = 0;
    uint32_t height = 0;
    assert(!valid_with(state, 24, 0x01e00281));
    assert(!valid_with(state, 24, 0x01ff03ff));
    assert(!valid_with(state, 24, 0));
    assert(!valid_with(state, 22, 2));
    assert(!valid_with(state, 23, GFX2_MIN_VRAM - 307196));

    /* A bad latched scene size shows no scene, and the composition stays inside VRAM. */
    uint8_t *vram = gfx2_vram(state);
    gfx2_le_put(gfx2_video_word(state, 18), 1);
    gfx2_le_put(gfx2_gfx_word(state, 22), GFX2_MIN_VRAM - 307200);
    memset(vram + GFX2_MIN_VRAM - 307200, 0xe0, 307200);
    assert(cons32_video_compose(state, rgb, capacity, &width, &height) == 1);
    assert(rgb[0] == 255 && rgb[1] == 0 && rgb[2] == 0);
    gfx2_le_put(gfx2_gfx_word(state, 24), 0x01ff03ff);
    assert(cons32_devices_valid(state) == 0);
    assert(cons32_video_compose(state, rgb, capacity, &width, &height) == 1);
    for (uint32_t i = 0; i < 3 * 640 * 480; i++) {
        assert(rgb[i] == 0);
    }
    free(rgb);
    free(state);
}

void test_gfx2_state(void)
{
    commit_edge_valid();
    invalid_sets();
    frame_counts();
    latched_bindings();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
