/* The HolyC32 twin of handler.c: run_options.sh requires both to compile to the same assembly. */
volatile I32 ticks;

interrupt U0 tick()
{
    I32 step = 2;

    *(volatile U32 *)0xF005A008 = 1;
    ticks = ticks + step;
    if (ticks < 9) {
        return;
    }
    ticks = 0;
}

I32 main()
{
    SetInterruptHandler(tick);
    return ticks;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
