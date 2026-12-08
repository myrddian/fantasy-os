/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

/* The C twin of handler.HC: run_options.sh requires both to compile to the same assembly. */
volatile int ticks;

__interrupt void tick(void)
{
    int step = 2;

    *(volatile unsigned *)0xF005A008 = 1;
    ticks = ticks + step;
    if (ticks < 9) {
        return;
    }
    ticks = 0;
}

int main(void)
{
    __builtin_setivec(tick);
    return ticks;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
