/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0xF5A22A60
// asm: JMPI
// switch (C99 6.8.4.2) lowered both ways: a dense switch (at least 4 cases spanning at most
// 3 values per case) jumps through a JMPI table, a sparse one compares case by case
// (compiler/codegen_switch.c). The cases cover fall-through, default in the middle, a
// missing default, holes in a table, a negative and a nonzero base, a char operand below the
// base (the range check is unsigned), negative char constants, an unsigned operand whose cases
// cross 0x80000000, tables at the top of the int and unsigned ranges and values far outside the
// range. switch_flow.c covers control flow through tables.
// Expected values are derived by hand beside each check.
// There are 38 checks, all matching: (31^38 - 1) / 30 mod 2^32 = 0xF5A22A60 (check.h).
#include "check.h"

#include <limits.h>

static int id(int x)
{
    return x;
}

/* Table 0..9. Bits record the arms that ran. */
static int dense(int x)
{
    int r = 0;

    switch (x) {
    case 0:
        r += 1;
    case 1:
        r += 2;
        break;
    case 2:
        r += 4;
    case 3:
        r += 8;
        break;
    case 4: r = 16; break;
    case 5: r = 32; break;
    default: r = 1000; break;
    case 6:
        r = 64;
    case 7:
        r += 128;
        break;
    case 8: r = 256; break;
    case 9: r = 512; break;
    }
    return r;
}

/* Table 100..107: a nonzero base. */
static int based(int x)
{
    switch (x) {
    case 100: return 5;
    case 101: return 3;
    case 102: return 8;
    case 103: return 1;
    case 104: return 7;
    case 105: return 2;
    case 106: return 6;
    case 107: return 4;
    default: return 0;
    }
}

/* Table 1..8 with holes at 4 and 7 and no default: a hole skips the body. */
static int holes(int x)
{
    int r = -1;

    switch (x) {
    case 1: r = 10; break;
    case 2: r = 20; break;
    case 3: r = 30; break;
    case 5: r = 50; break;
    case 6: r = 60; break;
    case 8: r = 80; break;
    }
    return r;
}

/* Table -3..3: the base is negative. */
static int negative(int x)
{
    switch (x) {
    case -3: return 7;
    case -2: return 1;
    case -1: return 9;
    case 0: return 4;
    case 1: return 6;
    case 2: return 2;
    case 3: return 5;
    }
    return 0;
}

/* Table 'a'..'h'. A char of 0xE1 is -31, below the base. */
static int letters(char c)
{
    switch (c) {
    case 'a': return 1;
    case 'b': return 2;
    case 'c': return 3;
    case 'd': return 4;
    case 'e': return 5;
    case 'f': return 6;
    case 'g': return 7;
    case 'h': return 8;
    default: return 99;
    }
}

/* Contiguous in unsigned order: 0x7FFFFFFE..0x80000001. */
static int crossing(unsigned u)
{
    switch (u) {
    case 0x7FFFFFFEu: return 1;
    case 0x7FFFFFFFu: return 2;
    case 0x80000000u: return 3;
    case 0x80000001u: return 4;
    default: return 0;
    }
}

/* Table -4..0 on a char: '\xfc' is -4 for a signed char. */
static int high_chars(char c)
{
    switch (c) {
    case '\xfc': return 1;
    case '\xfd': return 2;
    case '\xfe': return 3;
    case '\xff': return 4;
    case 0: return 5;
    }
    return 0;
}

/* Tables at the top of the int and unsigned ranges: the span arithmetic must not wrap. */
static int top_int(int x)
{
    switch (x) {
    case INT_MAX - 3: return 1;
    case INT_MAX - 2: return 2;
    case INT_MAX - 1: return 3;
    case INT_MAX: return 4;
    }
    return 0;
}

static int top_unsigned(unsigned x)
{
    switch (x) {
    case 0xFFFFFFFCu: return 1;
    case 0xFFFFFFFDu: return 2;
    case 0xFFFFFFFEu: return 3;
    case 0xFFFFFFFFu: return 4;
    }
    return 0;
}

/* Too sparse for a table: compares. */
static int sparse(int x)
{
    switch (x) {
    case -5: return 1;
    case 1: return 2;
    case 1000: return 3;
    case 1000000: return 4;
    case INT_MAX: return 5;
    case INT_MIN: return 6;
    default: return 0;
    }
}

/* Three cases stay a compare chain. */
static int small(int x)
{
    switch (x) {
    case 1: return 4;
    case 2: return 5;
    case 3: return 6;
    }
    return 7;
}

static void tables(void)
{
    check(dense(id(0)), 3);
    check(dense(id(1)), 2);
    check(dense(id(2)), 12);
    check(dense(id(3)), 8);
    check(dense(id(6)), 192);
    check(dense(id(7)), 128);
    check(dense(id(9)), 512);
    check(dense(id(-1)), 1000);
    check(dense(id(10)), 1000);
    check(dense(id(INT_MIN)), 1000);
    check(dense(id(INT_MAX)), 1000);
    check(based(id(99)) * 10 + based(id(100)), 5);
    check(based(id(102)) * 10 + based(id(107)), 84);
    check(based(id(108)), 0);
    check(holes(id(3)) + holes(id(4)) + holes(id(8)), 109);
    check(holes(id(0)) + holes(id(7)) + holes(id(9)), -3);
    check(negative(id(-4)) * 10 + negative(id(-3)), 7);
    check(negative(id(0)) * 10 + negative(id(3)), 45);
    check(negative(id(4)), 0);
    check(letters('a') * 10 + letters('h'), 18);
    check(letters('`') + letters('i'), 198);
    check(letters((char)id(0xE1)), 99);
    check(crossing(0x7FFFFFFDu), 0);
    check(crossing(0x7FFFFFFEu) * 1000 + crossing(0x7FFFFFFFu) * 100 + crossing(0x80000000u) * 10 +
              crossing(0x80000001u),
          1234);
    check(crossing(0x80000002u), 0);
    check(crossing(1u), 0);
    check(high_chars((char)id(0xFF)) * 10 + high_chars((char)id(0xFC)), 41);
    check(high_chars((char)id(0)) * 10 + high_chars((char)id(0xFB)), 50);
    check(high_chars((char)id(1)), 0);
    check(top_int(id(INT_MAX)) * 10 + top_int(id(INT_MAX - 3)), 41);
    check(top_int(id(INT_MIN)) + top_int(id(INT_MAX - 4)) + top_int(id(0)), 0);
    check(top_unsigned(0xFFFFFFFFu) * 10 + top_unsigned(0xFFFFFFFCu), 41);
    check(top_unsigned(0u) + top_unsigned(0xFFFFFFFBu) + top_unsigned(1u), 0);
}

static void chains(void)
{
    check(sparse(id(-5)) * 10 + sparse(id(1)), 12);
    check(sparse(id(1000)) * 10 + sparse(id(1000000)), 34);
    check(sparse(id(INT_MAX)) * 10 + sparse(id(INT_MIN)), 56);
    check(sparse(id(2)) + sparse(id(999)) + sparse(id(-1)), 0);
    check(small(id(1)) * 100 + small(id(3)) * 10 + small(id(0)), 467);
}

int main(void)
{
    tables();
    chains();
    return (int)check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
