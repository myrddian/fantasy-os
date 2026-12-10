/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_test.h"

#include "../../hardware/devices/gfx2_internal.h"
#include "../../hardware/devices/tick_window.h"

#include <string.h>

/* The quiet-edge skip of a V2 machine: a skip never crosses a drain edge, the end of a copy
 * window or a completion edge, and a skip followed by a tick equals the ticks it replaces. */
#define ZERO_COST UINT32_C(4161)
#define WINDOW UINT32_C(0xf0270000)

static uint32_t word(uint8_t *state, uint32_t index)
{
    return gfx2_le(gfx2_gfx_word(state, index));
}

static void push(uint8_t *state, uint32_t value)
{
    assert(cons32_video_bus(state, CONS32_BUS_WRITE, WINDOW, value, 15, 1) == CONS32_BUS_READY);
}

static void open_upload(uint8_t *state, uint32_t length)
{
    assert(gfx2_write(state, GFX2_PAGE + 0x340, 0) == CONS32_BUS_READY);
    assert(gfx2_write(state, GFX2_PAGE + 0x344, length) == CONS32_BUS_READY);
    assert(gfx2_write(state, GFX2_PAGE + 0x348, 1) == CONS32_BUS_READY);
}

/* A frame RUNNING, then an upload open with a word draining and a copy window open. */
static uint8_t *busy_machine(void)
{
    uint8_t *state = gfx2_machine();
    assert(gfx2_write(state, GFX2_PAGE + 0x304, 0) == CONS32_BUS_READY);
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
    gfx2_ticks(state, 100);
    assert(gfx2_frame_state(state) == 1);
    open_upload(state, 4096);
    assert(gfx2_write(state, GFX2_PAGE + 0x30c, 1) == CONS32_BUS_READY);
    push(state, 0x11223344);
    cons32_devices_tick(state);
    assert(word(state, 16) == 5120 && word(state, 41) == 2);
    return state;
}

static void bounds(void)
{
    uint8_t *state = gfx2_machine();
    uint8_t *v1 = calloc(CONS32_DEVICE_BYTES, 1);
    assert(v1 != NULL);
    cons32_devices_reset(v1, CONS32_RAM_BYTES);
    assert(device_quiet_edges(state) == device_quiet_edges(v1));
    assert(gfx2_next_event(state) == 0);
    free(v1);

    /* The tick after a push is the drain edge's predecessor: at most 1 quiet edge. */
    open_upload(state, 64);
    push(state, 1);
    cons32_devices_tick(state);
    assert(word(state, 41) == 2 && device_quiet_edges(state) <= 1);
    gfx2_free(state);

    state = gfx2_machine();
    assert(gfx2_write(state, GFX2_PAGE + 0x30c, 1) == CONS32_BUS_READY);
    cons32_devices_tick(state);
    assert(word(state, 16) == 5120 && device_quiet_edges(state) <= 5119);
    assert(gfx2_write(state, GFX2_PAGE + 0x30c, 0) != CONS32_BUS_READY || 1);
    assert(gfx2_next_event(state) == 5120);
    gfx2_free(state);

    state = gfx2_machine();
    assert(gfx2_write(state, GFX2_PAGE + 0x304, 0) == CONS32_BUS_READY);
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
    assert(gfx2_frame_state(state) == 1);
    uint32_t remaining = word(state, GFX2_FRAME_REMAINING);
    assert(remaining == ZERO_COST && gfx2_next_event(state) == remaining);
    assert(device_quiet_edges(state) <= remaining - 1);
    gfx2_free(state);
}

static void advance_equals_ticks(void)
{
    uint8_t *state = busy_machine();
    uint8_t *ticked = gfx2_machine();
    uint32_t rounds = 0;
    while (word(state, 16) != 0 || word(state, 41) != 0) {
        assert(++rounds < 100);
        memcpy(ticked, state, GFX2_MIN_BYTES);
        uint32_t quiet = device_quiet_edges(state);
        device_advance_quiet(state, quiet);
        cons32_devices_tick(state);
        for (uint32_t i = 0; i < quiet + 1; i++) {
            cons32_devices_tick(ticked);
        }
        assert(memcmp(state, ticked, GFX2_MIN_BYTES) == 0);
        assert(cons32_devices_valid(state) == 1);
    }
    assert(gfx2_frame_state(state) == 2);
    free(ticked);
    gfx2_free(state);
}

void test_gfx2_quiet(void)
{
    bounds();
    advance_equals_ticks();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
