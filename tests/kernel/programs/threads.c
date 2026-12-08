/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>

/* Spawns two threads whose code lies in this program's block, lets them run, then exits while
 * they still do: SPIN loops in its own code and FILER calls FileSize over and over, so it is
 * likely inside a file call when the program ends. Both must end with it. The exit code is
 * SPIN's id times 64 plus FILER's, or -2 if either thread never ran or did not start. */

static volatile int spins;
static volatile int sizes;

static void spin(void)
{
    for (;;) {
        spins++;
    }
}

static void filer(void)
{
    for (;;) {
        if (FileSize("/BIN/TST/THREADS") > 0) {
            sizes++;
        }
    }
}

int main(void)
{
    int a = TaskSpawnFn(&spin, "SPIN", TASK_INTERACTIVE, 1);
    int b = TaskSpawnFn(&filer, "FILER", TASK_INTERACTIVE, 1);

    TaskSleep(50);
    if (a <= 0 || b <= 0 || spins == 0 || sizes == 0) {
        return -2;
    }
    return a * 64 + b;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
