/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_transfer_test.h"

#include <string.h>

/* The effects of rectangle transfers in a frame: the bytes each command moves, V1's overlap
 * order, the key and the logic modes, TRAM, and the order of the commands of one list. The frame
 * model's side (atomicity, display roles, ONCE, the ends of memory) is in
 * gfx2_transfer_frame_test.c. */

enum { SURFACE_A = 1, SURFACE_B, SURFACE_C, INPUT, MAP };

#define BASE_A UINT32_C(0x00300000)
#define BASE_B UINT32_C(0x00310000)
#define BASE_C UINT32_C(0x00320000)
#define SIDE 64u
#define SURFACE_BYTES (SIDE * SIDE)

/* A byte pattern with no period that a 64-byte row could hide. */
static uint8_t pattern(uint32_t index)
{
    return (uint8_t)((index * 2654435761u) >> 23);
}

/* Slots 1 to 3 are 64 x 64 VRAM surfaces, A holding the pattern, and 4 and 5 the same shape in
 * input TRAM and map RAM. */
static uint8_t *run_machine(void)
{
    uint8_t *state = gfx2_machine();
    put_frame(state);
    put_surface(state, SURFACE_A, BASE_A, SIZE(SIDE, SIDE), SIDE, SURFACE_VRAM);
    put_surface(state, SURFACE_B, BASE_B, SIZE(SIDE, SIDE), SIDE, SURFACE_VRAM);
    put_surface(state, SURFACE_C, BASE_C, SIZE(SIDE, SIDE), SIDE, SURFACE_VRAM);
    put_surface(state, INPUT, 0, SIZE(SIDE, SIDE), SIDE, SURFACE_INPUT);
    put_surface(state, MAP, 0, SIZE(SIDE, SIDE), SIDE, SURFACE_MAP);
    for (uint32_t index = 0; index < SURFACE_BYTES; index++) {
        gfx2_vram(state)[BASE_A + index] = pattern(index);
    }
    return state;
}

/* Commits the working set and runs through the vertical blank that starts its frame. */
static void run(uint8_t *state)
{
    assert(gfx2_commit(state) == 0);
    gfx2_run_frame(state);
    assert(gfx2_reg(state, 0x320) == 1);
    assert(cons32_devices_valid(state) == 1);
}

static uint8_t *vram_copy(uint8_t *state)
{
    uint8_t *copy = malloc(GFX2_MIN_VRAM);
    assert(copy != NULL);
    memcpy(copy, gfx2_vram(state), GFX2_MIN_VRAM);
    return copy;
}

/* A 16 x 16 COPY from (3, 5) of A to (7, 9) of B moves its 256 bytes and nothing else. */
static void copy_bytes(void)
{
    uint8_t *state = run_machine();
    uint8_t *expected = vram_copy(state);
    for (uint32_t row = 0; row < 16; row++) {
        for (uint32_t column = 0; column < 16; column++) {
            expected[BASE_B + (9 + row) * SIDE + 7 + column] =
                expected[BASE_A + (5 + row) * SIDE + 3 + column];
        }
    }
    const Transfer copy = {COPY, SURFACE_A, SURFACE_B, XY(3, 5), XY(7, 9), SIZE(16, 16), 0, 0};
    put_transfer(state, &copy);
    run(state);
    assert(memcmp(gfx2_vram(state), expected, GFX2_MIN_VRAM) == 0);
    assert(gfx2_vram(state)[BASE_B + 9 * SIDE + 7] == pattern(5 * SIDE + 3));
    free(expected);
    gfx2_free(state);
}

/* A row holding 0-15, copied 12 wide inside one surface from one x to another. */
static void overlap_row(uint32_t from, uint32_t to, const uint8_t expected[16])
{
    uint8_t *state = run_machine();
    uint8_t *row = gfx2_vram(state) + BASE_B;
    for (uint32_t index = 0; index < 16; index++) {
        row[index] = (uint8_t)index;
    }
    const Transfer copy = {COPY, SURFACE_B, SURFACE_B, XY(from, 0), XY(to, 0), SIZE(12, 1), 0, 0};
    put_transfer(state, &copy);
    run(state);
    assert(memcmp(row, expected, 16) == 0);
    gfx2_free(state);
}

static void copy_overlap_order(void)
{
    static const uint8_t up[16] = {0, 1, 2, 3, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
    static const uint8_t down[16] = {4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 12, 13, 14, 15};
    overlap_row(0, 4, up);
    overlap_row(4, 0, down);
}

/* Overlapping rows of one surface move whole too: two rows down, then two rows up. */
static void copy_overlap_rows(void)
{
    for (uint32_t down = 0; down < 2; down++) {
        uint8_t *state = run_machine();
        uint8_t *expected = vram_copy(state);
        uint32_t from = down ? 0 : 2;
        uint32_t to = down ? 2 : 0;
        memmove(expected + BASE_A + to * SIDE, expected + BASE_A + from * SIDE, 8 * SIDE);
        const Transfer copy = {COPY, SURFACE_A, SURFACE_A, XY(0, from), XY(0, to),
                               SIZE(SIDE, 8), 0, 0};
        put_transfer(state, &copy);
        run(state);
        assert(memcmp(gfx2_vram(state), expected, GFX2_MIN_VRAM) == 0);
        free(expected);
        gfx2_free(state);
    }
}

/* The byte a FILL of 0F in the mode leaves over 3C. */
static uint8_t filled(uint32_t mode)
{
    uint8_t *state = run_machine();
    memset(gfx2_vram(state) + BASE_B, 0x3c, SURFACE_BYTES);
    const Transfer fill = {FILL, 0, SURFACE_B, 0, XY(8, 8), SIZE(16, 16), 0x0f, mode};
    put_transfer(state, &fill);
    run(state);
    const uint8_t *surface = gfx2_vram(state) + BASE_B;
    uint8_t byte = surface[8 * SIDE + 8];
    assert(surface[23 * SIDE + 23] == byte);
    assert(surface[8 * SIDE + 7] == 0x3c && surface[24 * SIDE + 8] == 0x3c);
    gfx2_free(state);
    return byte;
}

static void key_and_logic(void)
{
    /* KEY with COLOR 7: the destination keeps its byte under each source byte of 7. */
    uint8_t *state = run_machine();
    uint8_t *vram = gfx2_vram(state);
    for (uint32_t index = 0; index < SURFACE_BYTES; index += 3) {
        vram[BASE_A + index] = 7;
    }
    memset(vram + BASE_B, 0xee, SURFACE_BYTES);
    const Transfer key = {KEY, SURFACE_A, SURFACE_B, 0, 0, SIZE(SIDE, SIDE), 7, 0};
    put_transfer(state, &key);
    run(state);
    for (uint32_t index = 0; index < SURFACE_BYTES; index++) {
        uint8_t source = vram[BASE_A + index];
        assert(vram[BASE_B + index] == (source == 7 ? 0xee : source));
    }
    assert(vram[BASE_B] == 0xee && vram[BASE_B + 1] == pattern(1));
    gfx2_free(state);

    assert(filled(0) == 0x0f);
    assert(filled(1) == 0x33);
    assert(filled(2) == 0x0c);
    assert(filled(3) == 0x3f);
}

/* LOAD to input TRAM, MOVE to map RAM and STORE to a second VRAM surface, in one list. */
static void tram_round_trip(void)
{
    uint8_t *state = run_machine();
    const Transfer load = {LOAD, SURFACE_A, INPUT, 0, 0, SIZE(SIDE, SIDE), 0, 0};
    const Transfer move = {MOVE, INPUT, MAP, 0, 0, SIZE(SIDE, SIDE), 0, 0};
    const Transfer store = {STORE, MAP, SURFACE_B, 0, 0, SIZE(SIDE, SIDE), 0, 0};
    put_transfer_at(state, 0, 32, &load);
    put_transfer_at(state, 1, 33, &move);
    put_transfer_at(state, 2, 34, &store);
    run(state);
    const uint8_t *vram = gfx2_vram(state);
    assert(memcmp(vram + BASE_B, vram + BASE_A, SURFACE_BYTES) == 0);
    assert(memcmp(gfx2_tram_input(state), vram + BASE_A, SURFACE_BYTES) == 0);
    assert(memcmp(gfx2_tram_map(state), vram + BASE_A, SURFACE_BYTES) == 0);
    assert(vram[BASE_B + 100] == pattern(100));
    /* Nothing past the 4,096 bytes, and neither output buffer. */
    assert(gfx2_tram_input(state)[SURFACE_BYTES] == 0 && gfx2_tram_map(state)[SURFACE_BYTES] == 0);
    assert(gfx2_tram_output(state, 0)[0] == 0 && gfx2_tram_output(state, 1)[0] == 0);
    gfx2_free(state);
}

/* COPY A to B, FILL A, COPY B to C: each command sees what the one before it left. */
static void sequential_order(void)
{
    uint8_t *state = run_machine();
    const Transfer first = {COPY, SURFACE_A, SURFACE_B, 0, 0, SIZE(SIDE, SIDE), 0, 0};
    const Transfer fill = {FILL, 0, SURFACE_A, 0, 0, SIZE(SIDE, SIDE), 0x99, 0};
    const Transfer second = {COPY, SURFACE_B, SURFACE_C, 0, 0, SIZE(SIDE, SIDE), 0, 0};
    put_transfer_at(state, 0, 32, &first);
    put_transfer_at(state, 1, 33, &fill);
    put_transfer_at(state, 2, 34, &second);
    run(state);
    const uint8_t *vram = gfx2_vram(state);
    for (uint32_t index = 0; index < SURFACE_BYTES; index++) {
        assert(vram[BASE_C + index] == pattern(index));
        assert(vram[BASE_A + index] == 0x99);
    }
    gfx2_free(state);
}

/* A LOOP runs its transfer each time round: three XOR fills leave one. */
static void loop_repeats(void)
{
    uint8_t *state = run_machine();
    const Transfer fill = {FILL, 0, SURFACE_B, 0, 0, SIZE(SIDE, SIDE), 0x5a, 1};
    put_transfer_at(state, 1, 32, &fill);
    gfx2_put_list(state, 0, 0x04000003);
    gfx2_put_list(state, 2, 0x05000000);
    run(state);
    const uint8_t *surface = gfx2_vram(state) + BASE_B;
    assert(surface[0] == 0x5a && surface[SURFACE_BYTES - 1] == 0x5a);
    gfx2_free(state);
}

/* A transfer SKIPZ skips moves nothing, and one it does not skip runs. */
static void skipz_skips_effect(void)
{
    for (uint32_t bit = 0; bit < 2; bit++) {
        uint8_t *state = run_machine();
        const Transfer fill = {FILL, 0, SURFACE_B, 0, 0, SIZE(SIDE, SIDE), 0x5a, 0};
        put_transfer_at(state, 1, 32, &fill);
        gfx2_put_list(state, 0, 0x06000021);
        gfx2_put_slot(state, 33, 3, bit);
        run(state);
        assert(gfx2_vram(state)[BASE_B] == (bit ? 0x5a : 0));
        gfx2_free(state);
    }
}

void test_gfx2_transfer_run(void)
{
    copy_bytes();
    copy_overlap_order();
    copy_overlap_rows();
    key_and_logic();
    tram_round_trip();
    sequential_order();
    loop_repeats();
    skipz_skips_effect();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
