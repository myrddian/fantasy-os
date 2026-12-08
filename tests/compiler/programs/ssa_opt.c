/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0xB7E85B40
// The SSA passes against host cc (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, step
// 3). Each function meets one constant on both paths of a branch, so under --ssa constant
// propagation folds it at compile time while the old path computes it at run time; both must give
// the value host cc gives, which each check's want records (printed by host cc from these
// functions). The three checks of empty_if and empty_if_last (a branch on a constant to the next
// block) need no host cc. The five checks from shl_wide to mod_min are undefined in C, so their
// wants come from native-v2 instead: a shift takes bits 4:0 of its count, INT_MIN / -1 is INT_MIN
// and INT_MIN % -1 is 0. The thirteen checks after them test value numbering and store-to-load
// forwarding, with wants from host cc. Step 4's allocation is checked in ssa_alloc.c.
// There are 52 checks, all matching: (31^52 - 1) / 30 mod 2^32 = 0xB7E85B40 (check.h).
#include "check.h"

int one = 1;

/* x = A on both paths of a branch on c: one constant for SCCP, a variable for the old path. */
#define JOIN(T, x, A) \
    T x = A;          \
    if (c)            \
    x = A

#define BIN(T, name, A, op, B) \
    static T name(int c)       \
    {                          \
        JOIN(T, x, A);         \
        JOIN(T, y, B);         \
        return x op y;         \
    }

BIN(unsigned, add_wrap, 0xffffffffu, +, 2u)
BIN(unsigned, sub_wrap, 0u, -, 1u)
BIN(unsigned, mul_wrap, 0x10001u, *, 0x10001u)
BIN(unsigned, mul_small, 12345u, *, 7u)
BIN(int, div_neg, -7, /, 2)
BIN(int, mod_neg, -7, %, 2)
BIN(int, mod_neg_divisor, 7, %, -2)
BIN(unsigned, div_unsigned, 0xfffffffeu, /, 3u)
BIN(unsigned, mod_unsigned, 0xffffffffu, %, 10u)
BIN(int, lt_signed, -1, <, 1)
BIN(unsigned, lt_unsigned, 0xffffffffu, <, 1u)
BIN(int, gt_signed, -5, >, -6)
BIN(int, le_signed, 4, <=, 4)
BIN(int, ge_signed, 3, >=, 4)
BIN(int, eq_same, 9, ==, 9)
BIN(int, ne_same, 9, !=, 9)
BIN(unsigned, shl_small, 3u, <<, 30u)
BIN(unsigned, shr_top, 0x80000000u, >>, 31u)
BIN(int, sar_negative, -64, >>, 3)
BIN(unsigned, and_bits, 0xf0f0u, &, 0x3c3cu)
BIN(unsigned, or_bits, 0xf0f0u, |, 0x3c3cu)
BIN(unsigned, xor_bits, 0xf0f0u, ^, 0x3c3cu)

static int negate(int c)
{
    JOIN(int, x, 77);
    return -x;
}

static unsigned complement(int c)
{
    JOIN(unsigned, x, 0x12345678u);
    return ~x;
}

static int logical_not(int c)
{
    JOIN(int, x, 0);
    return !x;
}

static int narrow_signed(int c)
{
    JOIN(int, x, 200);
    return (signed char)x;
}

static int narrow_unsigned(int c)
{
    JOIN(int, x, 0x1234);
    return (unsigned char)x;
}

/* k stays 5 around the loop; s does not. */
static int loop_constant(int c)
{
    int k = 5;
    int s = 0;
    int i;

    for (i = 0; i < 3; i++) {
        if (c)
            k = 5;
        s += k;
    }
    return s + k * 2;
}

static int branch_constant(int c)
{
    JOIN(int, x, 4);
    if (x > 3)
        return 100 + c;
    return 200;
}

/* A constant that the first fold makes, meeting another at a join. */
static int chained(int c)
{
    JOIN(int, a, 2);
    int b = a * 3;

    if (c)
        b = 6;
    return b + a;
}

/* A counter that starts as a constant is no constant. */
static int counter(int c)
{
    int i = 0;

    while (i < 10 + c)
        i++;
    return i;
}

/* A branch on a constant whose target is the next block: the code after it must stay. */
int stored;

static int empty_if(int c)
{
    JOIN(int, k, 3);
    if (k == 3) {
    }
    stored = 5;
    return c + 41;
}

static void empty_if_last(int c)
{
    JOIN(int, k, 3);
    stored = 7;
    if (k == 3) {
    }
}

BIN(unsigned, shl_wide, 1u, <<, 33u)
BIN(unsigned, shr_wide, 0x100u, >>, 40u)
BIN(int, sar_wide, -256, >>, 36)
BIN(int, div_min, -2147483647 - 1, /, -1)
BIN(int, mod_min, -2147483647 - 1, %, -1)

/* Value numbering and forwarding: a load that a dominating one makes redundant gives the same
 * value, and one that a store through an aliasing pointer, a call, a clobbering arm, a loop store
 * or a narrower store may have changed is read again. */
int gv;
int gh;
int garr[4] = { 0, 7, 0, 0 };

static int queue_first(int i)
{
    if (garr[i])
        return garr[i];
    return -1;
}

static int forward_store(int c)
{
    gv = c + 5;
    gh = 1;
    return gv;
}

/* p is &gv: the second read of gv must see the store. */
static int pointer_alias(int *p)
{
    int x = gv;

    *p = x + 1;
    return x * 16 + gv;
}

static void bump(void)
{
    gv += 3;
}

static int call_reload(void)
{
    int x = gv;

    bump();
    return x * 16 + gv;
}

static int join_reuse(int c)
{
    int x = gv;

    if (c)
        gh = 1;
    else
        gh = 2;
    return x + gv;
}

static int join_clobbered(int c)
{
    int x = gv;

    if (c)
        gv = 9;
    else
        gh = 2;
    return x * 16 + gv;
}

static int loop_reuse(int n)
{
    int x = gv;
    int i;

    for (i = 0; i < n; i++) {
        x += gv;
        gh = i;
    }
    return x;
}

static int loop_reload(int n)
{
    int x = gv;
    int i;

    for (i = 0; i < n; i++) {
        x += gv;
        gv = i + 10;
    }
    return x;
}

/* A byte store into the word just stored: the load must not take the stored word. */
static int byte_store(int c)
{
    unsigned char *b = (unsigned char *)&gv;

    gv = 0x11223344 + c;
    b[0] = 0x55;
    return gv;
}

static void gvn_checks(void)
{
    check((unsigned)queue_first(one), 7u);
    check((unsigned)queue_first(0), 0xFFFFFFFFu);
    check((unsigned)forward_store(one), 6u);
    check((unsigned)gv, 6u);
    gv = 5;
    check((unsigned)pointer_alias(&gv), 0x56u);
    gv = 5;
    check((unsigned)pointer_alias(&gh), 0x55u);
    gv = 5;
    check((unsigned)call_reload(), 0x58u);
    gv = 5;
    check((unsigned)join_reuse(one), 10u);
    gv = 5;
    check((unsigned)join_clobbered(one), 0x59u);
    gv = 5;
    check((unsigned)join_clobbered(0), 0x55u);
    gv = 5;
    check((unsigned)loop_reuse(3), 20u);
    gv = 5;
    check((unsigned)loop_reload(3), 31u);
    check((unsigned)byte_store(one), 0x11223355u);
}

int main(void)
{
    check((unsigned)add_wrap(one), 0x00000001u);
    check((unsigned)sub_wrap(one), 0xFFFFFFFFu);
    check((unsigned)mul_wrap(one), 0x00020001u);
    check((unsigned)mul_small(one), 0x0001518Fu);
    check((unsigned)div_neg(one), 0xFFFFFFFDu);
    check((unsigned)mod_neg(one), 0xFFFFFFFFu);
    check((unsigned)mod_neg_divisor(one), 0x00000001u);
    check((unsigned)div_unsigned(one), 0x55555554u);
    check((unsigned)mod_unsigned(one), 0x00000005u);
    check((unsigned)lt_signed(one), 0x00000001u);
    check((unsigned)lt_unsigned(one), 0x00000000u);
    check((unsigned)gt_signed(one), 0x00000001u);
    check((unsigned)le_signed(one), 0x00000001u);
    check((unsigned)ge_signed(one), 0x00000000u);
    check((unsigned)eq_same(one), 0x00000001u);
    check((unsigned)ne_same(one), 0x00000000u);
    check((unsigned)shl_small(one), 0xC0000000u);
    check((unsigned)shr_top(one), 0x00000001u);
    check((unsigned)sar_negative(one), 0xFFFFFFF8u);
    check((unsigned)and_bits(one), 0x00003030u);
    check((unsigned)or_bits(one), 0x0000FCFCu);
    check((unsigned)xor_bits(one), 0x0000CCCCu);
    check((unsigned)negate(one), 0xFFFFFFB3u);
    check((unsigned)complement(one), 0xEDCBA987u);
    check((unsigned)logical_not(one), 0x00000001u);
    check((unsigned)narrow_signed(one), 0xFFFFFFC8u);
    check((unsigned)narrow_unsigned(one), 0x00000034u);
    check((unsigned)loop_constant(one), 0x00000019u);
    check((unsigned)branch_constant(one), 0x00000065u);
    check((unsigned)chained(one), 0x00000008u);
    check((unsigned)counter(one), 0x0000000Bu);
    check((unsigned)empty_if(one), 42u);
    check((unsigned)stored, 5u);
    empty_if_last(one);
    check((unsigned)stored, 7u);
    check(shl_wide(one), 2u);
    check(shr_wide(one), 1u);
    check((unsigned)sar_wide(one), 0xFFFFFFF0u);
    check((unsigned)div_min(one), 0x80000000u);
    check((unsigned)mod_min(one), 0u);
    gvn_checks();
    return (int)check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
