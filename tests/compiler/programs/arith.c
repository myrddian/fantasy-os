/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0xE0EB2A93
// Every binary operator on int (a = -7, b = 3) and unsigned (ua = 0x80000005, ub = 3), with
// each result weighted by its position (k = 1..10 signed, 11..20 unsigned) so that swapping two
// operators, or the signed and unsigned form of one, changes the sum. The operands make
// & | ^ differ and the signed and unsigned shifts, divisions and remainders differ.
// Signed results: + -4, - -10, * -21, / -2, % -1, << -56, >> -1, & 1, | -5, ^ -6.
//   Weighted: -4 - 20 - 63 - 8 - 5 - 336 - 7 + 8 - 45 - 60 = -540 = FFFFFDE4.
// Unsigned results: 80000008, 80000002, 8000000F, 2AAAAAAC (2147483653 / 3), 1, 28, 10000000,
//   1, 80000007, 80000006. Weighted by 11..20, mod 2^32: 80000058, 18, 800000C3, 55555568, F,
//   280, 10000000, 12, 80000085, 78. High parts E5555500, low parts 539: E5555A39.
// Sum: E5555A39 - 21C = E555581D.
// Comparisons set one bit each (see compare_mask): bits 1 2 3 7 9 12 13 14 17 18 19 20 21
//   23 24 26 = 0x05BE728E. Result: E555581D ^ 05BE728E = E0EB2A93.
int sa = -7, sb = 3;
unsigned ua = 0x80000005u, ub = 3;
char sc = -1;
unsigned char suc = 255;

unsigned signed_ops(int a, int b)
{
    unsigned sum = 0;

    sum += 1u * (unsigned)(a + b);
    sum += 2u * (unsigned)(a - b);
    sum += 3u * (unsigned)(a * b);
    sum += 4u * (unsigned)(a / b);
    sum += 5u * (unsigned)(a % b);
    sum += 6u * (unsigned)(a << b);
    sum += 7u * (unsigned)(a >> b);
    sum += 8u * (unsigned)(a & b);
    sum += 9u * (unsigned)(a | b);
    sum += 10u * (unsigned)(a ^ b);
    return sum;
}

unsigned unsigned_ops(unsigned a, unsigned b)
{
    unsigned sum = 0;

    sum += 11u * (a + b);
    sum += 12u * (a - b);
    sum += 13u * (a * b);
    sum += 14u * (a / b);
    sum += 15u * (a % b);
    sum += 16u * (a << b);
    sum += 17u * (a >> b);
    sum += 18u * (a & b);
    sum += 19u * (a | b);
    sum += 20u * (a ^ b);
    return sum;
}

// Bit k is the k-th comparison. The expected bits, with a = -7, b = 3, ua = 80000005, ub = 3:
//  0 a == b 0    1 a != b 1    2 a < b 1     3 a <= b 1    4 a > b 0     5 a >= b 0
//  6 b < a 0     7 b > a 1     8 ua == ub 0  9 ua != ub 1  10 ua < ub 0  11 ua <= ub 0
// 12 ua > ub 1  13 ua >= ub 1  14 ub < ua 1  15 ub > ua 0
// 16 a < ub 0 (a converts to FFFFFFF9)       17 a < (int)ub 1
// 18 ua > b 1 (b converts to 3u)             19 (int)ua < b 1 (negative < 3)
// 20 a <= a 1   21 a >= a 1   22 ua < ua 0  23 ua <= ua 1  24 ua >= ua 1  25 a > a 0
// 26 c < uc 1 (both promote to int: -1 < 255)                27 c == uc 0
unsigned compare_mask(int a, int b, unsigned ua, unsigned ub, char c, unsigned char uc)
{
    unsigned m = 0;

    m |= (unsigned)(a == b) << 0;
    m |= (unsigned)(a != b) << 1;
    m |= (unsigned)(a < b) << 2;
    m |= (unsigned)(a <= b) << 3;
    m |= (unsigned)(a > b) << 4;
    m |= (unsigned)(a >= b) << 5;
    m |= (unsigned)(b < a) << 6;
    m |= (unsigned)(b > a) << 7;
    m |= (unsigned)(ua == ub) << 8;
    m |= (unsigned)(ua != ub) << 9;
    m |= (unsigned)(ua < ub) << 10;
    m |= (unsigned)(ua <= ub) << 11;
    m |= (unsigned)(ua > ub) << 12;
    m |= (unsigned)(ua >= ub) << 13;
    m |= (unsigned)(ub < ua) << 14;
    m |= (unsigned)(ub > ua) << 15;
    m |= (unsigned)(a < ub) << 16;
    m |= (unsigned)(a < (int)ub) << 17;
    m |= (unsigned)(ua > b) << 18;
    m |= (unsigned)((int)ua < b) << 19;
    m |= (unsigned)(a <= a) << 20;
    m |= (unsigned)(a >= a) << 21;
    m |= (unsigned)(ua < ua) << 22;
    m |= (unsigned)(ua <= ua) << 23;
    m |= (unsigned)(ua >= ua) << 24;
    m |= (unsigned)(a > a) << 25;
    m |= (unsigned)(c < uc) << 26;
    m |= (unsigned)(c == uc) << 27;
    return m;
}

int main(void)
{
    unsigned sum = signed_ops(sa, sb) + unsigned_ops(ua, ub);

    return (int)(sum ^ compare_mask(sa, sb, ua, ub, sc, suc));
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
