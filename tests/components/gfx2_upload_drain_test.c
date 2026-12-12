// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_test.h"

#include "../../hardware/devices/tick_window.h"

#include <string.h>

/* The push, the FIFO and the drain of the upload window (spec/devices/mmio-v14-upload.md). An
 * edge is its bus transaction followed by its tick. */
#define CONTROL 0x348
#define STATUS 0x34c
#define REMAINING 0x350
#define LEVEL 0x354
#define WINDOW UINT32_C(0xf0270000)
#define WORDS_BYTES (32 * 4)

static void open_upload(uint8_t *state, uint32_t dest, uint32_t length)
{
    assert(gfx2_write(state, GFX2_PAGE + 0x340, dest) == CONS32_BUS_READY);
    assert(gfx2_write(state, GFX2_PAGE + 0x344, length) == CONS32_BUS_READY);
    assert(gfx2_write(state, GFX2_PAGE + CONTROL, 1) == CONS32_BUS_READY);
    assert(gfx2_reg(state, STATUS) == 0x01);
}

/* A push presented with its one wait edge already taken. */
static uint64_t push_at(uint8_t *state, uint32_t address, uint32_t word)
{
    return cons32_video_bus(state, CONS32_BUS_WRITE, address, word, 15, 1);
}

static void push(uint8_t *state, uint32_t word)
{
    assert(push_at(state, WINDOW, word) == CONS32_BUS_READY);
}

static uint32_t vram_word(uint8_t *state, uint32_t address)
{
    return gfx2_le(gfx2_vram(state) + address);
}

static uint32_t word(uint8_t *state, uint32_t index)
{
    return gfx2_le(gfx2_gfx_word(state, index));
}

static void push_one_wait(void)
{
    uint8_t *state = gfx2_machine();
    open_upload(state, 0, 16);
    uint8_t before[WORDS_BYTES];
    memcpy(before, gfx2_gfx_word(state, 32), sizeof before);
    assert(cons32_video_bus(state, CONS32_BUS_WRITE, WINDOW, 7, 15, 0) == 0);
    assert(memcmp(before, gfx2_gfx_word(state, 32), sizeof before) == 0);
    assert(cons32_video_bus(state, CONS32_BUS_WRITE, WINDOW, 7, 15, 1) == CONS32_BUS_READY);
    assert(gfx2_reg(state, LEVEL) == 1 && gfx2_reg(state, REMAINING) == 12);
    gfx2_free(state);
}

static void push_address_ignored(void)
{
    uint8_t *state = gfx2_machine();
    open_upload(state, 0x1000, 8);
    uint8_t before[WORDS_BYTES];
    memcpy(before, gfx2_gfx_word(state, 32), sizeof before);
    assert(push_at(state, WINDOW + 2, 0x55) == GFX2_ERROR);
    assert(memcmp(before, gfx2_gfx_word(state, 32), sizeof before) == 0);
    push(state, 0x44332211);
    assert(push_at(state, WINDOW + 0xfffc, 0x88776655) == CONS32_BUS_READY);
    gfx2_ticks(state, 5);
    const uint8_t expected[8] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88};
    assert(memcmp(gfx2_vram(state) + 0x1000, expected, sizeof expected) == 0);
    assert(gfx2_reg(state, STATUS) == 0 && cons32_devices_valid(state) == 1);
    gfx2_free(state);
}

static void drain_edges(void)
{
    uint8_t *state = gfx2_machine();
    open_upload(state, 0x2000, 8);
    push(state, 0xa1b2c3d4);
    cons32_devices_tick(state);
    assert(word(state, 41) == 2 && gfx2_reg(state, LEVEL) == 1);
    assert(vram_word(state, 0x2000) == 0);
    cons32_devices_tick(state);
    assert(word(state, 41) == 1 && gfx2_reg(state, LEVEL) == 1);
    assert(vram_word(state, 0x2000) == 0);
    cons32_devices_tick(state);
    assert(word(state, 41) == 0 && gfx2_reg(state, LEVEL) == 0);
    const uint8_t expected[4] = {0xd4, 0xc3, 0xb2, 0xa1};
    assert(memcmp(gfx2_vram(state) + 0x2000, expected, sizeof expected) == 0);
    assert(word(state, 40) == 1 && gfx2_reg(state, STATUS) == 0x01);
    gfx2_free(state);
}

/* Pushes word i on each edge listed and checks UPLOAD_LEVEL after each tick of edges 0 to 6. */
static void run_edges(const bool pushes[7], const uint32_t levels[7])
{
    uint8_t *state = gfx2_machine();
    open_upload(state, 0, 64);
    uint32_t pushed = 0;
    for (uint32_t edge = 0; edge < 7; edge++) {
        if (pushes[edge]) {
            push(state, 0x100 + pushed++);
        }
        cons32_devices_tick(state);
        assert(gfx2_reg(state, LEVEL) == levels[edge]);
        assert(word(state, 40) + levels[edge] == pushed);
    }
    for (uint32_t i = 0; i < pushed; i++) {
        assert(vram_word(state, 4 * i) == 0x100 + i);
    }
    assert(cons32_devices_valid(state) == 1);
    gfx2_free(state);
}

static void drain_recurrence(void)
{
    /* Pushes on edges 0, 1 and 2 drain on edges 2, 4 and 6. */
    run_edges((const bool[7]){1, 1, 1, 0, 0, 0, 0}, (const uint32_t[7]){1, 2, 2, 2, 1, 1, 0});
    /* A push on edge 4, after the first drained on edge 2, drains on edge 6. */
    run_edges((const bool[7]){1, 0, 0, 0, 1, 0, 0}, (const uint32_t[7]){1, 1, 0, 0, 1, 1, 0});
    /* A push on the edge its predecessor drains drains two edges later. */
    run_edges((const bool[7]){1, 0, 1, 0, 0, 0, 0}, (const uint32_t[7]){1, 1, 1, 1, 0, 0, 0});
}

static void fifo_words(void)
{
    uint8_t *state = gfx2_machine();
    open_upload(state, 0, 64);
    push(state, 0xaaaa0001);
    push(state, 0xbbbb0002);
    push(state, 0xcccc0003);
    assert(word(state, 48) == 0xaaaa0001 && word(state, 50) == 0xcccc0003);
    gfx2_ticks(state, 3);
    assert(word(state, 48) == 0xbbbb0002 && word(state, 49) == 0xcccc0003);
    assert(word(state, 50) == 0 && word(state, 37) == 2 && word(state, 40) == 1);
    assert(word(state, 41) == 2 && vram_word(state, 0) == 0xaaaa0001);
    assert(cons32_devices_valid(state) == 1);
    gfx2_free(state);
}

static void drain_completion(void)
{
    uint8_t *state = gfx2_machine();
    open_upload(state, 0, 8);
    push(state, 1);
    cons32_devices_tick(state);
    assert(gfx2_reg(state, STATUS) == 0x01);
    push(state, 2);
    assert(gfx2_reg(state, STATUS) == 0x02 && gfx2_reg(state, REMAINING) == 0);
    cons32_devices_tick(state);
    uint64_t reply = cons32_video_bus_profile(state, CONS32_BUS_WRITE, WINDOW, 3, 15, 1,
                                              CONS32_BUS_PROFILE_V5_1);
    assert(reply == gfx2_refusal(CONS32_REFUSAL_SEALED));
    for (uint32_t edge = 2; edge < 4; edge++) {
        cons32_devices_tick(state);
        assert(gfx2_reg(state, STATUS) == 0x02);
    }
    cons32_devices_tick(state);
    assert(gfx2_reg(state, STATUS) == 0x00 && gfx2_reg(state, LEVEL) == 0);
    assert(vram_word(state, 0) == 1 && vram_word(state, 4) == 2 && vram_word(state, 8) == 0);
    assert(word(state, 41) == 0 && cons32_devices_valid(state) == 1);
    gfx2_free(state);
}

static void fifo_full_wait(void)
{
    uint8_t *state = gfx2_machine();
    open_upload(state, 0, 128);
    for (uint32_t i = 0; i < 16; i++) {
        push(state, i + 1);
    }
    assert(gfx2_reg(state, LEVEL) == 16 && word(state, 63) == 16);
    uint8_t before[WORDS_BYTES];
    memcpy(before, gfx2_gfx_word(state, 32), sizeof before);
    assert(push_at(state, WINDOW, 17) == 0);
    assert(memcmp(before, gfx2_gfx_word(state, 32), sizeof before) == 0);
    for (uint32_t waited = 2; waited < 4; waited++) {
        cons32_devices_tick(state);
        assert(cons32_video_bus(state, CONS32_BUS_WRITE, WINDOW, 17, 15, waited) == 0);
    }
    cons32_devices_tick(state);
    assert(gfx2_reg(state, LEVEL) == 15);
    assert(cons32_video_bus(state, CONS32_BUS_WRITE, WINDOW, 17, 15, 4) == CONS32_BUS_READY);
    assert(gfx2_reg(state, LEVEL) == 16 && word(state, 63) == 17 && word(state, 48) == 2);
    assert(gfx2_reg(state, REMAINING) == 128 - 17 * 4);
    gfx2_free(state);
}

static void abort_keeps_words(void)
{
    uint8_t *state = gfx2_machine();
    memset(gfx2_vram(state) + 0x3000, 0x5a, 16);
    open_upload(state, 0x3000, 16);
    push(state, 0x01020304);
    cons32_devices_tick(state);
    assert(gfx2_write(state, GFX2_PAGE + CONTROL, 2) == CONS32_BUS_READY);
    assert(gfx2_reg(state, STATUS) == 0x02 && gfx2_reg(state, REMAINING) == 12);
    cons32_devices_tick(state);
    assert(gfx2_reg(state, STATUS) == 0x02);
    cons32_devices_tick(state);
    assert(gfx2_reg(state, STATUS) == 0x00 && gfx2_reg(state, REMAINING) == 12);
    assert(vram_word(state, 0x3000) == 0x01020304);
    for (uint32_t i = 4; i < 16; i++) {
        assert(gfx2_vram(state)[0x3000 + i] == 0x5a);
    }
    assert(cons32_devices_valid(state) == 1);
    gfx2_free(state);
}

/* A refused window access in both profiles: it changes neither words 32-63 nor VRAM. */
static void check_refusal(uint8_t *state, uint32_t command, uint32_t lanes, uint32_t kind)
{
    uint8_t before[WORDS_BYTES];
    uint8_t vram[16];
    memcpy(before, gfx2_gfx_word(state, 32), sizeof before);
    memcpy(vram, gfx2_vram(state), sizeof vram);
    uint64_t reply = cons32_video_bus_profile(state, command, WINDOW + 4, 9, lanes, 1,
                                              CONS32_BUS_PROFILE_V5_1);
    assert((reply & ~UINT64_C(0xffffffff)) == gfx2_refusal(kind));
    reply = cons32_video_bus_profile(state, command, WINDOW + 4, 9, lanes, 1,
                                     CONS32_BUS_PROFILE_LEGACY);
    assert((reply & ~UINT64_C(0xffffffff)) == GFX2_ERROR);
    assert(memcmp(before, gfx2_gfx_word(state, 32), sizeof before) == 0);
    assert(memcmp(vram, gfx2_vram(state), sizeof vram) == 0);
}

static void push_refusals(void)
{
    uint8_t *state = gfx2_machine();
    check_refusal(state, CONS32_BUS_WRITE, 15, CONS32_REFUSAL_SEALED);
    check_refusal(state, CONS32_BUS_READ, 15, CONS32_REFUSAL_DIRECTION);
    open_upload(state, 0, 4);
    check_refusal(state, CONS32_BUS_READ, 15, CONS32_REFUSAL_DIRECTION);
    check_refusal(state, CONS32_BUS_WRITE, 3, CONS32_REFUSAL_WIDTH);
    check_refusal(state, CONS32_BUS_WRITE, 1, CONS32_REFUSAL_WIDTH);
    push(state, 1);
    assert(gfx2_reg(state, STATUS) == 0x02);
    check_refusal(state, CONS32_BUS_WRITE, 15, CONS32_REFUSAL_SEALED);
    check_refusal(state, CONS32_BUS_WRITE, 3, CONS32_REFUSAL_WIDTH);
    gfx2_free(state);
}

/* The quiet-edge skip stops at each drain edge, so a skipped run drains on the same ticks. */
static void drain_quiet(void)
{
    uint8_t *state = gfx2_machine();
    open_upload(state, 0, 8);
    push(state, 0x77);
    push(state, 0x88);
    cons32_devices_tick(state);
    assert(device_quiet_edges(state) == 1);
    device_advance_quiet(state, 1);
    cons32_devices_tick(state);
    assert(gfx2_reg(state, LEVEL) == 1 && vram_word(state, 0) == 0x77);
    assert(device_quiet_edges(state) == 1);
    device_advance_quiet(state, 1);
    assert(word(state, 41) == 1 && gfx2_reg(state, LEVEL) == 1);
    cons32_devices_tick(state);
    assert(gfx2_reg(state, STATUS) == 0 && vram_word(state, 4) == 0x88);
    assert(device_quiet_edges(state) > 2);
    gfx2_free(state);
}

void test_gfx2_upload_drain(void)
{
    push_one_wait();
    push_address_ignored();
    drain_edges();
    drain_recurrence();
    fifo_words();
    drain_completion();
    fifo_full_wait();
    abort_keeps_words();
    push_refusals();
    drain_quiet();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
