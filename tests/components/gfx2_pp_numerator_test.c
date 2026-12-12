/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_random_test.h"
#include "gfx2_test.h"

#include "../../hardware/devices/gfx2_pp.h"
#include "../../hardware/devices/video_internal.h"

/* The affine numerators and source coordinates as formulas (pixel-processor ISA v1,
 * §Coordinates, §Affine accumulators; ruling D9): the additive steps, the 2^50 bound, exact
 * small values and the three coordinate modes. gfx2_pp_affine_test.c compares them with V1. */

#define LIMIT (INT64_C(1) << 50)

/* The hardware's adds over a 16 x 4 rectangle: lane 0 of the first group of row 0 from the
 * formula, then 2 x PB (PD for AY) a row, 8 x PA (PC) a group and 2k x PA (PC) for lane k. */
static void additive_case(const uint32_t *uniform, bool sprite)
{
    int64_t pa = video_signed_word(uniform[GFX2_U_PA]);
    int64_t pb = video_signed_word(uniform[GFX2_U_PB]);
    int64_t pc = video_signed_word(uniform[GFX2_U_PC]);
    int64_t pd = video_signed_word(uniform[GFX2_U_PD]);
    int64_t row_x, row_y;
    gfx2_pp_numerators(uniform, sprite, 0, 0, &row_x, &row_y);
    for (int32_t y = 0; y < 4; y++) {
        int64_t group_x = row_x, group_y = row_y;
        for (int32_t g = 0; g < 4; g++) {
            for (int32_t k = 0; k < 4; k++) {
                int64_t ax, ay;
                gfx2_pp_numerators(uniform, sprite, 4 * g + k, y, &ax, &ay);
                assert(ax == group_x + 2 * k * pa && ay == group_y + 2 * k * pc);
            }
            group_x += 8 * pa;
            group_y += 8 * pc;
        }
        row_x += 2 * pb;
        row_y += 2 * pd;
    }
}

static void numerators_additive(void)
{
    seed = 0x0ADD171F;
    for (uint32_t i = 0; i < 64; i++) {
        uint32_t uniform[GFX2_UNIFORMS] = {0};
        for (uint32_t u = GFX2_U_PA; u <= GFX2_U_SPRITE_PIVOT; u++) {
            uniform[u] = random_signed(8 * (i % 4));
        }
        additive_case(uniform, false);
        additive_case(uniform, true);
    }
    /* The reset matrix: the identity. */
    uint32_t identity[GFX2_UNIFORMS] = {0};
    identity[GFX2_U_PA] = GFX2_UNIFORM_ONE;
    identity[GFX2_U_PD] = GFX2_UNIFORM_ONE;
    additive_case(identity, false);
    additive_case(identity, true);
}

/* Every corner of the inputs: matrix entries of 80000000 and 7FFFFFFF, references of 7FFFFFFF
 * and 80000000, x and y of 0 and 4,095, and sprite positions and pivots of 8000 and 7FFF. */
static void numerators_bound(void)
{
    static const uint32_t word[2] = {UINT32_C(0x80000000), UINT32_C(0x7FFFFFFF)};
    static const uint32_t half[2] = {UINT32_C(0x8000), UINT32_C(0x7FFF)};
    for (uint32_t bits = 0; bits < 4096; bits++) {
        uint32_t uniform[GFX2_UNIFORMS] = {0};
        for (uint32_t u = GFX2_U_PA; u <= GFX2_U_REF_Y; u++) {
            uniform[u] = word[(bits >> (u - GFX2_U_PA)) & 1u];
        }
        uniform[GFX2_U_SPRITE_POSITION] = half[(bits >> 6) & 1u] | half[(bits >> 7) & 1u] << 16;
        uniform[GFX2_U_SPRITE_PIVOT] = half[(bits >> 8) & 1u] | half[(bits >> 9) & 1u] << 16;
        int32_t x = (bits >> 10) & 1u ? 4095 : 0;
        int32_t y = (bits >> 11) & 1u ? 4095 : 0;
        for (uint32_t sprite = 0; sprite < 2; sprite++) {
            int64_t ax, ay;
            gfx2_pp_numerators(uniform, sprite != 0, x, y, &ax, &ay);
            assert(ax > -LIMIT && ax < LIMIT && ay > -LIMIT && ay < LIMIT);
        }
    }
}

/* The two formulas on small integers, where the floor would hide a wrong low bit: PA 3, PB 5,
 * PC -7, PD 11, REF 13 and -17 at pixel (2, 3), and for the sprite X 1, Y -1, PX 2, PY -3. */
static void numerators_exact(void)
{
    const uint32_t uniform[GFX2_UNIFORMS] = {
        [GFX2_U_PA] = 3,
        [GFX2_U_PB] = 5,
        [GFX2_U_PC] = 0xFFFFFFF9,
        [GFX2_U_PD] = 11,
        [GFX2_U_REF_X] = 13,
        [GFX2_U_REF_Y] = 0xFFFFFFEF,
        [GFX2_U_SPRITE_POSITION] = 0xFFFF0001,
        [GFX2_U_SPRITE_PIVOT] = 0xFFFD0002,
    };
    int64_t ax, ay;
    gfx2_pp_numerators(uniform, false, 2, 3, &ax, &ay);
    assert(ax == 2 * 13 + 3 * 5 + 5 * 7 && ay == 2 * -17 - 7 * 5 + 11 * 7);
    gfx2_pp_numerators(uniform, true, 2, 3, &ax, &ay);
    assert(ax == 2 * 131072 + 3 * 3 + 5 * 9 && ay == -3 * 131072 - 7 * 3 + 11 * 9);
}

/* The three modes of gfx2_pp_source, and the sprite form of LIN. */
static void source_modes(void)
{
    Gfx2PpRow row = {.uniform = {
                         [GFX2_U_SCROLL] = 0xFFFF0003,
                         [GFX2_U_PA] = 0x00030000,
                         [GFX2_U_PD] = 0xFFFF0000,
                         [GFX2_U_SPRITE_POSITION] = 0xFFFE0005,
                         [GFX2_U_SPRITE_PIVOT] = 0x0007FFFF,
                     }};
    Gfx2Lane lane = {.x = 9, .y = 4, .r = {[3] = 0xFFFFFFF0, [6] = 77}};
    int64_t sx, sy;
    gfx2_pp_source(&row, GFX2_FETCH(GFX2_FOP_TEX, 0, GFX2_CM_LIN, 0, 0, 0, 0), &lane, &sx, &sy);
    assert(sx == 12 && sy == 65539);
    gfx2_pp_source(&row, GFX2_FETCH(GFX2_FOP_SPR, 0, GFX2_CM_LIN, 0, 0, 0, 0), &lane, &sx, &sy);
    assert(sx == -1 + (9 - 5) && sy == 7 + (4 + 2));
    gfx2_pp_source(&row, GFX2_FETCH(GFX2_FOP_TEX, 0, GFX2_CM_REG, 0, 0, 3, 6), &lane, &sx, &sy);
    assert(sx == -16 && sy == 77);
    /* AFF: floor((3 x 19) / 2) and floor(-9 / 2); for SPR from ux 4 and uy 6. */
    gfx2_pp_source(&row, GFX2_FETCH(GFX2_FOP_TILE, 0, GFX2_CM_AFF, 0, 0, 0, 0), &lane, &sx, &sy);
    assert(sx == 28 && sy == -5);
    gfx2_pp_source(&row, GFX2_FETCH(GFX2_FOP_SPR, 0, GFX2_CM_AFF, 0, 0, 0, 0), &lane, &sx, &sy);
    assert(sx == -1 + 13 && sy == 7 - 7);
}
void test_gfx2_pp_numerator(void)
{
    numerators_additive();
    numerators_bound();
    numerators_exact();
    source_modes();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
