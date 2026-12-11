/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_list_test.h"

#include "../../hardware/devices/internal.h"

#include <string.h>

/* The payload v11 restore rules (snapshot format v19, Restore, "A V2 file"). Each case starts from
 * a state the model reached and changes one thing. */
#define ZERO_COST UINT32_C(4161)
#define INVALID_COMMAND UINT32_C(0x41000000)

static uint8_t *set_bytes(uint8_t *state, uint32_t role)
{
    return state + CONS32_V2_BANK_SETS_OFFSET + CONS32_V2_SET_BYTES * role;
}

static uint32_t word(uint8_t *state, uint32_t index)
{
    return gfx2_le(gfx2_gfx_word(state, index));
}

/* cons32_devices_valid with one 32-bit field changed, then the field put back. */
static bool valid_with_field(uint8_t *state, uint8_t *field, uint32_t value)
{
    uint32_t saved = gfx2_le(field);
    gfx2_le_put(field, value);
    bool valid = cons32_devices_valid(state) == 1;
    gfx2_le_put(field, saved);
    return valid;
}

static bool valid_with(uint8_t *state, uint32_t index, uint32_t value)
{
    return valid_with_field(state, gfx2_gfx_word(state, index), value);
}

/* The state a snapshot can hold: valid, and between two edges. */
static bool restorable(const uint8_t *state)
{
    return cons32_devices_valid(state) == 1 && devices_between_edges_valid(state);
}

static uint8_t *window_machine(void)
{
    uint8_t *state = gfx2_machine();
    assert(gfx2_write(state, GFX2_PAGE + 0x30c, 1) == CONS32_BUS_READY);
    gfx2_ticks(state, 100);
    assert(gfx2_commit_state(state) == 1 && word(state, 16) == GFX2_COPY_EDGES - 99);
    return state;
}

static uint8_t *pending_machine(void)
{
    uint8_t *state = gfx2_machine();
    assert(gfx2_commit(state) == 0 && gfx2_commit_state(state) == 2);
    return state;
}

static uint8_t *refused_machine(void)
{
    uint8_t *state = gfx2_machine();
    gfx2_put_list(state, 0, INVALID_COMMAND);
    assert(gfx2_commit(state) == 1 && gfx2_commit_state(state) == 3);
    return state;
}

static uint8_t *running_machine(void)
{
    uint8_t *state = gfx2_machine();
    gfx2_run_frame(state);
    assert(gfx2_frame_state(state) == 1 && word(state, 12) == ZERO_COST);
    return state;
}

/* A frame with valid, flipped raster pages, published at the vertical blank after it completes. */
static uint8_t *flipped_machine(void)
{
    uint8_t *state = gfx2_machine();
    const uint32_t frame[6] = {0x200000, 0x300000, 0x400000, 0x500000, 0x00100010, 0x11};
    for (uint32_t index = 0; index < 6; index++) {
        gfx2_put_slot(state, 0, index, frame[index]);
    }
    assert(gfx2_commit(state) == 0);
    gfx2_run_frame(state);
    gfx2_ticks(state, ZERO_COST);
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
    assert(gfx2_frame_state(state) == 0 && word(state, 4) == 1 && word(state, 11) == 1);
    return state;
}

static void valid_reached_states(void)
{
    uint8_t *states[] = {gfx2_machine(),     window_machine(),  pending_machine(),
                         refused_machine(),  running_machine(), running_machine(),
                         flipped_machine()};
    gfx2_ticks(states[5], ZERO_COST);
    assert(gfx2_frame_state(states[5]) == 2);
    for (uint32_t i = 0; i < sizeof states / sizeof states[0]; i++) {
        assert(restorable(states[i]));
        free(states[i]);
    }
}

static void valid_frame(void)
{
    uint8_t *state = running_machine();
    assert(!valid_with(state, 0, 4));
    assert(!valid_with(state, 1, 3));
    assert(!valid_with(state, 13, 0));
    assert(!valid_with(state, 13, ZERO_COST + 1));
    assert(!valid_with(state, 11, word(state, 10)));
    assert(!valid_with(state, 11, word(state, 10) - 2));
    assert(!valid_with(state, 4, 2));
    assert(!valid_with(state, 5, 2));
    assert(!valid_with(state, 3, 2));

    /* FRAME_STARTED − FRAME_PUBLISHED is taken modulo 2^32. */
    gfx2_le_put(gfx2_gfx_word(state, 10), 0);
    gfx2_le_put(gfx2_gfx_word(state, 11), 0xffffffff);
    assert(restorable(state));
    free(state);

    state = gfx2_machine();
    assert(!valid_with(state, 13, 1));
    gfx2_le_put(gfx2_gfx_word(state, 10), 1);
    assert(cons32_devices_valid(state) == 0);
    free(state);
}

static void valid_sets(void)
{
    uint8_t *state = gfx2_machine();
    assert(!valid_with_field(state, set_bytes(state, 2), INVALID_COMMAND));
    assert(!valid_with(state, 12, 5));
    assert(valid_with(state, 12, 0));
    assert(valid_with(state, 12, ZERO_COST));

    /* The working set is free: a set that would not validate is refused only when committed. */
    memset(set_bytes(state, 0), 0xff, CONS32_V2_SET_BYTES);
    assert(restorable(state));
    free(state);

    state = running_machine();
    assert(!valid_with(state, 12, ZERO_COST + 1));
    free(state);
}

static void valid_commit(void)
{
    /* Distance 0 exists only inside a COMMIT's edge, so only a restore refuses it. */
    uint8_t *state = window_machine();
    gfx2_le_put(gfx2_gfx_word(state, 16), 0);
    assert(cons32_devices_valid(state) == 1 && !restorable(state));
    assert(!valid_with(state, 16, GFX2_COPY_EDGES + 1));
    free(state);

    state = gfx2_machine();
    assert(!valid_with(state, 16, 1));
    assert(!valid_with(state, 17, 1));
    assert(!valid_with_field(state, set_bytes(state, 1) + 4 * 1000, 1));
    free(state);

    state = pending_machine();
    assert(!valid_with(state, 17, 1));
    assert(!valid_with_field(state, set_bytes(state, 1), INVALID_COMMAND));
    assert(!valid_with(state, 7, 1));
    assert(!valid_with(state, 8, ZERO_COST + 1));
    assert(!valid_with(state, 8, ZERO_COST - 1));
    free(state);

    state = refused_machine();
    assert(!valid_with(state, 17, 1));
    assert(!valid_with(state, 7, 0));
    assert(!valid_with(state, 7, 10));
    assert(!valid_with_field(state, set_bytes(state, 1) + CONS32_V2_SET_BYTES - 4, 0x100));
    free(state);
}

static bool valid_with_register(uint8_t *state, uint32_t index, uint32_t value)
{
    uint32_t saved = reg_read(state, index);
    reg_write(state, index, value);
    bool valid = cons32_devices_valid(state) == 1;
    reg_write(state, index, saved);
    return valid;
}

static void valid_retired_zero(void)
{
    uint8_t *state = gfx2_machine();
    state[307199] = 1;
    assert(cons32_devices_valid(state) == 0);
    state[307199] = 0;
    const uint32_t video[] = {1, 24, 27, 41};
    for (uint32_t i = 0; i < 4; i++) {
        assert(!valid_with_field(state, gfx2_video_word(state, video[i]), 1));
    }
    const uint32_t extension[] = {0, 5, 12};
    for (uint32_t i = 0; i < 3; i++) {
        assert(!valid_with_field(state, gfx2_extension_word(state, extension[i]), 1));
    }
    assert(!valid_with_field(state, state + CONS32_V2_SEQ_DEVICE_OFFSET + 4 * 264, 1));
    const uint32_t reserved[] = {19, 25, 42, 64};
    for (uint32_t i = 0; i < 4; i++) {
        assert(!valid_with(state, reserved[i], 1));
    }
    assert(!valid_with_register(state, IRQ_PENDING, UINT32_C(1) << 7));
    assert(!valid_with_register(state, IRQ_ENABLE, UINT32_C(1) << 11));
    assert(!valid_with_register(state, IRQ_PENDING, UINT32_C(1) << 11));
    assert(valid_with_register(state, IRQ_ENABLE, UINT32_C(1) << 9));
    assert(valid_with_register(state, IRQ_ENABLE, UINT32_C(1) << 10));
    assert(valid_with_register(state, IRQ_PENDING, UINT32_C(1) << 10));
    assert(restorable(state));
    free(state);

    /* A V1 machine never holds bit 9 or 10 in ENABLE or bit 10 in PENDING. */
    uint8_t *v1 = calloc(CONS32_DEVICE_BYTES, 1);
    assert(v1 != NULL);
    cons32_devices_reset(v1, CONS32_RAM_BYTES);
    assert(cons32_devices_valid(v1) == 1);
    assert(!valid_with_register(v1, IRQ_PENDING, UINT32_C(1) << 10));
    assert(!valid_with_register(v1, IRQ_ENABLE, UINT32_C(1) << 10));
    free(v1);
}

/* The kept display-side values follow the V1 payload's rules. Every region word is valid state
 * (format v15), so a region word is never refused. */
static void valid_kept_values(void)
{
    uint8_t *state = gfx2_machine();
    assert(!valid_with_field(state, gfx2_video_word(state, 13), 4));
    assert(!valid_with_field(state, gfx2_video_word(state, 35), 8));
    assert(!valid_with_field(state, gfx2_extension_word(state, 1), 4));
    assert(valid_with_field(state, state + CONS32_V2_REGION_OFFSET + 4 * 5, 0xffffffff));
    free(state);
}

void test_gfx2_valid(void)
{
    valid_reached_states();
    valid_frame();
    valid_sets();
    valid_commit();
    valid_retired_zero();
    valid_kept_values();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
