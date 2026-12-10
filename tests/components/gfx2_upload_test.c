// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_list_test.h"

#include <string.h>

#define DEST 0x340
#define LENGTH 0x344
#define CONTROL 0x348
#define STATUS 0x34c
#define REMAINING 0x350
#define LEVEL 0x354
#define REFUSALS 0x334
#define ZERO_COST UINT32_C(4161)

static void set_range(uint8_t *state, uint32_t dest, uint32_t length)
{
    assert(gfx2_write(state, GFX2_PAGE + DEST, dest) == CONS32_BUS_READY);
    assert(gfx2_write(state, GFX2_PAGE + LENGTH, length) == CONS32_BUS_READY);
}

/* OPEN with a range; returns the result in STATUS bits 7:4. */
static uint32_t open_range(uint8_t *state, uint32_t dest, uint32_t length)
{
    set_range(state, dest, length);
    assert(gfx2_write(state, GFX2_PAGE + CONTROL, 1) == CONS32_BUS_READY);
    return (gfx2_reg(state, STATUS) >> 4) & 15;
}

static void abort_upload(uint8_t *state)
{
    assert(gfx2_write(state, GFX2_PAGE + CONTROL, 2) == CONS32_BUS_READY);
}

static void reset_registers(void)
{
    uint8_t *state = gfx2_machine();
    for (uint32_t offset = DEST; offset <= LEVEL; offset += 4) {
        if (offset != CONTROL) {
            assert(gfx2_read(state, GFX2_PAGE + offset) == CONS32_BUS_READY);
        }
    }
    set_range(state, 0xffffffff, 0xffffffff);
    assert(gfx2_reg(state, DEST) == 0xffffffff && gfx2_reg(state, LENGTH) == 0xffffffff);
    gfx2_free(state);
}

static void open_accept(void)
{
    uint8_t *state = gfx2_machine();
    assert(open_range(state, 0, 8) == 0);
    assert(gfx2_reg(state, STATUS) == 0x01 && gfx2_reg(state, REMAINING) == 8);
    assert(gfx2_reg(state, LEVEL) == 0 && gfx2_reg(state, REFUSALS) == 0);
    assert(gfx2_le(gfx2_gfx_word(state, 38)) == 0 && gfx2_le(gfx2_gfx_word(state, 39)) == 8);
    set_range(state, 0x1000, 4);
    assert(gfx2_le(gfx2_gfx_word(state, 38)) == 0 && gfx2_le(gfx2_gfx_word(state, 39)) == 8);
    assert(cons32_devices_valid(state) == 1);
    gfx2_free(state);
}

static void open_results(void)
{
    uint8_t *state = gfx2_machine();
    assert(open_range(state, 0, 8) == 0);
    uint8_t before[16 * 4];
    memcpy(before, gfx2_gfx_word(state, 36), sizeof before);
    assert(open_range(state, 0x100, 4) == 1);
    assert(gfx2_reg(state, STATUS) == 0x11 && gfx2_reg(state, REFUSALS) == 1);
    assert(memcmp(before, gfx2_gfx_word(state, 36), 4 * 4) == 0);
    gfx2_free(state);

    state = gfx2_machine();
    assert(open_range(state, 2, 8) == 3 && gfx2_reg(state, STATUS) == 0x30);
    assert(gfx2_reg(state, REFUSALS) == 1);
    assert(open_range(state, 8, 6) == 3 && gfx2_reg(state, REFUSALS) == 2);
    assert(open_range(state, 8, 0) == 3 && gfx2_reg(state, REFUSALS) == 3);
    assert(open_range(state, 0x00fffffc, 8) == 3 && gfx2_reg(state, REFUSALS) == 4);
    assert(open_range(state, 0xfffffffc, 8) == 3 && gfx2_reg(state, REFUSALS) == 5);
    assert(gfx2_reg(state, STATUS) == 0x30 && gfx2_reg(state, REMAINING) == 0);
    assert(open_range(state, 0x00fffffc, 4) == 0);
    assert(gfx2_reg(state, STATUS) == 0x01 && gfx2_reg(state, REFUSALS) == 5);
    gfx2_free(state);
}

static void open_validating(void)
{
    uint8_t *state = gfx2_machine();
    assert(gfx2_write(state, GFX2_PAGE + 0x30c, 1) == CONS32_BUS_READY);
    assert(open_range(state, 0, 4) == 2 && gfx2_reg(state, REFUSALS) == 1);
    gfx2_ticks(state, 1);
    assert(open_range(state, 0, 4) == 2);
    gfx2_ticks(state, GFX2_COPY_EDGES - 1);
    assert(gfx2_commit_state(state) == 1);
    assert(open_range(state, 0, 4) == 2 && gfx2_reg(state, REFUSALS) == 3);
    gfx2_ticks(state, 1);
    assert(gfx2_commit_state(state) == 2);
    assert(open_range(state, 0, 4) == 0);
    gfx2_free(state);
}

static void put_display(uint8_t *state)
{
    static const uint32_t pages[4] = {0x00000000, 0x000C0000, 0x00180000, 0x001CB000};
    for (uint32_t word = 0; word < 4; word++) {
        gfx2_put_slot(state, 0, word, pages[word]);
    }
    gfx2_put_slot(state, 0, 4, (UINT32_C(480) << 16) | 640);
    gfx2_put_slot(state, 0, 5, 3);
}

static void open_locked(void)
{
    uint8_t *state = gfx2_machine();
    put_display(state);
    assert(gfx2_commit(state) == 0 && gfx2_commit_state(state) == 2);
    assert(open_range(state, 0x000bfffc, 4) == 4 && gfx2_reg(state, STATUS) == 0x40);
    assert(gfx2_reg(state, REFUSALS) == 1);
    assert(open_range(state, 0x00220000, 4) == 0);
    abort_upload(state);

    /* The set becomes active with STOP clear. */
    assert(gfx2_write(state, GFX2_PAGE + 0x304, 0) == CONS32_BUS_READY);
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
    assert(gfx2_frame_state(state) == 1 && gfx2_commit_state(state) == 0);
    assert(open_range(state, 0, 4) == 4);
    assert(gfx2_write(state, GFX2_PAGE + 0x304, 1) == CONS32_BUS_READY);
    gfx2_ticks(state, ZERO_COST);
    assert(gfx2_frame_state(state) == 2 && open_range(state, 0, 4) == 4);

    /* Bus before tick: the publishing vertical blank still sees the active mask. */
    gfx2_ticks(state, gfx2_edges_to_vblank(state) - 1);
    assert(open_range(state, 0, 4) == 4);
    gfx2_ticks(state, 1);
    assert(gfx2_frame_state(state) == 0);
    assert(open_range(state, 0, 4) == 0);
    gfx2_free(state);
}

static void abort_cases(void)
{
    uint8_t *state = gfx2_machine();
    uint8_t before[32 * 4];
    memcpy(before, gfx2_gfx_word(state, 32), sizeof before);
    abort_upload(state);
    assert(memcmp(before, gfx2_gfx_word(state, 32), sizeof before) == 0);

    assert(open_range(state, 0, 8) == 0);
    abort_upload(state);
    assert(gfx2_reg(state, STATUS) == 0 && gfx2_reg(state, REMAINING) == 8);
    assert(gfx2_reg(state, LEVEL) == 0);
    assert(cons32_devices_valid(state) == 1);

    /* An OPEN upload is aborted by GRAPHICS_RELEASE. */
    assert(open_range(state, 0, 8) == 0);
    assert(gfx2_write(state, GFX2_PAGE + 0x0b0, 1) == CONS32_BUS_READY);
    assert(gfx2_reg(state, STATUS) == 0 && gfx2_reg(state, REMAINING) == 8);
    gfx2_free(state);
}

static void check_refusal(uint8_t *state, uint32_t command, uint32_t offset, uint32_t data,
                          uint32_t lanes, uint32_t kind)
{
    uint8_t before[32 * 4];
    memcpy(before, gfx2_gfx_word(state, 32), sizeof before);
    uint64_t reply = gfx2_bus(state, command, GFX2_PAGE + offset, data, lanes,
                              CONS32_BUS_PROFILE_V5_1);
    assert((reply & ~UINT64_C(0xffffffff)) == gfx2_refusal(kind));
    reply = gfx2_bus(state, command, GFX2_PAGE + offset, data, lanes, CONS32_BUS_PROFILE_LEGACY);
    assert((reply & ~UINT64_C(0xffffffff)) == GFX2_ERROR);
    assert(memcmp(before, gfx2_gfx_word(state, 32), sizeof before) == 0);
}

static void register_refusals(void)
{
    uint8_t *state = gfx2_machine();
    check_refusal(state, CONS32_BUS_READ, DEST, 0, 3, CONS32_REFUSAL_WIDTH);
    check_refusal(state, CONS32_BUS_WRITE, DEST, 5, 3, CONS32_REFUSAL_WIDTH);
    check_refusal(state, CONS32_BUS_WRITE, STATUS, 0, 15, CONS32_REFUSAL_DIRECTION);
    check_refusal(state, CONS32_BUS_WRITE, REMAINING, 0, 15, CONS32_REFUSAL_DIRECTION);
    check_refusal(state, CONS32_BUS_WRITE, LEVEL, 0, 15, CONS32_REFUSAL_DIRECTION);
    check_refusal(state, CONS32_BUS_READ, CONTROL, 0, 15, CONS32_REFUSAL_DIRECTION);
    check_refusal(state, CONS32_BUS_WRITE, CONTROL, 0, 15, CONS32_REFUSAL_VALUE);
    check_refusal(state, CONS32_BUS_WRITE, CONTROL, 3, 15, CONS32_REFUSAL_VALUE);
    gfx2_free(state);
}

void test_gfx2_upload(void)
{
    reset_registers();
    open_accept();
    open_results();
    open_validating();
    open_locked();
    abort_cases();
    register_refusals();
}
