/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x600D
// asm-not: CALL selected
// asm: CALL vetoed

static volatile int counter;
static int state;

__noinline int vetoed(int a)
{
    return a + 1;
}

__always_inline int selected(int a, int b)
{
    int value = a + a;
    if (b == 3) {
        goto finish;
    }
    return vetoed(value) - b;
finish:
    state += 1;
    return value + b;
}

static int next(void)
{
    return ++counter;
}

int main(void)
{
    int (*volatile address)(int, int) = selected;
    int a = selected(next(), next());
    int b = selected(5, next());
    return a == 1 && b == 13 && address(6, 3) == 15 && state == 2 && counter == 3 ? 0x600D : 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
