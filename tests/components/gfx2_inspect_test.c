// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_list_test.h"

#include <string.h>

/* Inspection (ABI v22): cons32_gfx_read, cons32_gfx_frame and the V2 half of cons32_video_peek. */
#define WINDOW UINT32_C(0xf0270000)
#define ZERO_COST UINT32_C(4161)
#define INPUT_OFFSET CONS32_DEVICE_V2_BASE_BYTES
#define MAP_OFFSET (INPUT_OFFSET + GFX2_MIN_INPUT)
#define OUTPUT_0_OFFSET (MAP_OFFSET + GFX2_MIN_MAP)
#define OUTPUT_1_OFFSET (OUTPUT_0_OFFSET + GFX2_MIN_OUTPUT)
#define SETS_OFFSET CONS32_V2_BANK_SETS_OFFSET

static void open_upload(uint8_t *state, uint32_t dest, uint32_t length)
{
    assert(gfx2_write(state, GFX2_PAGE + 0x340, dest) == CONS32_BUS_READY);
    assert(gfx2_write(state, GFX2_PAGE + 0x344, length) == CONS32_BUS_READY);
    assert(gfx2_write(state, GFX2_PAGE + 0x348, 1) == CONS32_BUS_READY);
}

static void push(uint8_t *state, uint32_t word)
{
    assert(cons32_video_bus(state, CONS32_BUS_WRITE, WINDOW, word, 15, 1) == CONS32_BUS_READY);
}

static void put_display(uint8_t *state, uint32_t flags)
{
    static const uint32_t pages[4] = {0x00000000, 0x000c0000, 0x00180000, 0x001cb000};
    for (uint32_t index = 0; index < 4; index++) {
        gfx2_put_slot(state, 0, index, pages[index]);
    }
    gfx2_put_slot(state, 0, 4, (UINT32_C(480) << 16) | 640);
    gfx2_put_slot(state, 0, 5, flags);
}

static void assert_read(const uint8_t *state, uint32_t space, uint32_t address,
                        const uint8_t *expected, uint32_t count)
{
    uint8_t *got = malloc(count);
    assert(got != NULL);
    assert(cons32_gfx_read(state, space, address, got, count) == count);
    assert(memcmp(got, expected, count) == 0);
    free(got);
}

static void read_spaces(void)
{
    uint8_t *state = gfx2_machine();
    gfx2_put_list(state, 3, 0xa1b2c3d4);
    gfx2_put_slot(state, 2, 5, 0x01020304);
    uint8_t word[4];
    assert(cons32_gfx_read(state, 8, 12, word, 4) == 4 && gfx2_le(word) == 0xa1b2c3d4);
    assert(cons32_gfx_read(state, 9, 2 * 64 + 20, word, 4) == 4 && gfx2_le(word) == 0x01020304);
    assert_read(state, 8, 0, state + SETS_OFFSET, 4096);
    assert_read(state, 9, 0, state + SETS_OFFSET + 4096, 16384);

    /* The pending banks read zero on a reset machine, and the committed set while PENDING. */
    uint8_t zero[4096] = {0};
    assert_read(state, 10, 0, zero, 4096);
    assert_read(state, 11, 0, zero, 4096);
    assert(gfx2_commit(state) == 0 && gfx2_commit_state(state) == 2);
    assert_read(state, 10, 0, state + SETS_OFFSET + CONS32_V2_SET_BYTES, 4096);
    assert_read(state, 11, 0, state + SETS_OFFSET + CONS32_V2_SET_BYTES + 4096, 16384);
    assert(cons32_gfx_read(state, 10, 12, word, 4) == 4 && gfx2_le(word) == 0xa1b2c3d4);
    assert_read(state, 12, 0, zero, 4096);
    gfx2_free(state);
}

static void read_after_frame(void)
{
    uint8_t *state = gfx2_machine();
    open_upload(state, 0x100, 8);
    push(state, 0x11223344);
    push(state, 0x55667788);
    put_display(state, 3);
    assert(gfx2_commit(state) == 0);
    gfx2_run_frame(state);
    gfx2_ticks(state, ZERO_COST + 8);
    uint8_t word[4];
    assert(cons32_gfx_read(state, 0, 0x100, word, 4) == 4 && gfx2_le(word) == 0x11223344);
    assert(cons32_gfx_read(state, 0, 0x104, word, 4) == 4 && gfx2_le(word) == 0x55667788);
    assert_read(state, 0, 0, gfx2_vram(state), GFX2_MIN_VRAM);
    assert_read(state, 1, 0, state + INPUT_OFFSET, GFX2_MIN_INPUT);
    assert_read(state, 2, 0, state + MAP_OFFSET, GFX2_MIN_MAP);
    assert_read(state, 3, 0, state + OUTPUT_0_OFFSET, GFX2_MIN_OUTPUT);
    assert_read(state, 4, 0, state + OUTPUT_1_OFFSET, GFX2_MIN_OUTPUT);
    /* The active set now holds the committed lists. */
    assert_read(state, 12, 0, state + SETS_OFFSET + 2 * CONS32_V2_SET_BYTES, 4096);
    assert_read(state, 13, 0, state + SETS_OFFSET + 2 * CONS32_V2_SET_BYTES + 4096, 16384);
    gfx2_free(state);
}

static void read_bounds(void)
{
    uint8_t *state = gfx2_machine();
    uint8_t buffer[8];
    memset(buffer, 0xee, sizeof buffer);
    assert(cons32_gfx_read(state, 0, GFX2_MIN_VRAM - 4, buffer, 4) == 4);
    memset(buffer, 0xee, sizeof buffer);
    assert(cons32_gfx_read(state, 0, GFX2_MIN_VRAM - 4, buffer, 5) == 0 && buffer[0] == 0xee);
    assert(cons32_gfx_read(state, 0, UINT32_C(0xffffffff), buffer, 2) == 0 && buffer[0] == 0xee);
    assert(cons32_gfx_read(state, 0, UINT32_C(0xfffffffe), buffer, 4) == 0);
    assert(cons32_gfx_read(state, 0, 0, buffer, 0) == 0);
    assert(cons32_gfx_read(state, 8, 4092, buffer, 4) == 4);
    assert(cons32_gfx_read(state, 8, 4093, buffer, 4) == 0);
    assert(cons32_gfx_read(state, 9, 16380, buffer, 4) == 4);
    assert(cons32_gfx_read(state, 3, GFX2_MIN_OUTPUT - 1, buffer, 1) == 1);
    assert(cons32_gfx_read(state, 3, GFX2_MIN_OUTPUT, buffer, 1) == 0);
    uint8_t *big = malloc(16385);
    assert(big != NULL);
    assert(cons32_gfx_read(state, 8, 0, big, 4097) == 0);
    assert(cons32_gfx_read(state, 9, 0, big, 16385) == 0);
    assert(cons32_gfx_read(state, 9, 0, big, 16384) == 16384);
    free(big);
    memset(buffer, 0xee, sizeof buffer);
    static const uint32_t unknown[] = {5, 6, 7, 14, 15, 16, UINT32_C(0xffffffff)};
    for (uint32_t i = 0; i < sizeof unknown / sizeof unknown[0]; i++) {
        assert(cons32_gfx_read(state, unknown[i], 0, buffer, 4) == 0 && buffer[0] == 0xee);
    }
    gfx2_free(state);

    uint32_t bytes = CONS32_DEVICE_BYTES;
    uint8_t *v1 = calloc(bytes, 1);
    assert(v1 != NULL);
    cons32_devices_reset(v1, CONS32_RAM_BYTES);
    uint32_t words[16] = {0x5a};
    memset(buffer, 0xee, sizeof buffer);
    for (uint32_t space = 0; space < 16; space++) {
        assert(cons32_gfx_read(v1, space, 0, buffer, 4) == 0 && buffer[0] == 0xee);
    }
    assert(cons32_gfx_frame(v1, words) == 0 && words[0] == 0x5a);
    free(v1);
}

static void assert_words(const uint32_t *got, const uint32_t *want)
{
    for (uint32_t i = 0; i < 16; i++) {
        assert(got[i] == want[i]);
    }
}

static void frame_words(void)
{
    uint8_t *state = gfx2_machine();
    uint32_t words[16];
    memset(words, 0xff, sizeof words);
    const uint32_t reset[16] = {0, 0, 1, 0, 0, 0, 0x00000000, 0x00180000, 0x01e00280};
    assert(cons32_gfx_frame(state, words) == 1);
    assert_words(words, reset);

    /* The tick of a COMMIT edge enters VALIDATING and opens the copy window. */
    assert(gfx2_write(state, GFX2_PAGE + 0x30c, 1) == CONS32_BUS_READY);
    cons32_devices_tick(state);
    assert(cons32_gfx_frame(state, words) == 1);
    assert(words[1] == 1 && words[11] == GFX2_COPY_EDGES);
    gfx2_ticks(state, GFX2_COPY_EDGES);
    gfx2_free(state);

    state = gfx2_machine();
    open_upload(state, 0, 64);
    push(state, 0x12345678);
    cons32_devices_tick(state);
    assert(cons32_gfx_frame(state, words) == 1);
    assert(words[12] == 1 && words[13] == 1 && words[14] == 2);
    gfx2_free(state);

    /* A flipping publication moves the raster front to page 1. */
    state = gfx2_machine();
    put_display(state, 0x13);
    assert(gfx2_commit(state) == 0);
    gfx2_run_frame(state);
    gfx2_ticks(state, ZERO_COST);
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
    assert(cons32_gfx_frame(state, words) == 1);
    assert(words[4] == 1 && words[6] == 0x000c0000 && words[7] == 0x00180000);
    assert(words[8] == 0x01e00280 && words[15] == 0);
    gfx2_free(state);
}

static void peek_v2(void)
{
    uint8_t *state = gfx2_machine();
    uint32_t value = 0x55;
    assert(cons32_video_peek(state, 0x300, &value) == 1 && value == 2);
    assert(cons32_video_peek(state, 0x304, &value) == 1 && value == 1);
    assert(cons32_video_peek(state, 0x360, &value) == 1 && value == GFX2_MIN_INPUT);
    assert(cons32_video_peek(state, 0x364, &value) == 1 && value == GFX2_MIN_MAP);
    assert(cons32_video_peek(state, 0x368, &value) == 1 && value == GFX2_MIN_OUTPUT);
    assert(cons32_video_peek(state, 0x36c, &value) == 1 && value == GFX2_MIN_VRAM);
    value = 0x55;
    const uint32_t refused[] = {0x30c, 0x348, 0x000, 0x0c0, 0x3fc, 0x338, 0x370, 0x302};
    for (uint32_t i = 0; i < sizeof refused / sizeof refused[0]; i++) {
        assert(cons32_video_peek(state, refused[i], &value) == 0 && value == 0x55);
    }
    uint32_t bus = (uint32_t)gfx2_read(state, GFX2_PAGE + 0x008);
    assert(cons32_video_peek(state, 0x008, &value) == 1 && value == bus);
    bus = (uint32_t)gfx2_read(state, GFX2_PAGE + 0x080);
    assert(cons32_video_peek(state, 0x080, &value) == 1 && value == bus);
    gfx2_free(state);
}

/* A frame RUNNING and an upload OPEN, then every inspection call, changes no byte. */
static void inspection_is_pure(void)
{
    uint8_t *state = gfx2_machine();
    open_upload(state, 0x00220000, 64);
    push(state, 0xcafef00d);
    put_display(state, 3);
    gfx2_put_list(state, 1, 0x01234567);
    assert(gfx2_commit(state) == 0);
    gfx2_run_frame(state);
    assert(gfx2_frame_state(state) == 1);
    uint32_t bytes = GFX2_MIN_BYTES;
    uint8_t *before = malloc(bytes);
    assert(before != NULL);
    memcpy(before, state, bytes);
    uint8_t buffer[64];
    uint32_t words[16];
    uint32_t value;
    for (uint32_t space = 0; space < 16; space++) {
        (void)cons32_gfx_read(state, space, 0, buffer, sizeof buffer);
        (void)cons32_gfx_read(state, space, UINT32_C(0xffffffff), buffer, 2);
    }
    (void)cons32_gfx_frame(state, words);
    for (uint32_t offset = 0; offset < 0x400; offset += 4) {
        (void)cons32_video_peek(state, offset, &value);
    }
    assert(memcmp(before, state, bytes) == 0);
    free(before);
    gfx2_free(state);
}

void test_gfx2_inspect(void)
{
    read_spaces();
    read_after_frame();
    read_bounds();
    frame_words();
    peek_v2();
    inspection_is_pure();
}
