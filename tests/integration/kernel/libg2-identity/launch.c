/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <kernel.h>

/* The session program of an identity disk with twins (plan ruling N4): on a V1 machine it runs
 * the LIBGFX twin, /BIN/TST/GFXID1, and on a V2 machine the LIBG2 twin, /BIN/TST/GFXID2, and
 * ends with the twin's exit code. */

#define SYSTEM_V2 0x8u /* SYSTEM_FEATURES bit 3 */

int32_t main(void)
{
    const char *path = (*CONS32_SYSTEM_FEATURES & SYSTEM_V2) != 0 ? "/BIN/TST/GFXID2" :
                                                                     "/BIN/TST/GFXID1";
    int32_t task = TaskRun(path, TASK_INTERACTIVE);

    if (task < 0) {
        Print("GFXID launch: %s did not start, error %d\n", path, task);
        return 1;
    }
    return TaskWait(task);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
