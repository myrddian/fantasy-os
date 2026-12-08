/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x2a
// asm-seq: LIT 4 | SHR
// asm-seq: LIT 15 | AND
// asm-seq: LIT 31 | SHR
// asm-seq: DUP | LIT 31 | SHR | ADD | LIT 1 | SAR
// asm-seq: DUP | LIT 31 | SAR | LIT 7 | AND | ADD | LIT 3 | SAR
#include <limits.h>

static unsigned quotient(unsigned n)
{
    return n / 16u;
}

static unsigned remainder(unsigned n)
{
    return n % 16u;
}

static unsigned high_divisor(unsigned n)
{
    return n / 0x80000000u + n % 0x80000000u;
}

static int signed_half(int n)
{
    return n / 2;
}

static int signed_quotient(int n)
{
    return n / 8;
}

static int signed_min_divisor(int n)
{
    return n / INT_MIN;
}

int main(void)
{
    unsigned u = 9;
    int i = -4;
    if (quotient(UINT_MAX) != 0x0fffffffu || remainder(UINT_MAX) != 15u ||
        high_divisor(UINT_MAX) != 0x80000000u) {
        return 1;
    }
    if (signed_half(-3) != -1 || signed_half(INT_MIN) != -1073741824 ||
        signed_quotient(-1) != 0 || signed_quotient(-8) != -1 || signed_quotient(-9) != -1 ||
        signed_quotient(INT_MIN) != -268435456 ||
        signed_quotient(INT_MAX) != 268435455 || signed_min_divisor(-1) != 0 ||
        signed_min_divisor(INT_MIN) != 1) {
        return 2;
    }
    if (i++ / 1 != -4 || i != -3 || u++ % 1u != 0 || u != 10) {
        return 3;
    }
    return 42;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
