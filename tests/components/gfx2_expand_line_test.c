/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_transfer_test.h"

#include <string.h>

/* EXPAND and LINE through COMMIT and a frame: the cost, the bytes written and the refusals. The
 * descriptor is slot 32 and the list is the transfer, then END, which costs 1. */

#define COMMIT_COST 0x318
#define FRAME_COST 0x328
enum { DESCRIPTOR = 5, TRANSFER = 7 };
enum { VRAM_A = 1, VRAM_B, BITS, INPUT, FRONT, SMALL, BITS_OVER_B, BITS_INPUT };

#define BASE_B UINT32_C(0x00310000)
#define BASE_BITS UINT32_C(0x00320000)
#define BASE_SMALL UINT32_C(0x00330000)
#define SURFACE_BITS UINT32_C(0x80000000)       /* Format 0, 1 bpp, in VRAM. */
#define SURFACE_BITS_INPUT UINT32_C(0x80000010) /* Format 0 in input TRAM. */
#define END_XY_WORD 9
#define BACKGROUND(value) ((uint32_t)(value) << 8)
#define TRANSPARENT UINT32_C(0x10000)
/* XY for negative coordinates, each masked to its half-word. */
#define SXY(x, y) (((uint32_t)(y) & 0xffffu) << 16 | ((uint32_t)(x) & 0xffffu))

/* Slots 1 and 2 are 64 x 64 8 bpp VRAM surfaces and 3 a 64 x 64 1 bpp one with STRIDE 8. Slot 4
 * is 8 bpp input TRAM, 5 the raster front page, 6 a 16 x 16 8 bpp surface, 7 a 1 bpp surface over
 * slot 2's bytes and 8 a 1 bpp surface in input TRAM. */
static uint8_t *expand_machine(void)
{
    uint8_t *state = gfx2_machine();
    put_frame(state);
    put_surface(state, VRAM_A, 0x00300000, SIZE(64, 64), 64, SURFACE_VRAM);
    put_surface(state, VRAM_B, BASE_B, SIZE(64, 64), 64, SURFACE_VRAM);
    put_surface(state, BITS, BASE_BITS, SIZE(64, 64), 8, SURFACE_BITS);
    put_surface(state, INPUT, 0, SIZE(64, 64), 64, SURFACE_INPUT);
    put_surface(state, FRONT, 0, SIZE(640, 480), 640, SURFACE_ROLE(3));
    put_surface(state, SMALL, BASE_SMALL, SIZE(16, 16), 16, SURFACE_VRAM);
    put_surface(state, BITS_OVER_B, BASE_B, SIZE(64, 64), 8, SURFACE_BITS);
    put_surface(state, BITS_INPUT, 0, SIZE(64, 64), 8, SURFACE_BITS_INPUT);
    return state;
}

/* The machine with the transfer in slot 32 and, for a line, its END_XY. */
static uint8_t *with_transfer(const Transfer *transfer, uint32_t end_xy)
{
    uint8_t *state = expand_machine();
    put_transfer(state, transfer);
    gfx2_put_slot(state, 32, END_XY_WORD, end_xy);
    return state;
}

static uint32_t result_of(const Transfer *transfer, uint32_t end_xy)
{
    uint8_t *state = with_transfer(transfer, end_xy);
    uint32_t result = gfx2_commit(state);
    gfx2_free(state);
    return result;
}

static uint32_t cost_of(const Transfer *transfer, uint32_t end_xy)
{
    uint8_t *state = with_transfer(transfer, end_xy);
    assert(gfx2_commit(state) == 0);
    uint32_t cost = gfx2_reg(state, COMMIT_COST);
    gfx2_free(state);
    return cost;
}

/* Commits and runs the frame, whose cost must be the committed one. */
static void run(uint8_t *state)
{
    assert(gfx2_commit(state) == 0);
    uint32_t cost = gfx2_reg(state, COMMIT_COST);
    gfx2_run_frame(state);
    assert(gfx2_reg(state, 0x320) == 1 && gfx2_reg(state, FRAME_COST) == cost);
    assert(cons32_devices_valid(state) == 1);
}

/* 64 + 4,096 + END, the command's 1 + 32 + 8 x 16 + 2 x (128 + 16), and 32 + 256 bytes. From
 * column 3 each source row spans 3 bytes, two transfers, and 48 source bytes. */
static void expand_cost(void)
{
    Transfer expand = {EXPAND, BITS, VRAM_B, 0, 0, SIZE(16, 16), 9, 0};
    assert(cost_of(&expand, 0) == 4646);
    expand.src_xy = XY(3, 0);
    assert(cost_of(&expand, 0) == 4680);
}

/* The eight destination bytes of an 8 x 1 EXPAND from source bytes A5 FF, over 77s. */
static void expand_row(uint32_t src_xy, uint32_t mode, const uint8_t expected[8])
{
    const Transfer expand = {EXPAND, BITS, VRAM_B, src_xy, 0, SIZE(8, 1), 9, mode};
    uint8_t *state = with_transfer(&expand, 0);
    uint8_t *vram = gfx2_vram(state);
    vram[BASE_BITS] = 0xa5;
    vram[BASE_BITS + 1] = 0xff;
    memset(vram + BASE_B, 0x77, 64 * 2);
    run(state);
    assert(memcmp(vram + BASE_B, expected, 8) == 0);
    for (uint32_t index = 8; index < 64 * 2; index++) {
        assert(vram[BASE_B + index] == 0x77);
    }
    gfx2_free(state);
}

static void expand_bits(void)
{
    static const uint8_t opaque[8] = {9, 2, 9, 2, 2, 9, 2, 9};
    expand_row(0, BACKGROUND(2), opaque);
    static const uint8_t transparent[8] = {9, 0x77, 9, 0x77, 0x77, 9, 0x77, 9};
    expand_row(0, BACKGROUND(2) | TRANSPARENT, transparent);
    /* Bit 3 of A5, from the most significant, is clear: 0 0 1 0 1, then FF. */
    static const uint8_t shifted[8] = {2, 2, 9, 2, 9, 9, 9, 9};
    expand_row(XY(3, 0), BACKGROUND(2), shifted);
    /* XOR with 77: 9 ^ 77 = 7E, and the clear bits stay. */
    static const uint8_t xor[8] = {0x7e, 0x77, 0x7e, 0x77, 0x77, 0x7e, 0x77, 0x7e};
    expand_row(0, 1 | TRANSPARENT, xor);
}

static void expand_refusals(void)
{
    Transfer expand = {EXPAND, VRAM_A, VRAM_B, 0, 0, SIZE(16, 16), 9, 0};
    assert(result_of(&expand, 0) == TRANSFER);
    expand.source = BITS_INPUT;
    assert(result_of(&expand, 0) == TRANSFER);
    expand.source = BITS;
    expand.destination = INPUT;
    assert(result_of(&expand, 0) == TRANSFER);
    expand.destination = FRONT;
    assert(result_of(&expand, 0) == TRANSFER);
    /* Over the same bytes, at strides 8 and 64 or equal ones (ruling T5). */
    expand.source = BITS_OVER_B;
    expand.destination = VRAM_B;
    assert(result_of(&expand, 0) == TRANSFER);
    expand.source = expand.destination = BITS;
    assert(result_of(&expand, 0) == TRANSFER);
    /* The source's 16 rows end at byte 122 of slot 2, and a destination from row 2 starts at
     * byte 128. */
    expand.source = BITS_OVER_B;
    expand.destination = VRAM_B;
    expand.dst_xy = XY(0, 2);
    assert(result_of(&expand, 0) == 0);
    expand.dst_xy = XY(0, 1);
    assert(result_of(&expand, 0) == TRANSFER);
    /* END_XY belongs to LINE (ruling T6), and the source must be a surface. */
    expand.dst_xy = 0;
    expand.source = BITS;
    assert(result_of(&expand, 1) == DESCRIPTOR);
    expand.source = 0;
    assert(result_of(&expand, 0) == DESCRIPTOR);
}

/* Ten drawn pixels: 1 + 32 + 2 x 10, and 10 bytes; in XOR 1 + 32 + 4 x 10 and 20 bytes. Two of
 * the six steps from (-2, -2) fall outside: 1 + 32 + 2 + 2 x 4. A line whose box misses the
 * surface takes no steps and costs 1. */
static void line_cost(void)
{
    Transfer line = {LINE, 0, SMALL, 0, 0, 0, 9, 0};
    assert(cost_of(&line, XY(9, 0)) == 4216);
    line.mode = 1;
    assert(cost_of(&line, XY(9, 0)) == 4237);
    line.mode = 0;
    line.dst_xy = SXY(-2, -2);
    assert(cost_of(&line, XY(3, 3)) == 4205);
    line.dst_xy = XY(20, 0);
    assert(cost_of(&line, XY(30, 0)) == 4162);
}

/* The 16 x 16 surface after the line, with the expected pixels set to 9 over zeros. */
static void line_writes(uint32_t start, uint32_t end, const uint32_t *pixels, uint32_t count)
{
    const Transfer line = {LINE, 0, SMALL, 0, start, 0, 9, 0};
    uint8_t *state = with_transfer(&line, end);
    uint8_t expected[16 * 16 + 64] = {0};
    for (uint32_t index = 0; index < count; index++) {
        expected[pixels[index]] = 9;
    }
    run(state);
    assert(memcmp(gfx2_vram(state) + BASE_SMALL, expected, sizeof expected) == 0);
    gfx2_free(state);
}

static void line_pixels(void)
{
    static const uint32_t row[10] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
    line_writes(0, XY(9, 0), row, 10);
    static const uint32_t diagonal[4] = {0, 17, 34, 51};
    line_writes(SXY(-2, -2), XY(3, 3), diagonal, 4);
}

static void line_refusals(void)
{
    Transfer line = {LINE, 0, SMALL, 0, 0, 0, 9, 0};
    assert(result_of(&line, XY(9, 0)) == 0);
    line.source = VRAM_A;
    assert(result_of(&line, XY(9, 0)) == DESCRIPTOR);
    line.source = 0;
    line.src_xy = XY(1, 0);
    assert(result_of(&line, XY(9, 0)) == DESCRIPTOR);
    line.src_xy = 0;
    line.size = SIZE(16, 16);
    assert(result_of(&line, XY(9, 0)) == DESCRIPTOR);
    line.size = 0;
    line.destination = INPUT;
    assert(result_of(&line, XY(9, 0)) == TRANSFER);
    line.destination = FRONT;
    assert(result_of(&line, XY(9, 0)) == TRANSFER);
}

/* Operands ending on VRAM's last byte stay inside the minimum-size array, which ASan bounds: a
 * 1 bpp row in the last 8 bytes expanded into slot 2, and a line along the last row of a 16 x 16
 * surface in the last 256 bytes. */
static void vram_end(void)
{
    uint8_t *state = expand_machine();
    put_surface(state, BITS, GFX2_MIN_VRAM - 8, SIZE(64, 1), 8, SURFACE_BITS);
    put_surface(state, SMALL, GFX2_MIN_VRAM - 256, SIZE(16, 16), 16, SURFACE_VRAM);
    const Transfer expand = {EXPAND, BITS, VRAM_B, XY(5, 0), 0, SIZE(64, 1), 9, BACKGROUND(2)};
    put_transfer_at(state, 0, 32, &expand);
    const Transfer line = {LINE, 0, SMALL, 0, XY(0, 15), 0, 9, 0};
    put_transfer_at(state, 1, 33, &line);
    gfx2_put_slot(state, 33, END_XY_WORD, XY(15, 15));
    uint8_t *vram = gfx2_vram(state);
    vram[GFX2_MIN_VRAM - 1] = 0x01;
    run(state);
    /* Bit 63, the last, is the only set one: the 59th column from bit 5. */
    assert(vram[BASE_B + 57] == 2 && vram[BASE_B + 58] == 9);
    for (uint32_t index = 0; index < 16; index++) {
        assert(vram[GFX2_MIN_VRAM - 16 + index] == 9);
    }
    gfx2_free(state);
}

void test_gfx2_expand_line(void)
{
    expand_cost();
    expand_bits();
    expand_refusals();
    line_cost();
    line_pixels();
    line_refusals();
    vram_end();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
