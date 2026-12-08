/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x17BD
// An interrupt handler (spec/lang/holyc32-v1.md#interrupt-handlers, spec/isa/native-v2.md,
// spec/devices/mmio-v2.md). Timer 0 expires every 1500 edges and raises IRQ source 0.
//
// The handler is declared by a prototype, installed with SetInterruptHandler before its
// definition, and defined after main. It acknowledges the source, counts the tick through a
// call, works in its own frame (a local array and a record result), returns early (IRET from a
// return statement) on ticks 1 to 39 and stops the timer on tick 40, so no 41st tick arrives.
//
// main starts the timer, enables source 0 and interrupts, and computes while the timer fires:
//   SumRange(1, 100)  recursive halving with a local array and a record result: 5050
//   Fib(16)           recursive, with a local array per frame: 987
// About 300,000 clocks of frame-heavy recursion, so the 40 ticks (60,000 edges) all land inside
// it, between arbitrary instructions. `during`, the tick count right after the work, must be at
// least 10, else main returns 0xBAD. It then waits for tick 40.
//   result = 5050 + 987 + 40 = 6077 = 0x17BD
// The halt check also requires balanced stacks, so every IRET left both stacks as the interrupt
// found them.
device U32 TIMER0_PERIOD @ 0xF0052000;
device U32 IRQ_ENABLE @ 0xF005A004;
device U32 IRQ_ACK @ 0xF005A008;

volatile I32 ticks;

class Half {
    I32 lo;
    I32 hi;
};

class Half Split(I32 a, I32 b)
{
    class Half h;

    h.lo = (a + b) / 2;
    h.hi = h.lo + 1;
    return h;
}

I32 Inc(I32 v)
{
    return v + 1;
}

interrupt U0 TimerTick();

I32 SumRange(I32 a, I32 b)
{
    I32 part[2];
    class Half h;

    if (a == b)
        return a;
    h = Split(a, b);
    part[0] = SumRange(a, h.lo);
    part[1] = SumRange(h.hi, b);
    return part[0] + part[1];
}

I32 Fib(I32 n)
{
    I32 f[3];

    f[0] = n;
    if (n < 2)
        return n;
    f[1] = Fib(n - 1);
    f[2] = Fib(n - 2);
    return f[1] + f[2] + 0 * f[0];
}

I32 main()
{
    I32 sum;
    I32 fib;
    I32 during;

    SetInterruptHandler(TimerTick);
    TIMER0_PERIOD = 1500;
    IRQ_ENABLE = 1;
    asm { EI }
    sum = SumRange(1, 100);
    fib = Fib(16);
    during = ticks;
    while (ticks < 40) {
    }
    asm { DI }
    IRQ_ENABLE = 0;
    if (during < 10)
        return 0xBAD;
    return sum + fib + ticks;
}

interrupt U0 TimerTick()
{
    I32 scratch[4];
    class Half h;

    IRQ_ACK = 1;
    scratch[0] = 7;
    h = Split(scratch[0], 9);
    ticks = Inc(ticks) + (h.lo - 8);
    if (ticks < 40)
        return;
    TIMER0_PERIOD = 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
