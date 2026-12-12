/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_draw_test.h"

#include "../../hardware/devices/gfx2_pp.h"

/* The rectangle runner (pixel-processor ISA v1, §Lanes and groups, §Lane state; command-list ISA
 * v1, §Dispatch and row tables; rulings D8 and D11). Each case runs a frame over the 16 x 8
 * target of the draw suites and reads the target, which the band store filled from the band
 * buffer. The program under test is at slot 36. */

#define NOPF UINT32_C(0)
#define NOPA UINT32_C(0)
#define DSTF(rd) GFX2_FETCH(GFX2_FOP_DST, rd, 0, 0, 0, 0, 0)
#define LDI(rd, imm) GFX2_ALUI(GFX2_AOP_LDI, rd, 0, imm)
#define LDU(rd, u) GFX2_ALUI(GFX2_AOP_LDU, rd, 0, u)
#define OUT(ra) GFX2_ALU(GFX2_AOP_OUT, 0, ra, 0)
#define PROG36(words) (UINT32_C(0x11000024) | ((uint32_t)(words) - 1) << 8)
#define UNI(u) (UINT32_C(0x12010000) | (uint32_t)(u))
#define ROWTAB_S2 UINT32_C(0x14010102)
#define DRAWD40 UINT32_C(0x21000028)
#define FULL SIZE(16, 8)
#define TABLE 7
#define FILL 0xee

static DrawSet set;

/* A machine holding the set, with both band buffers and the target's bytes filled. */
static uint8_t *run_machine(uint8_t fill)
{
    uint8_t *state = gfx2_machine();
    draw_set_put(&set, state);
    memset(gfx2_tram_output(state, 0), fill, 2 * GFX2_MIN_OUTPUT);
    memset(gfx2_vram(state) + TARGET_BASE, 0x99, 16 * 8);
    return state;
}

/* Commits and runs the frame; the frame's cost must be the pre-pass's. */
static void run_frame(uint8_t *state)
{
    assert(gfx2_commit(state) == 0);
    uint32_t committed = gfx2_reg(state, COMMIT_COST);
    gfx2_run_frame(state);
    assert(gfx2_reg(state, FRAME_COST) == committed);
    assert(cons32_devices_valid(state) == 1);
}

static uint8_t pixel(uint8_t *state, uint32_t x, uint32_t y)
{
    return gfx2_vram(state)[TARGET_BASE + 16 * y + x];
}

/* PROG at slot 36 of the given words, BANDS h, a full DRAW, ENDB, END. */
static void set_program(const uint32_t *words, uint32_t count, uint32_t height)
{
    draw_set_reset(&set);
    draw_set_program(&set, 36, words, count);
    const uint32_t list[] = {PROG36(count), BANDS1, height, DRAW, 0, FULL, ENDB, 0};
    draw_set_list(&set, list, 8);
}

/* Runs the program over the whole target in bands of height rows, from buffers of fill; every
 * pixel must be value. */
static void expect_band(const uint32_t *words, uint32_t count, uint32_t height, uint8_t fill,
                        uint8_t value)
{
    set_program(words, count, height);
    uint8_t *state = run_machine(fill);
    run_frame(state);
    for (uint32_t i = 0; i < 128; i++) {
        assert(pixel(state, i % 16, i / 16) == value);
    }
    gfx2_free(state);
}

/* The same in one band and in bands of 3, 3 and 2 rows. */
static void expect_all(const uint32_t *words, uint32_t count, uint8_t fill, uint8_t value)
{
    expect_band(words, count, 8, fill, value);
    expect_band(words, count, 3, fill, value);
}

static void run_backdrop(void)
{
    draw_set_reset(&set);
    const uint32_t list[] = {PROG_BACKDROP, BANDS1, 8, DRAW, 0, FULL, ENDB, 0};
    draw_set_list(&set, list, 8);
    uint8_t *state = run_machine(FILL);
    run_frame(state);
    for (uint32_t i = 0; i < 128; i++) {
        assert(pixel(state, i % 16, i / 16) == 7);
        assert(gfx2_tram_output(state, 0)[i] == 7);
    }
    /* Nothing past the target's rows, and nothing in the other buffer. */
    assert(gfx2_tram_output(state, 0)[128] == FILL && gfx2_tram_output(state, 1)[0] == FILL);
    gfx2_free(state);
}

/* A draw over rows 1-2, clipped to columns [x0, x1). The bands here use each buffer once: a
 * band's buffer is not cleared, so a later band of the same buffer would store what an earlier
 * one drew. */
static void clip_case(uint32_t height, uint32_t xy, uint32_t size, uint32_t x0, uint32_t x1)
{
    draw_set_reset(&set);
    const uint32_t list[] = {PROG_BACKDROP, BANDS1, height, DRAW, xy, size, ENDB, 0};
    draw_set_list(&set, list, 8);
    uint8_t *state = run_machine(FILL);
    run_frame(state);
    for (uint32_t i = 0; i < 128; i++) {
        uint32_t x = i % 16, y = i / 16;
        bool inside = x >= x0 && x < x1 && y >= 1 && y < 3;
        assert(pixel(state, x, y) == (inside ? 7 : FILL));
    }
    gfx2_free(state);
}

static void run_clip(void)
{
    clip_case(8, XY(3, 1), SIZE(6, 2), 3, 9);
    clip_case(4, XY(3, 1), SIZE(6, 2), 3, 9);
    clip_case(8, XY(0xfffb, 1), SIZE(10, 2), 0, 5);
    clip_case(8, XY(13, 1), SIZE(4096, 2), 13, 16);
}

/* LDX R0; LDY R1; SHL R1, R1, 4; OR R0, R0, R1; OUT R0. */
static void run_coordinates(void)
{
    const uint32_t words[] = {NOPF, GFX2_ALU(GFX2_AOP_LDX, 0, 0, 0),
                              NOPF, GFX2_ALU(GFX2_AOP_LDY, 1, 0, 0),
                              NOPF, GFX2_ALUI(GFX2_AOP_SHL, 1, 1, 4),
                              NOPF, GFX2_ALU(GFX2_AOP_OR, 0, 0, 1),
                              NOPF, OUT(0)};
    for (uint32_t height = 3; height <= 8; height += 5) {
        set_program(words, 5, height);
        uint8_t *state = run_machine(FILL);
        run_frame(state);
        for (uint32_t i = 0; i < 128; i++) {
            assert(pixel(state, i % 16, i / 16) == 16 * (i / 16) + i % 16);
        }
        gfx2_free(state);
    }
}

/* OUT R1 before LDI R1, 9: a register that survived a pixel would show as 9. */
static void run_registers_zero(void)
{
    const uint32_t words[] = {NOPF, OUT(1), NOPF, LDI(1, 9)};
    expect_all(words, 2, FILL, 0);
}

static void run_out_order(void)
{
    const uint32_t clear_p = GFX2_ALUI(GFX2_AOP_CMPEQ, 0, 7, 1); /* R7 is 0: P clears. */
    const uint32_t two[] = {NOPF, LDI(0, 1), NOPF, OUT(0), NOPF, LDI(0, 2), NOPF, OUT(0)};
    expect_all(two, 4, FILL, 2);
    const uint32_t first[] = {NOPF, LDI(0, 1), NOPF, OUT(0), NOPF, clear_p,
                              NOPF, LDI(0, 2), NOPF, OUT(0)};
    expect_all(first, 5, FILL, 1);
    const uint32_t neither[] = {NOPF, clear_p, NOPF, LDI(0, 1), NOPF, OUT(0),
                                NOPF, LDI(0, 2), NOPF, OUT(0)};
    expect_all(neither, 5, FILL, FILL);
    /* A fetch between them leaves P clear. */
    const uint32_t fetched[] = {NOPF, clear_p, DSTF(0), OUT(0)};
    expect_all(fetched, 2, FILL, FILL);
}

/* DST reads the byte before the run, whatever the run has gathered (ruling D8). The band buffer
 * is not cleared between bands, so the adding program runs in bands that use each buffer once. */
static void run_dst(void)
{
    const uint32_t add[] = {DSTF(0), GFX2_ALUI(GFX2_AOP_ADD, 0, 0, 1), NOPF, OUT(0)};
    expect_band(add, 2, 8, 0x10, 0x11);
    expect_band(add, 2, 4, 0x10, 0x11);
    const uint32_t after[] = {NOPF, LDI(1, 9), NOPF, OUT(1), DSTF(0), NOPA, NOPF, OUT(0)};
    expect_all(after, 4, 0x10, 0x10);
    /* A second draw sees what the first wrote. */
    draw_set_reset(&set);
    draw_set_program(&set, 36, add, 2);
    const uint32_t list[] = {PROG36(2), BANDS1, 8, DRAW, 0, FULL, DRAW, XY(4, 0), FULL, ENDB, 0};
    draw_set_list(&set, list, 11);
    uint8_t *state = run_machine(0x10);
    run_frame(state);
    assert(pixel(state, 3, 7) == 0x11 && pixel(state, 4, 0) == 0x12 && pixel(state, 15, 7) == 0x12);
    gfx2_free(state);
}

/* The table surface of slot 7, an input-TRAM surface, with its words in input TRAM. */
static void put_table(uint8_t *state, uint32_t base, uint32_t stride, uint32_t words)
{
    for (uint32_t i = 0; i < 4 * words; i++) {
        gfx2_le_put(gfx2_tram_input(state) + base + stride * (i / words) + 4 * (i % words), i + 1);
    }
}

/* SURF S2, ROWTAB from U0 with one word a row, U0 = 9, LDU R0, U0 / OUT R0 over the target. */
static void rowtab_set(uint32_t base, uint32_t height)
{
    const uint32_t words[] = {NOPF, LDU(0, 0), NOPF, OUT(0)};
    draw_set_reset(&set);
    draw_set_program(&set, 36, words, 2);
    draw_set_surface(&set, TABLE, base, SIZE(4, 4), 4, SURFACE_INPUT);
    const uint32_t list[] = {SURF(2, TABLE), ROWTAB_S2, 0, UNI(0), 9, PROG36(2),
                             BANDS1, height, DRAW, 0, FULL, ENDB, 0};
    draw_set_list(&set, list, 13);
}

static void expect_rowtab(uint8_t *state)
{
    for (uint32_t i = 0; i < 128; i++) {
        assert(pixel(state, i % 16, i / 16) == (i / 16 < 4 ? i / 16 + 1 : 9));
    }
}

static void run_rowtab(void)
{
    /* The row is the target row, whatever the band. */
    for (uint32_t height = 3; height <= 8; height += 5) {
        rowtab_set(0x100, height);
        uint8_t *state = run_machine(FILL);
        put_table(state, 0x100, 4, 1);
        run_frame(state);
        expect_rowtab(state);
        gfx2_free(state);
    }

    /* An effect walk leaves the CP's own U0 at 9. */
    rowtab_set(0x100, 8);
    uint8_t *state = run_machine(FILL);
    put_table(state, 0x100, 4, 1);
    Gfx2Cp cp;
    uint32_t index;
    gfx2_cp_reset(&cp, draw_set_bytes(&set));
    cp.memory = state;
    assert(gfx2_walk(&cp, state, &index) == 0);
    expect_rowtab(state);
    assert(cp.uniform[0] == 9);
    gfx2_free(state);
}

/* Two words a row into U1 and U2, at an odd base with a stride of 9 (ruling D11): rows 0-3 hold
 * the sum of their two words, and rows 4-7 the sum of U1 and U2. */
static void run_rowtab_unaligned(void)
{
    const uint32_t words[] = {NOPF, LDU(0, 1), NOPF, LDU(1, 2),
                              NOPF, GFX2_ALU(GFX2_AOP_ADD, 0, 0, 1), NOPF, OUT(0)};
    draw_set_reset(&set);
    draw_set_program(&set, 36, words, 4);
    draw_set_surface(&set, TABLE, 0x201, SIZE(8, 4), 9, SURFACE_INPUT);
    const uint32_t list[] = {SURF(2, TABLE), ROWTAB_S2, 0x00000101, UNI(1), 0x20, UNI(2), 0x40,
                             PROG36(4), BANDS1, 8, DRAW, 0, FULL, ENDB, 0};
    draw_set_list(&set, list, 15);
    uint8_t *state = run_machine(FILL);
    put_table(state, 0x201, 9, 2);
    run_frame(state);
    for (uint32_t i = 0; i < 128; i++) {
        uint32_t y = i / 16;
        assert(pixel(state, i % 16, y) == (y < 4 ? 4 * y + 3 : 0x60));
    }
    gfx2_free(state);
}

/* The table's last word ends on the last byte of input TRAM. */
static void run_rowtab_last_byte(void)
{
    rowtab_set(GFX2_MIN_INPUT - 16, 8);
    uint8_t *state = run_machine(FILL);
    put_table(state, GFX2_MIN_INPUT - 16, 4, 1);
    run_frame(state);
    expect_rowtab(state);
    gfx2_free(state);
}

/* A 1,024 x 64 target in two bands of 32 rows: each band fills its whole buffer, last byte
 * included. */
static void run_band_last_byte(void)
{
    draw_set_reset(&set);
    draw_set_surface(&set, 1, 0x00400000, SIZE(1024, 64), 1024, SURFACE_VRAM);
    const uint32_t list[] = {PROG_BACKDROP, BANDS1, 32, DRAW, 0, SIZE(1024, 64), ENDB, 0};
    draw_set_list(&set, list, 8);
    uint8_t *state = run_machine(FILL);
    run_frame(state);
    for (uint32_t i = 0; i < 2 * GFX2_MIN_OUTPUT; i++) {
        assert(gfx2_vram(state)[0x00400000 + i] == 7);
        assert(gfx2_tram_output(state, 0)[i] == 7);
    }
    gfx2_free(state);
}

/* DRAWD of the sprite at slot 40, X 4 and Y 2, one tile: the box [4, 12) x [2, 8). Pixels see
 * the sprite's U24, loaded before they run, and a row table over U24 wins for its rows (ruling
 * D11). The CP keeps the sprite's word. */
static void run_drawd(void)
{
    const uint32_t words[] = {NOPF, LDU(0, 24), NOPF, OUT(0)};
    static const uint32_t sprite[4] = {0x00020004, 0, 0x00000001, 0x00000201};
    draw_set_reset(&set);
    draw_set_program(&set, 36, words, 2);
    memcpy(set.slot[40], sprite, sizeof sprite);
    draw_set_surface(&set, TABLE, 0x100, SIZE(4, 4), 4, SURFACE_INPUT);
    const uint32_t list[] = {SURF(2, TABLE), ROWTAB_S2, 24, UNI(24), 9, PROG36(2),
                             BANDS1, 8, DRAWD40, ENDB, 0};
    draw_set_list(&set, list, 11);
    uint8_t *state = run_machine(FILL);
    put_table(state, 0x100, 4, 1);
    Gfx2Cp cp;
    uint32_t index;
    gfx2_cp_reset(&cp, draw_set_bytes(&set));
    cp.memory = state;
    assert(gfx2_walk(&cp, state, &index) == 0);
    for (uint32_t i = 0; i < 128; i++) {
        uint32_t x = i % 16, y = i / 16;
        uint8_t expected = FILL;
        if (x >= 4 && x < 12 && y >= 2) {
            expected = y < 4 ? (uint8_t)(y + 1) : 4;
        }
        assert(pixel(state, x, y) == expected);
    }
    assert(cp.uniform[24] == 0x00020004);
    gfx2_free(state);

    /* A disabled sprite draws nothing. */
    set.slot[40][3] = 0x00000200;
    state = run_machine(FILL);
    run_frame(state);
    for (uint32_t i = 0; i < 128; i++) {
        assert(pixel(state, i % 16, i / 16) == FILL);
    }
    gfx2_free(state);
}

void test_gfx2_pp_run(void)
{
    run_backdrop();
    run_clip();
    run_coordinates();
    run_registers_zero();
    run_out_order();
    run_dst();
    run_rowtab();
    run_rowtab_unaligned();
    run_rowtab_last_byte();
    run_band_last_byte();
    run_drawd();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
