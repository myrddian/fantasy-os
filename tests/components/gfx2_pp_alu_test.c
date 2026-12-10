/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_draw_test.h"

#include "../../hardware/devices/gfx2_pp.h"

/* The ALU slot by direct calls (pixel-processor ISA v1, §ALU slot). Each case loads R1 with a
 * and R2 with b, applies one slot and reads R0 or P. */

static uint8_t bytes[CONS32_V2_SET_BYTES];
static Gfx2Cp cp;
static Gfx2PpRow row;

static void row_reset(void)
{
    memset(bytes, 0, sizeof bytes);
    gfx2_cp_reset(&cp, bytes);
    row.cp = &cp;
    memcpy(row.uniform, cp.uniform, sizeof row.uniform);
}

static Gfx2Lane lane_of(uint32_t a, uint32_t b, bool p)
{
    Gfx2Lane lane = {.r = {0xdeadbeef, a, b}, .p = p, .x = 3, .y = 5};
    return lane;
}

/* R0 after AOP R0, R1, R2. */
static uint32_t alu(uint32_t aop, uint32_t a, uint32_t b)
{
    Gfx2Lane lane = lane_of(a, b, true);
    gfx2_pp_alu(&row, GFX2_ALU(aop, 0, 1, 2), &lane);
    assert(lane.p && !lane.wrote && lane.r[1] == a && lane.r[2] == b);
    return lane.r[0];
}

/* R0 after AOP R0, R1, imm. */
static uint32_t alui(uint32_t aop, uint32_t a, uint32_t imm)
{
    Gfx2Lane lane = lane_of(a, 0x55555555, true);
    gfx2_pp_alu(&row, GFX2_ALUI(aop, 0, 1, imm), &lane);
    assert(lane.p && !lane.wrote);
    return lane.r[0];
}

/* P after a compare of a and b from P set and from P clear, which must agree. */
static bool compare(uint32_t aop, uint32_t a, uint32_t b)
{
    Gfx2Lane set = lane_of(a, b, true);
    Gfx2Lane clear = lane_of(a, b, false);
    gfx2_pp_alu(&row, GFX2_ALU(aop, 0, 1, 2), &set);
    gfx2_pp_alu(&row, GFX2_ALU(aop, 0, 1, 2), &clear);
    assert(set.p == clear.p && set.r[0] == 0xdeadbeef);
    return set.p;
}

static void alu_arithmetic(void)
{
    assert(alu(GFX2_AOP_ADD, 0xffffffff, 2) == 1);
    assert(alu(GFX2_AOP_SUB, 0, 1) == 0xffffffff);
    assert(alu(GFX2_AOP_AND, 0xff00ff00, 0x0ff00ff0) == 0x0f000f00);
    assert(alu(GFX2_AOP_OR, 0xff00ff00, 0x0ff00ff0) == 0xfff0fff0);
    assert(alu(GFX2_AOP_XOR, 0xff00ff00, 0x0ff00ff0) == 0xf0f0f0f0);
    assert(alu(GFX2_AOP_SHL, 1, 33) == 2);
    assert(alu(GFX2_AOP_SHR, 0x80000000, 4) == 0x08000000);
    assert(alu(GFX2_AOP_SAR, 0x80000000, 4) == 0xf8000000);
    assert(alu(GFX2_AOP_SAR, 0x40000000, 4) == 0x04000000);
    assert(alu(GFX2_AOP_SAR, 0x80000000, 32) == 0x80000000);
    assert(alu(GFX2_AOP_MUL16, 0x1ffff, 0xffff) == 0xfffe0001);
    assert(alu(GFX2_AOP_MIN, 0xffffffff, 1) == 0xffffffff);
    assert(alu(GFX2_AOP_MAX, 0xffffffff, 1) == 1);
    assert(alui(GFX2_AOP_LDI, 0, 0xffff) == 0x0000ffff);
    assert(alui(GFX2_AOP_ADD, 0xffffffff, 0xffff) == 0x0000fffe);

    /* NOP changes nothing, and so does an invalid operation. */
    assert(alu(GFX2_AOP_NOP, 1, 2) == 0xdeadbeef);
    assert(alu(0x18, 1, 2) == 0xdeadbeef && alu(0x3f, 1, 2) == 0xdeadbeef);
}

static void alu_loads(void)
{
    row.uniform[0] = 0x12345678;
    row.uniform[27] = 0x9abcdef0;
    assert(alui(GFX2_AOP_LDU, 0, 0) == 0x12345678);
    assert(alui(GFX2_AOP_LDU, 0, 27) == 0x9abcdef0);
    assert(alu(GFX2_AOP_LDX, 0, 0) == 3 && alu(GFX2_AOP_LDY, 0, 0) == 5);
}

static void alu_predicate(void)
{
    assert(compare(GFX2_AOP_CMPLT, 0xffffffff, 1));
    assert(!compare(GFX2_AOP_CMPGE, 0xffffffff, 1));
    assert(!compare(GFX2_AOP_CMPLT, 1, 1) && compare(GFX2_AOP_CMPGE, 1, 1));
    assert(compare(GFX2_AOP_CMPEQ, 7, 7) && !compare(GFX2_AOP_KEY, 7, 7));
    assert(!compare(GFX2_AOP_CMPEQ, 7, 8) && compare(GFX2_AOP_KEY, 7, 8));

    Gfx2Lane lane = lane_of(0x11, 0x22, true);
    gfx2_pp_alu(&row, GFX2_ALU(GFX2_AOP_SEL, 0, 1, 2), &lane);
    assert(lane.r[0] == 0x11 && lane.p);
    lane.p = false;
    gfx2_pp_alu(&row, GFX2_ALU(GFX2_AOP_SEL, 0, 1, 2), &lane);
    assert(lane.r[0] == 0x22 && !lane.p);

    /* No fetch changes P: NOP gives nothing and DST gives the byte before the run. */
    lane.before = 0x5a;
    assert(gfx2_pp_fetch(&row, GFX2_FETCH(GFX2_FOP_NOP, 0, 0, 0, 0, 0, 0), &lane) == 0);
    assert(gfx2_pp_fetch(&row, GFX2_FETCH(GFX2_FOP_DST, 3, 0, 0, 0, 0, 0), &lane) == 0x5a);
    assert(!lane.p);
    lane.p = true;
    assert(gfx2_pp_fetch(&row, GFX2_FETCH(GFX2_FOP_DST, 3, 0, 0, 0, 0, 0), &lane) == 0x5a);
    assert(lane.p);
}

/* OUT gathers the low byte of a where P is set, and leaves the lane alone where it is clear. */
static void alu_out(void)
{
    Gfx2Lane lane = lane_of(0x1234, 0, true);
    gfx2_pp_alu(&row, GFX2_ALU(GFX2_AOP_OUT, 0, 1, 0), &lane);
    assert(lane.wrote && lane.out == 0x34 && lane.r[0] == 0xdeadbeef);
    lane = lane_of(0x1234, 0, false);
    gfx2_pp_alu(&row, GFX2_ALU(GFX2_AOP_OUT, 0, 1, 0), &lane);
    assert(!lane.wrote);
}

/* Slot 40 word 1 holds 0000AB00 and slot 41 word 0 holds 000000CD; T2 is bound to slot 40. */
static void alu_bank_remap(void)
{
    assert(alui(GFX2_AOP_BANK, 0, 0x13) == 0);
    assert(alui(GFX2_AOP_BANK, 5, 0x13) == 53);
    assert(alu(GFX2_AOP_BANK, 5, 0x13) == 53);

    gfx2_le_put(bytes + CONS32_V2_LIST_BYTES + 64 * 40 + 4, 0x0000ab00);
    gfx2_le_put(bytes + CONS32_V2_LIST_BYTES + 64 * 41, 0x000000cd);
    cp.remap[2] = 40;
    assert(alui(GFX2_AOP_REMAP, 5, 2) == 0xab);
    assert(alui(GFX2_AOP_REMAP, 64, 2) == 0xcd);
    assert(alui(GFX2_AOP_REMAP, 0x00000105, 2) == 0xab);
    assert(alui(GFX2_AOP_REMAP, 4, 2) == 0 && alui(GFX2_AOP_REMAP, 255, 2) == 0);
}

void test_gfx2_pp_alu(void)
{
    row_reset();
    alu_arithmetic();
    alu_loads();
    alu_predicate();
    alu_out();
    alu_bank_remap();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
