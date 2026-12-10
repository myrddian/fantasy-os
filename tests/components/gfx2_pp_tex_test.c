/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_draw_test.h"

#include "../../hardware/devices/gfx2_pp.h"

/* TEX and its three coordinate modes (pixel-processor ISA v1, §Coordinates, §Affine
 * accumulators, §TEX, §Residency). S0 is bound to slot 2, an input-TRAM surface that is 8 x 8 at
 * BASE 0 with STRIDE 8 unless a case says otherwise, whose byte at (x, y) is 8 x y + x. Each
 * case draws the 16 x 8 target with a program at slot 36 and reads the target. */

#define TEXELS 2
#define WORD3_8BPP UINT32_C(0x80000013)
#define WORD3_4BPP UINT32_C(0x80000012)
#define WRAP UINT32_C(0x00000100)
#define NOPF UINT32_C(0)
#define NOPA UINT32_C(0)
#define TEX(cm, ru, rv) GFX2_FETCH(GFX2_FOP_TEX, 0, cm, 0, 0, ru, rv)
#define OUT(ra) GFX2_ALU(GFX2_AOP_OUT, 0, ra, 0)
#define PROG36(words) (UINT32_C(0x11000024) | ((uint32_t)(words) - 1) << 8)
#define UNI(u) (UINT32_C(0x12010000) | (uint32_t)(u))
#define FULL SIZE(16, 8)
#define OFF XY(16, 0) /* A draw wholly right of the target. */
#define FILL 0xee

static DrawSet set;

/* TEX R0, S0 / NOP, then NOP / OUT R0, in the given mode. */
static void put_tex_program(uint32_t cm)
{
    const uint32_t words[] = {TEX(cm, 0, 0), NOPA, NOPF, OUT(0)};
    draw_set_program(&set, 36, words, 2);
}

/* SURF S0, UNI U u = value, PROG, BANDS of 8 rows, a DRAW at xy, ENDB, END. */
static void put_list(uint32_t count, uint32_t u, uint32_t value, uint32_t xy)
{
    const uint32_t list[] = {SURF(0, TEXELS), UNI(u), value, PROG36(count), BANDS1, 8,
                             DRAW, xy, FULL, ENDB, 0};
    draw_set_list(&set, list, 11);
}

/* The set of a TEX program in mode cm over the 8 x 8 surface, with uniform u set. */
static void tex_set(uint32_t cm, uint32_t word3, uint32_t u, uint32_t value)
{
    draw_set_reset(&set);
    draw_set_surface(&set, TEXELS, 0, SIZE(8, 8), 8, word3);
    put_tex_program(cm);
    put_list(2, u, value, 0);
}

/* A machine holding the set, with input TRAM and both band buffers filled with FILL and the
 * surface's 64 bytes at base holding 8 x y + x. */
static uint8_t *tex_machine(uint32_t base)
{
    uint8_t *state = gfx2_machine();
    draw_set_put(&set, state);
    memset(gfx2_tram_input(state), FILL, GFX2_MIN_INPUT + GFX2_MIN_MAP + 2 * GFX2_MIN_OUTPUT);
    for (uint32_t i = 0; i < 64; i++) {
        gfx2_tram_input(state)[base + i] = (uint8_t)i;
    }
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

static uint8_t *tex_run(uint32_t cm, uint32_t word3, uint32_t u, uint32_t value)
{
    tex_set(cm, word3, u, value);
    uint8_t *state = tex_machine(0);
    run_frame(state);
    return state;
}

static void tex_lin(void)
{
    uint8_t *state = tex_run(GFX2_CM_LIN, WORD3_8BPP, 0, 0);
    for (uint32_t i = 0; i < 128; i++) {
        uint32_t x = i % 16, y = i / 16;
        assert(pixel(state, x, y) == (x < 8 ? 8 * y + x : 0));
    }
    gfx2_free(state);

    state = tex_run(GFX2_CM_LIN, WORD3_8BPP | WRAP, 0, 0);
    for (uint32_t i = 0; i < 128; i++) {
        assert(pixel(state, i % 16, i / 16) == 8 * (i / 16) + i % 8);
    }
    gfx2_free(state);

    /* SCROLL: X 3 and Y 2. Row 6 is past the surface, and with wrap it is row 0. */
    state = tex_run(GFX2_CM_LIN, WORD3_8BPP, GFX2_U_SCROLL, 0x00020003);
    assert(pixel(state, 0, 0) == 19 && pixel(state, 4, 5) == 63);
    assert(pixel(state, 5, 0) == 0 && pixel(state, 0, 6) == 0);
    gfx2_free(state);
    state = tex_run(GFX2_CM_LIN, WORD3_8BPP | WRAP, GFX2_U_SCROLL, 0x00020003);
    assert(pixel(state, 0, 0) == 19 && pixel(state, 5, 0) == 16 && pixel(state, 0, 6) == 3);
    gfx2_free(state);
}

/* A 4 bpp surface: the low nibble for an even column and the high one for an odd column. */
static void tex_4bpp(void)
{
    tex_set(GFX2_CM_LIN, WORD3_4BPP, 0, 0);
    uint8_t *state = tex_machine(0);
    gfx2_tram_input(state)[0] = 0xa5;
    gfx2_tram_input(state)[8 + 3] = 0xc7;
    run_frame(state);
    assert(pixel(state, 0, 0) == 0x5 && pixel(state, 1, 0) == 0xa);
    assert(pixel(state, 6, 1) == 0x7 && pixel(state, 7, 1) == 0xc && pixel(state, 8, 1) == 0);
    gfx2_free(state);
}

/* R1 from x by the first words, R2 = y, then TEX R0, S0 with REG R1, R2 / NOP and NOP / OUT. */
static uint8_t *reg_run(uint32_t first, uint32_t second, uint32_t word3)
{
    const uint32_t words[] = {NOPF, GFX2_ALU(GFX2_AOP_LDX, 3, 0, 0),
                              NOPF, first,
                              NOPF, second,
                              NOPF, GFX2_ALU(GFX2_AOP_LDY, 2, 0, 0),
                              TEX(GFX2_CM_REG, 1, 2), NOPA,
                              NOPF, OUT(0)};
    draw_set_reset(&set);
    draw_set_surface(&set, TEXELS, 0, SIZE(8, 8), 8, word3);
    draw_set_program(&set, 36, words, 6);
    put_list(6, 0, 0, 0);
    uint8_t *state = tex_machine(0);
    run_frame(state);
    return state;
}

static void tex_reg(void)
{
    /* R1 = 7 - x: the row is mirrored, and from x 8 on the column is negative. */
    const uint32_t seven = GFX2_ALUI(GFX2_AOP_LDI, 1, 0, 7);
    const uint32_t mirror = GFX2_ALU(GFX2_AOP_SUB, 1, 1, 3);
    uint8_t *state = reg_run(seven, mirror, WORD3_8BPP);
    for (uint32_t i = 0; i < 128; i++) {
        uint32_t x = i % 16, y = i / 16;
        assert(pixel(state, x, y) == (x < 8 ? 8 * y + 7 - x : 0));
    }
    gfx2_free(state);

    /* R1 = x - 4. */
    const uint32_t shift = GFX2_ALUI(GFX2_AOP_SUB, 1, 3, 4);
    state = reg_run(shift, NOPA, WORD3_8BPP);
    for (uint32_t i = 0; i < 128; i++) {
        uint32_t x = i % 16, y = i / 16;
        assert(pixel(state, x, y) == (x >= 4 && x < 12 ? 8 * y + x - 4 : 0));
    }
    gfx2_free(state);
    state = reg_run(shift, NOPA, WORD3_8BPP | WRAP);
    for (uint32_t i = 0; i < 128; i++) {
        uint32_t x = i % 16, y = i / 16;
        assert(pixel(state, x, y) == 8 * y + (x + 4) % 8);
    }
    gfx2_free(state);
}

/* The cost of the draw alone: the list's cost less that of the same list with the draw off the
 * target, which costs DRAW_BASE. */
static uint32_t tex_draw_cost(uint32_t cm)
{
    tex_set(cm, WORD3_8BPP, 0, 0);
    uint32_t drawn = draw_set_cost(&set);
    put_list(2, 0, 0, OFF);
    return drawn - draw_set_cost(&set) + 4;
}

static void tex_aff_identity(void)
{
    uint8_t *state = tex_run(GFX2_CM_AFF, WORD3_8BPP, 0, 0);
    for (uint32_t i = 0; i < 128; i++) {
        uint32_t x = i % 16, y = i / 16;
        assert(pixel(state, x, y) == (x < 8 ? 8 * y + x : 0));
    }
    gfx2_free(state);
    assert(tex_draw_cost(GFX2_CM_LIN) == 36);
    assert(tex_draw_cost(GFX2_CM_AFF) == 52);
}

/* AFF with PA and REF_X set. Row 1 is read, where a texel is never 0. */
static uint8_t *scale_run(uint32_t pa, uint32_t ref_x)
{
    tex_set(GFX2_CM_AFF, WORD3_8BPP, GFX2_U_PA, pa);
    const uint32_t list[] = {SURF(0, TEXELS), UNI(GFX2_U_PA), pa, UNI(GFX2_U_REF_X), ref_x,
                             PROG36(2), BANDS1, 8, DRAW, 0, FULL, ENDB, 0};
    draw_set_list(&set, list, 13);
    uint8_t *state = tex_machine(0);
    run_frame(state);
    return state;
}

static void tex_aff_scale(void)
{
    /* sx = 2x + 1. */
    uint8_t *state = scale_run(0x00020000, 0);
    for (uint32_t x = 0; x < 16; x++) {
        assert(pixel(state, x, 1) == (x < 4 ? 8 + 2 * x + 1 : 0));
    }
    gfx2_free(state);

    /* sx = floor((2x + 1) / 4): 0, 0, 1, 1, ... */
    state = scale_run(0x00008000, 0);
    for (uint32_t x = 0; x < 16; x++) {
        assert(pixel(state, x, 1) == 8 + (2 * x + 1) / 4);
    }
    gfx2_free(state);

    /* sx = 7 - x: the floor of a negative numerator is -1 at pixel 8, not 0. */
    state = scale_run(0xffff0000, 0x00080000);
    for (uint32_t x = 0; x < 16; x++) {
        assert(pixel(state, x, 1) == (x < 8 ? 8 + 7 - x : 0));
    }
    gfx2_free(state);
}

/* A wrapping surface whose extent ends on the last byte of input TRAM, with a stride of 8: at
 * 8 bpp it is 5 wide, so three bytes of each row lie between rows, and at 4 bpp it is 5 wide in
 * 3 bytes, so the last row's last nibble is outside the picture. Every texel holds 1 to 7 and
 * every other byte of TRAM holds FILL, so a read outside the rows shows. */
static void last_byte_case(uint32_t cm, bool four)
{
    uint32_t row_bytes = four ? 3 : 5;
    uint32_t base = GFX2_MIN_INPUT - (7 * 8 + row_bytes);
    draw_set_reset(&set);
    draw_set_surface(&set, TEXELS, base, SIZE(5, 8), 8, (four ? WORD3_4BPP : WORD3_8BPP) | WRAP);
    put_tex_program(cm);
    put_list(2, GFX2_U_SCROLL, 0xfffdfffd, 0);
    uint8_t *state = gfx2_machine();
    draw_set_put(&set, state);
    uint8_t *input = gfx2_tram_input(state);
    memset(input, FILL, GFX2_MIN_INPUT + GFX2_MIN_MAP + 2 * GFX2_MIN_OUTPUT);
    for (uint32_t i = 0; i < 40; i++) {
        uint32_t x = i % 5, y = i / 5, value = 1 + (x + y) % 7;
        uint8_t *at = input + base + 8 * y + (four ? x / 2 : x);
        if (!four) {
            *at = (uint8_t)value;
        } else if (x % 2 == 0) {
            *at = (uint8_t)(0xe0 | value);
        } else {
            *at = (uint8_t)((*at & 0x0f) | value << 4);
        }
    }
    assert(input[GFX2_MIN_INPUT - 1] == (four ? 0xe0 | (1 + 11 % 7) : 1 + 11 % 7));
    run_frame(state);
    /* LIN scrolls by 65,533 each way, far past the surface; AFF has no scroll. */
    for (uint32_t i = 0; i < 128; i++) {
        uint32_t x = i % 16, y = i / 16;
        uint32_t sx = cm == GFX2_CM_LIN ? (x + 0xfffd) % 5 : x % 5;
        uint32_t sy = cm == GFX2_CM_LIN ? (y + 0xfffd) % 8 : y % 8;
        assert(pixel(state, x, y) == 1 + (sx + sy) % 7);
    }
    gfx2_free(state);
}

static void tex_last_byte(void)
{
    last_byte_case(GFX2_CM_LIN, false);
    last_byte_case(GFX2_CM_LIN, true);
    last_byte_case(GFX2_CM_AFF, false);
    last_byte_case(GFX2_CM_AFF, true);
}

/* A surface that SURF bound and a later descriptor would not hold is not reachable through a
 * commit, so the guards are driven directly: a point outside a surface without wrap, a surface
 * outside input TRAM, a format TEX does not read, and no memory. */
static void tex_guards(void)
{
    tex_set(GFX2_CM_LIN, WORD3_8BPP, 0, 0);
    uint8_t *state = tex_machine(0);
    Gfx2Cp cp;
    gfx2_cp_reset(&cp, draw_set_bytes(&set));
    cp.memory = state;
    Gfx2PpRow row;
    gfx2_pp_row_uniforms(&cp, 0, &row);
    Gfx2Surface surface;
    assert(gfx2_surface_read(cp.set, TEXELS, &surface));
    assert(gfx2_sample_tex(&row, &surface, 7, 7) == 63);
    assert(gfx2_sample_tex(&row, &surface, 8, 7) == 0);
    assert(gfx2_sample_tex(&row, &surface, 7, 8) == 0);
    assert(gfx2_sample_tex(&row, &surface, -1, 0) == 0);
    assert(gfx2_sample_tex(&row, &surface, INT64_MIN, INT64_MAX) == 0);
    surface.wrap = true;
    assert(gfx2_sample_tex(&row, &surface, -1, -1) == 63);
    assert(gfx2_sample_tex(&row, &surface, INT64_MIN, INT64_MAX) == 8 * 7 + 0);

    /* The last row would start past input TRAM. */
    surface.base = GFX2_MIN_INPUT - 56;
    assert(gfx2_sample_tex(&row, &surface, 0, 6) == FILL);
    assert(gfx2_sample_tex(&row, &surface, 0, 7) == 0);
    surface.base = 0;
    surface.format = 0;
    assert(gfx2_sample_tex(&row, &surface, 1, 1) == 0);
    surface.format = 3;
    surface.space = GFX2_SPACE_MAP;
    assert(gfx2_sample_tex(&row, &surface, 1, 1) == 0);
    surface.space = GFX2_SPACE_INPUT;
    cp.memory = NULL;
    assert(gfx2_sample_tex(&row, &surface, 1, 1) == 0);
    gfx2_free(state);
}

void test_gfx2_pp_tex(void)
{
    tex_lin();
    tex_4bpp();
    tex_reg();
    tex_aff_identity();
    tex_aff_scale();
    tex_last_byte();
    tex_guards();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
