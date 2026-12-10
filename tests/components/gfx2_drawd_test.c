/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_draw_test.h"

/* DRAWD: the sprite box, its clip, its cost and the uniforms it loads (command-list ISA v1,
 * §Dispatch; ruling D7). Slot 40 is the sprite. Before the DRAWD the list sets U19 to 5 and U24
 * to 9, so a load is visible. Without a draw the list costs 4,275 + 2. */

#define DRAWD40 UINT32_C(0x21000028)
#define UNI(u) (UINT32_C(0x12010000) | (uint32_t)(u))
#define BASE_COST (UINT32_C(4275) + 2)

static DrawSet set;

/* The sprite: X 4, Y 2, pivot 0, one tile by one, with w3 given; w4-w7 and w8-w9 for affine. */
static void put_sprite(uint32_t w3)
{
    draw_set_reset(&set);
    static const uint32_t words[10] = {0x00020004, 0, 0x00000001, 0, 0x11, 0x22, 0x33, 0x44,
                                       0xFFFEFFFE, 0x00030003};
    memcpy(set.slot[40], words, sizeof words);
    set.slot[40][3] = w3;
    const uint32_t list[] = {UNI(19), 5, UNI(24), 9, PROG_BACKDROP, BANDS1, 8, DRAWD40, ENDB, 0};
    draw_set_list(&set, list, 10);
}

/* The uniforms after the list, with the DRAWD (index 7) replaced by a FENCE when fenced. */
static void walk_uniforms(bool fenced, uint32_t *uniform)
{
    Gfx2Cp cp;
    uint32_t saved = set.list[7];
    if (fenced) {
        set.list[7] = FENCE;
    }
    assert(draw_set_walk(&set, &cp) == 0);
    set.list[7] = saved;
    memcpy(uniform, cp.uniform, sizeof cp.uniform);
}

static void drawd_box(void)
{
    uint32_t uniform[GFX2_UNIFORMS];

    /* Columns 4-11 are groups 1-2, rows 2-7: 4 + 6 x 2 + ceil(2 x 2 x 6 / 4). */
    put_sprite(0x00000201);
    assert(draw_set_cost(&set) == BASE_COST + 22);
    uint32_t cost = 0;
    assert(draw_set_commit(&set, &cost, true) == 0 && cost == BASE_COST + 22);
    walk_uniforms(false, uniform);
    assert(uniform[24] == 0x00020004 && uniform[25] == 0 && uniform[26] == 1);
    assert(uniform[27] == 0x00000201);
    assert(uniform[18] == 0x00010000 && uniform[19] == 0 && uniform[20] == 0);
    assert(uniform[21] == 0x00010000);

    /* Disabled: DRAW_BASE, and every uniform as it was (ruling D7). */
    put_sprite(0x00000200);
    assert(draw_set_cost(&set) == BASE_COST + 4);
    uint32_t before[GFX2_UNIFORMS];
    walk_uniforms(true, before);
    walk_uniforms(false, uniform);
    assert(memcmp(before, uniform, sizeof uniform) == 0);
    assert(uniform[19] == 5 && uniform[24] == 9);

    /* Affine: the box [2, 6) x [0, 4) of w8 and w9, and U18-U21 take w4-w7. 4 + 8 + 4. */
    put_sprite(0x00000203);
    assert(draw_set_cost(&set) == BASE_COST + 16);
    walk_uniforms(false, uniform);
    assert(uniform[18] == 0x11 && uniform[19] == 0x22 && uniform[20] == 0x33);
    assert(uniform[21] == 0x44 && uniform[27] == 0x00000203);
}

/* A plain sprite with a pivot and larger tiles: X 20, PX 10, W 2 gives columns [10, 26), and
 * Y 0, PY 4, H 3 gives rows [-4, 20): columns 10-15 are groups 2-3, rows 0-7. 4 + 16 + 8. */
static void drawd_pivot(void)
{
    put_sprite(0x00000001);
    set.slot[40][0] = 0x00000014;
    set.slot[40][1] = 0x0004000A;
    set.slot[40][2] = 0x02010000;
    assert(draw_set_cost(&set) == BASE_COST + 28);
    /* Off the target: DRAW_BASE, but the enabled sprite still loads its words. */
    set.slot[40][0] = 0x00000040;
    assert(draw_set_cost(&set) == BASE_COST + 4);
    uint32_t uniform[GFX2_UNIFORMS];
    walk_uniforms(false, uniform);
    assert(uniform[24] == 0x00000040 && uniform[19] == 0);
}

/* SKIPZ of slot 40 bit 0 skips the DRAWD of the disabled slot 40: 2 for the pair. */
static void skipz_drawd(void)
{
    put_sprite(0x00000200);
    const uint32_t list[] = {PROG_BACKDROP, BANDS1, 8, 0x06000028, DRAWD40, ENDB, 0};
    draw_set_list(&set, list, 7);
    assert(draw_set_cost(&set) == 4275 + 2);
}

/* PROG, BANDS, then the DRAWD at index 3. */
static uint32_t drawd_result(uint32_t header)
{
    put_sprite(0x00000201);
    const uint32_t list[] = {PROG_BACKDROP, BANDS1, 8, header, ENDB, 0};
    draw_set_list(&set, list, 6);
    return draw_set_commit(&set, NULL, false);
}

static void drawd_codes(void)
{
    assert(drawd_result(DRAWD40) == 0);
    assert(drawd_result(0x21000100) == RESULT(ENCODING, 3));
    assert(drawd_result(0x21008028) == RESULT(ENCODING, 3));
    assert(drawd_result(0x2100001F) == RESULT(DESCRIPTOR, 3));
    assert(drawd_result(0x21000000) == RESULT(DESCRIPTOR, 3));
    assert(drawd_result(0x210000FF) == 0);
    assert(drawd_result(0x21010028) == RESULT(ENCODING, 3));

    /* DESCRIPTOR before STATE, and a disabled sprite still needs a band and a program. */
    const uint32_t outside[] = {PROG_BACKDROP, 0x2100001F, 0};
    draw_set_list(&set, outside, 3);
    assert(draw_set_commit(&set, NULL, false) == RESULT(DESCRIPTOR, 1));
    set.slot[40][3] = 0x00000200;
    const uint32_t no_band[] = {PROG_BACKDROP, DRAWD40, 0};
    draw_set_list(&set, no_band, 3);
    assert(draw_set_commit(&set, NULL, false) == RESULT(STATE, 1));
    const uint32_t no_program[] = {BANDS1, 8, DRAWD40, ENDB, 0};
    draw_set_list(&set, no_program, 5);
    assert(draw_set_commit(&set, NULL, false) == RESULT(STATE, 2));
}

void test_gfx2_drawd(void)
{
    drawd_box();
    drawd_pivot();
    skipz_drawd();
    drawd_codes();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
