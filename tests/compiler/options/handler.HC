/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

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
