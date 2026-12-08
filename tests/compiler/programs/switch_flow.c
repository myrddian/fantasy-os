/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x36A9A3A1
// asm: JMPI
// Control flow through switch jump tables (compiler/codegen_switch.c; every switch here is
// dense): nested tables with break and return from the inner one, Duff's device (a do loop
// whose body is entered at a case label) and continue from a switch inside a loop.
// Expected values are derived by hand beside each check.
// There are 7 checks, all matching: (31^7 - 1) / 30 mod 2^32 = 0x36A9A3A1 (check.h).
#include "check.h"

static int id(int x)
{
    return x;
}

static int nested(int a, int b)
{
    switch (a) {
    case 0:
    case 1:
        switch (b) {
        case 0: return 10;
        case 1: return 11;
        case 2: return 12;
        case 3: return 13;
        default: return 19;
        }
    case 2: return 20;
    case 3:
        switch (b) {
        case 0: break;
        case 1: return 31;
        case 2: return 32;
        case 3: return 33;
        }
        return 30;
    default: return 90;
    }
}

/* Duff's device: n bytes, eight per pass, entered at n % 8. */
static void duff(char *to, const char *from, int n)
{
    int passes = (n + 7) / 8;

    switch (n % 8) {
    case 0: do { *to++ = *from++;
    case 7:      *to++ = *from++;
    case 6:      *to++ = *from++;
    case 5:      *to++ = *from++;
    case 4:      *to++ = *from++;
    case 3:      *to++ = *from++;
    case 2:      *to++ = *from++;
    case 1:      *to++ = *from++;
            } while (--passes > 0);
    }
}

/* Digits trace i % 4 per pass: 0 continues, 1 writes 1, 2 falls into 3. */
static int in_loop(void)
{
    int h = 0;
    int i;

    for (i = 0; i < 6; i++) {
        switch (i % 4) {
        case 0: continue;
        case 1: h = h * 10 + 1; break;
        case 2: h = h * 10 + 2;
        case 3: h = h * 10 + 3; break;
        case 4: h = -1; break;
        }
        h = h * 10 + 9;
    }
    return h;
}

int main(void)
{
    char from[20] = "duffs device works";
    char to[20] = {0};
    int n;
    int ok = 1;

    check(nested(id(0), id(2)), 12);
    check(nested(id(1), id(7)), 19);
    check(nested(id(3), id(0)), 30);
    check(nested(id(3), id(3)), 33);
    check(nested(id(2), id(1)) + nested(id(-1), id(1)), 110);
    for (n = 1; n <= 18; n++) {
        int k;

        duff(to, from, n);
        for (k = 0; k < n; k++) {
            ok &= to[k] == from[k];
        }
        ok &= to[n] == 0; /* nothing past the n bytes */
    }
    check(ok, 1);
    check(in_loop(), 192393919); /* passes 1, 2, 3, 5: 19, 239, 39, 19 */
    return (int)check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
