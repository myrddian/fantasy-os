/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x1E
// An interrupt handler written in C (spec/lang/c-builtins-v1.md#interrupt-handlers): the
// __interrupt specifier, a prototype that lets __builtin_setivec install the handler before its
// definition, and __builtin_ei and __builtin_di. Timer 0 raises IRQ source 0 every 1500 edges.
// The handler counts 30 ticks, returning early through `return;` on ticks 1 to 29, and stops
// the timer on tick 30. main computes while the ticks arrive, so they land between arbitrary
// instructions, and the halt check requires balanced stacks, so every IRET left both stacks as
// the interrupt found them.
//   result = ticks = 30 = 0x1E, or 0xBAD when fewer than 5 ticks arrived during the work
#include <cons32.h>

static volatile int ticks;

__interrupt void tick(void);

static int fib(int n)
{
    return n < 2 ? n : fib(n - 1) + fib(n - 2);
}

int main(void)
{
    int during;
    int sum;

    __builtin_setivec(tick);
    *CONS32_TIMER_PERIOD(0) = 1500;
    *CONS32_IRQ_ENABLE = 1;
    __builtin_ei();
    sum = fib(15);
    during = ticks;
    while (ticks < 30) {
    }
    __builtin_di();
    *CONS32_IRQ_ENABLE = 0;
    if (during < 5 || sum != 610) {
        return 0xBAD;
    }
    return ticks;
}

void __interrupt tick(void)
{
    int scratch[2];

    *CONS32_IRQ_ACK = 1;
    scratch[0] = ticks;
    scratch[1] = scratch[0] + 1;
    ticks = scratch[1];
    if (ticks < 30) {
        return;
    }
    *CONS32_TIMER_PERIOD(0) = 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
