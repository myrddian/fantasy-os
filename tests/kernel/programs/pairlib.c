/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>

/* Called while a task in another program runs. These runs belong to the code's program.
 * A per-task pair request cannot use that other program's storage or clear its binding. */
int PairForeign(void)
{
    uint32_t run = PagesTake(1);

    if (run == 0 || PagesTakeCode(2) == 0) {
        return 1;
    }
    if (PairArenaConfigure(run) != KERR_INVALID || PairArenaConfigure(0) != KERR_INVALID) {
        return 2;
    }
    return 0;
}

int main(void)
{
    for (;;) {
        TaskSleep(1000);
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
