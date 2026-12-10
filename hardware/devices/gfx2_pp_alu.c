/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_pp.h"

/* The ALU slot (pixel-processor ISA v1, §ALU slot). One slot acts on one lane: it computes into
 * rd, sets the predicate, or gathers an OUT. It reads the row's uniforms and the set's remap
 * tables, and never device memory. PROG checked the program, so an operation outside the table
 * cannot reach a lane; it would do nothing. */

#define SIGN UINT32_C(0x80000000)
#define REMAP_SLOT_BYTES 64

/* a < b as signed 32-bit values, without a signed conversion. */
static bool less(uint32_t a, uint32_t b)
{
    return (a ^ SIGN) < (b ^ SIGN);
}

/* Shifts by b & 31. The arithmetic shift fills with the sign by hand: a right shift of a
 * negative int32_t is implementation-defined. */
static uint32_t shift_arithmetic(uint32_t a, uint32_t count)
{
    uint32_t fill = (a & SIGN) ? ~(UINT32_MAX >> count) : 0;
    return a >> count | fill;
}

/* Byte a & FF of remap table b: byte i mod 64 of slot q + i / 64, where q is the slot RTAB
 * bound. A draw needs every table its program names bound, so q is 32 to 252. */
static uint32_t remap(const Gfx2Cp *cp, uint32_t a, uint32_t b)
{
    uint32_t i = a & 0xffu;
    uint32_t slot = cp->remap[b & 3u] + i / REMAP_SLOT_BYTES;
    return cp->set[CONS32_V2_LIST_BYTES + 4 * GFX2_SLOT_WORDS * slot + i % REMAP_SLOT_BYTES];
}

/* The operations that only compute rd from a and b. */
static uint32_t alu_value(uint32_t aop, uint32_t a, uint32_t b)
{
    switch (aop) {
    case GFX2_AOP_ADD:
        return a + b;
    case GFX2_AOP_SUB:
        return a - b;
    case GFX2_AOP_AND:
        return a & b;
    case GFX2_AOP_OR:
        return a | b;
    case GFX2_AOP_XOR:
        return a ^ b;
    case GFX2_AOP_SHL:
        return a << (b & 31u);
    case GFX2_AOP_SHR:
        return a >> (b & 31u);
    case GFX2_AOP_SAR:
        return shift_arithmetic(a, b & 31u);
    case GFX2_AOP_MUL16:
        return (a & 0xffffu) * (b & 0xffffu);
    case GFX2_AOP_MIN:
        return less(a, b) ? a : b;
    case GFX2_AOP_MAX:
        return less(a, b) ? b : a;
    case GFX2_AOP_BANK:
        return a == 0 ? 0 : 16 * (b & 15u) + a;
    default: /* GFX2_AOP_LDI. */
        return b;
    }
}

/* The compares: each sets P and no register. */
static bool alu_compare(uint32_t aop, uint32_t a, uint32_t b)
{
    switch (aop) {
    case GFX2_AOP_CMPEQ:
        return a == b;
    case GFX2_AOP_CMPLT:
        return less(a, b);
    case GFX2_AOP_CMPGE:
        return !less(a, b);
    default: /* GFX2_AOP_KEY. */
        return a != b;
    }
}

/* Operand a is R[ra]. Operand b is the zero-extended immediate when I is set, else R[rb]. */
void gfx2_pp_alu(const Gfx2PpRow *row, uint32_t alu, Gfx2Lane *lane)
{
    uint32_t aop = GFX2_ALU_AOP(alu);
    uint32_t a = lane->r[GFX2_ALU_RA(alu)];
    uint32_t b = GFX2_ALU_I(alu) ? GFX2_ALU_IMM(alu) : lane->r[GFX2_ALU_RB(alu)];
    uint32_t *rd = &lane->r[GFX2_ALU_RD(alu)];
    switch (aop) {
    case GFX2_AOP_SEL:
        *rd = lane->p ? a : b;
        break;
    case GFX2_AOP_CMPEQ:
    case GFX2_AOP_CMPLT:
    case GFX2_AOP_CMPGE:
    case GFX2_AOP_KEY:
        lane->p = alu_compare(aop, a, b);
        break;
    case GFX2_AOP_REMAP:
        *rd = remap(row->cp, a, b);
        break;
    case GFX2_AOP_LDU:
        *rd = row->uniform[b % GFX2_UNIFORMS];
        break;
    case GFX2_AOP_LDX:
        *rd = (uint32_t)lane->x;
        break;
    case GFX2_AOP_LDY:
        *rd = (uint32_t)lane->y;
        break;
    case GFX2_AOP_OUT:
        if (lane->p) {
            lane->out = a & 0xffu;
            lane->wrote = true;
        }
        break;
    case GFX2_AOP_NOP:
        break;
    default:
        if (aop < GFX2_AOP_COUNT) {
            *rd = alu_value(aop, a, b);
        }
        break;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
