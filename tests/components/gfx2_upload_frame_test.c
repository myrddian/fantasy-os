// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_list_test.h"

#include "../../hardware/devices/internal.h"
#include "cons32_machine.h"

#include <string.h>

/* Visibility, release, reset and the upload validity rules (spec/devices/mmio-v14-upload.md
 * §Visibility and §Reset, snapshot format v19 Restore "Upload" and "Locks"). An edge is its bus
 * transaction followed by its tick. */
#define CONTROL 0x348
#define STATUS 0x34c
#define GFX_STATUS 0x308
#define FRAME_COMMIT 0x31c
#define FRAME_STARTED 0x320
#define WINDOW UINT32_C(0xf0270000)
#define FRAME_START_BIT (UINT32_C(1) << 9)
#define ZERO_COST UINT32_C(4161)

static void open_upload(uint8_t *state, uint32_t dest, uint32_t length)
{
    assert(gfx2_write(state, GFX2_PAGE + 0x340, dest) == CONS32_BUS_READY);
    assert(gfx2_write(state, GFX2_PAGE + 0x344, length) == CONS32_BUS_READY);
    assert(gfx2_write(state, GFX2_PAGE + CONTROL, 1) == CONS32_BUS_READY);
    assert(gfx2_reg(state, STATUS) == 0x01);
}

static void push(uint8_t *state, uint32_t word)
{
    assert(cons32_video_bus(state, CONS32_BUS_WRITE, WINDOW, word, 15, 1) == CONS32_BUS_READY);
}

static uint32_t word(uint8_t *state, uint32_t index)
{
    return gfx2_le(gfx2_gfx_word(state, index));
}

static uint32_t irq_pending(uint8_t *state)
{
    return (uint32_t)gfx2_read(state, GFX2_IRQ_PENDING);
}

static void to_vblank(uint8_t *state)
{
    gfx2_ticks(state, (uint32_t)cons32_machine_vblank_clocks(state, 1));
}

/* Both display pairs valid: raster pages 0 and C0000, scene pages 180000 and 1CB000. */
static void put_display(uint8_t *state)
{
    static const uint32_t pages[4] = {0x00000000, 0x000c0000, 0x00180000, 0x001cb000};
    for (uint32_t index = 0; index < 4; index++) {
        gfx2_put_slot(state, 0, index, pages[index]);
    }
    gfx2_put_slot(state, 0, 4, (UINT32_C(480) << 16) | 640);
    gfx2_put_slot(state, 0, 5, 3);
}

/* On a stopped machine: OPEN the range, COMMIT the raster-pair set and clear STOP. */
static uint8_t *pending_with_upload(uint32_t dest, uint32_t length)
{
    uint8_t *state = gfx2_machine();
    open_upload(state, dest, length);
    put_display(state);
    assert(gfx2_commit(state) == 0 && gfx2_commit_state(state) == 2);
    assert(gfx2_write(state, GFX2_PAGE + 0x304, 0) == CONS32_BUS_READY);
    assert(cons32_devices_valid(state) == 1);
    return state;
}

/* DEFERRED, PENDING, IDLE: nothing activated, nothing started, source 9 not raised. */
static void assert_deferred(uint8_t *state)
{
    assert(gfx2_reg(state, GFX_STATUS) == 0x120);
    assert(gfx2_reg(state, FRAME_STARTED) == 0 && gfx2_reg(state, FRAME_COMMIT) == 0);
    assert((irq_pending(state) & FRAME_START_BIT) == 0);
    assert(cons32_devices_valid(state) == 1);
}

static void assert_started(uint8_t *state)
{
    assert(gfx2_reg(state, GFX_STATUS) == 0x001);
    assert(gfx2_reg(state, FRAME_STARTED) == 1 && gfx2_reg(state, FRAME_COMMIT) == 1);
    assert(irq_pending(state) & FRAME_START_BIT);
    assert(cons32_devices_valid(state) == 1);
}

static void deferred_until_abort(void)
{
    uint8_t *state = pending_with_upload(0, 8);
    to_vblank(state);
    assert_deferred(state);
    to_vblank(state);
    assert_deferred(state);
    assert(gfx2_write(state, GFX2_PAGE + CONTROL, 2) == CONS32_BUS_READY);
    assert(gfx2_reg(state, STATUS) == 0);
    to_vblank(state);
    assert_started(state);
    gfx2_free(state);
}

static void deferred_unrelated_upload(void)
{
    uint8_t *state = pending_with_upload(0x00220000, 8);
    to_vblank(state);
    assert_started(state);
    assert(gfx2_reg(state, STATUS) == 0x01);
    gfx2_free(state);
}

/* The last word is pushed on E − 2, so it drains in step 1 of E, before the start of step 6. */
static void drain_on_vblank_edge(void)
{
    uint8_t *state = pending_with_upload(0, 4);
    to_vblank(state);
    assert_deferred(state);
    uint32_t edges = (uint32_t)cons32_machine_vblank_clocks(state, 1);
    gfx2_ticks(state, edges - 3);
    push(state, 0x12345678);
    gfx2_ticks(state, 2);
    assert(gfx2_reg(state, STATUS) == 0x02 && word(state, 41) == 1);
    assert(cons32_machine_vblank_clocks(state, 1) == 1);
    cons32_devices_tick(state);
    assert_started(state);
    assert(gfx2_reg(state, STATUS) == 0 && (gfx2_reg(state, GFX_STATUS) & 0x100) == 0);
    assert(gfx2_le(gfx2_vram(state)) == 0x12345678);
    gfx2_free(state);
}

/* The last word is pushed on E itself: the upload is unfinished on E. */
static void push_on_vblank_edge(void)
{
    uint8_t *state = pending_with_upload(0, 4);
    gfx2_ticks(state, (uint32_t)cons32_machine_vblank_clocks(state, 1) - 1);
    push(state, 0x0badf00d);
    cons32_devices_tick(state);
    assert_deferred(state);
    assert(gfx2_reg(state, STATUS) == 0x02);
    to_vblank(state);
    assert_started(state);
    assert(gfx2_le(gfx2_vram(state)) == 0x0badf00d);
    gfx2_free(state);
}

static void release_aborts(void)
{
    uint8_t *state = gfx2_machine();
    open_upload(state, 0x1000, 8);
    push(state, 0xcafe0001);
    cons32_devices_tick(state);
    assert(gfx2_write(state, GFX2_PAGE + 0x0b0, 1) == CONS32_BUS_READY);
    assert(gfx2_reg(state, STATUS) == 0x02 && gfx2_reg(state, 0x350) == 4);
    cons32_devices_tick(state);
    assert(gfx2_reg(state, STATUS) == 0x02 && gfx2_le(gfx2_vram(state) + 0x1000) == 0);
    assert(cons32_devices_valid(state) == 1);
    cons32_devices_tick(state);
    assert(gfx2_reg(state, STATUS) == 0 && gfx2_reg(state, 0x354) == 0);
    assert(gfx2_le(gfx2_vram(state) + 0x1000) == 0xcafe0001);
    assert(gfx2_reg(state, 0x350) == 4 && cons32_devices_valid(state) == 1);
    gfx2_free(state);
}

static void reset_clears_upload(void)
{
    uint8_t *state = gfx2_machine();
    open_upload(state, 0x2000, 16);
    push(state, 0x11111111);
    gfx2_ticks(state, 3);
    push(state, 0x22222222);
    cons32_devices_tick(state);
    assert(word(state, 37) == 1 && word(state, 48) == 0x22222222);
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    for (uint32_t index = 32; index < 64; index++) {
        assert(word(state, index) == 0);
    }
    const uint8_t *vram = gfx2_vram(state);
    for (uint32_t byte = 0; byte < GFX2_MIN_VRAM; byte++) {
        assert(vram[byte] == 0);
    }
    assert(cons32_devices_valid(state) == 1);
    gfx2_free(state);
}

typedef struct {
    uint32_t index, value;
} WordEdit;

/* Applies the edits, tests validity and restores the words. */
static bool valid_with(uint8_t *state, const WordEdit *edits, uint32_t count)
{
    uint32_t saved[8];
    assert(count <= 8);
    for (uint32_t i = 0; i < count; i++) {
        saved[i] = word(state, edits[i].index);
        gfx2_le_put(gfx2_gfx_word(state, edits[i].index), edits[i].value);
    }
    bool valid = cons32_devices_valid(state) == 1;
    for (uint32_t i = count; i > 0; i--) {
        gfx2_le_put(gfx2_gfx_word(state, edits[i - 1].index), saved[i - 1]);
    }
    return valid;
}

#define REFUSES(state, ...)                                                                        \
    do {                                                                                           \
        const WordEdit edits[] = {__VA_ARGS__};                                                    \
        assert(!valid_with(state, edits, sizeof edits / sizeof edits[0]));                         \
    } while (0)

/* OPEN at 1000 for 16 bytes, two words pushed, one drained: remaining 8, level 1, word 41 2. */
static uint8_t *open_base(void)
{
    uint8_t *state = gfx2_machine();
    open_upload(state, 0x1000, 16);
    assert(cons32_devices_valid(state) == 1);
    push(state, 0xa0);
    for (uint32_t edge = 0; edge < 2; edge++) {
        cons32_devices_tick(state);
        assert(cons32_devices_valid(state) == 1);
    }
    push(state, 0xa1);
    cons32_devices_tick(state);
    assert(word(state, 36) == 8 && word(state, 37) == 1 && word(state, 40) == 1);
    assert(word(state, 41) == 2 && word(state, 48) == 0xa1);
    assert(cons32_devices_valid(state) == 1);
    return state;
}

static void upload_rules(void)
{
    uint8_t *state = open_base();
    REFUSES(state, {34, 3});
    REFUSES(state, {35, 5});
    REFUSES(state, {36, 0}, {37, 3});
    REFUSES(state, {34, 2}, {37, 0}, {40, 2}, {41, 0}, {48, 0});
    REFUSES(state, {37, 2});
    /* Word 41 of 3 exists only inside a push edge, with level 1: refused between edges, and with
     * any other level refused outright. */
    gfx2_le_put(gfx2_gfx_word(state, 41), 3);
    assert(cons32_devices_valid(state) == 1 && !devices_between_edges_valid(state));
    gfx2_le_put(gfx2_gfx_word(state, 41), 2);
    assert(devices_between_edges_valid(state));
    REFUSES(state, {41, 3}, {36, 4}, {37, 2});
    REFUSES(state, {41, 4});
    REFUSES(state, {37, 0}, {40, 2}, {48, 0});
    REFUSES(state, {49, 5});
    REFUSES(state, {38, GFX2_MIN_VRAM - 8});
    REFUSES(state, {36, 6});
    REFUSES(state, {39, 2});
    REFUSES(state, {37, 17});
    /* The edits that keep every rule are accepted. */
    const WordEdit draining[] = {{34, 2}, {36, 0}, {37, 3}};
    assert(valid_with(state, draining, 3));
    gfx2_free(state);

    state = gfx2_machine();
    REFUSES(state, {37, 1}, {41, 1});
    REFUSES(state, {41, 1});
    gfx2_free(state);
}

/* A push into an empty FIFO leaves word 41 at UPLOAD_DRAIN_EDGES + 1 until the tick of its edge.
 * The device invariants accept that state; only the between-edges rules of a restore refuse it. */
static void push_edge_valid(void)
{
    uint8_t *state = gfx2_machine();
    open_upload(state, 0x1000, 8);
    push(state, 0xb0);
    assert(word(state, 41) == 3 && word(state, 37) == 1);
    assert(cons32_devices_valid(state) == 1 && !devices_between_edges_valid(state));
    cons32_devices_tick(state);
    assert(word(state, 41) == 2);
    assert(cons32_devices_valid(state) == 1 && devices_between_edges_valid(state));

    /* The last word pushed into an empty FIFO: DRAINING with word 41 of 3 inside the edge. */
    gfx2_ticks(state, 2);
    assert(word(state, 37) == 0 && word(state, 41) == 0);
    push(state, 0xb1);
    assert(gfx2_reg(state, STATUS) == 0x02 && word(state, 41) == 3);
    assert(cons32_devices_valid(state) == 1 && !devices_between_edges_valid(state));
    cons32_devices_tick(state);
    assert(cons32_devices_valid(state) == 1 && devices_between_edges_valid(state));
    gfx2_free(state);
}

/* A RUNNING or COMPLETE frame whose active set touches an unfinished upload's range. */
static void lock_rules(void)
{
    uint8_t *state = pending_with_upload(0x00220000, 8);
    to_vblank(state);
    assert(gfx2_frame_state(state) == 1);
    REFUSES(state, {38, 0});
    REFUSES(state, {38, 0x001cb000});
    const WordEdit idle_upload[] = {{34, 0}, {38, 0}};
    assert(valid_with(state, idle_upload, 2));
    gfx2_ticks(state, ZERO_COST);
    assert(gfx2_frame_state(state) == 2 && cons32_devices_valid(state) == 1);
    REFUSES(state, {38, 0x000c0000});
    gfx2_free(state);
}

/* Every state of a whole upload, edge by edge, with an abort and a release, is accepted. */
static void reached_states_valid(void)
{
    uint8_t *state = gfx2_machine();
    open_upload(state, 0x4000, 24);
    for (uint32_t edge = 0; edge < 20; edge++) {
        if (edge % 2 == 0 && gfx2_reg(state, STATUS) == 0x01) {
            push(state, 0x300 + edge);
        }
        cons32_devices_tick(state);
        assert(cons32_devices_valid(state) == 1);
    }
    assert(gfx2_reg(state, STATUS) == 0);
    open_upload(state, 0x8000, 24);
    push(state, 1);
    cons32_devices_tick(state);
    assert(gfx2_write(state, GFX2_PAGE + CONTROL, 2) == CONS32_BUS_READY);
    assert(cons32_devices_valid(state) == 1);
    gfx2_ticks(state, 2);
    assert(gfx2_reg(state, STATUS) == 0 && cons32_devices_valid(state) == 1);
    gfx2_free(state);
}

void test_gfx2_upload_frame(void)
{
    deferred_until_abort();
    deferred_unrelated_upload();
    drain_on_vblank_edge();
    push_on_vblank_edge();
    release_aborts();
    reset_clears_upload();
    upload_rules();
    push_edge_valid();
    lock_rules();
    reached_states_valid();
}
