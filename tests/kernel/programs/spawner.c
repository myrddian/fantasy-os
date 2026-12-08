/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>

/* Spawns ShareGrow, which SHARE exports, and exits at once with the new task's id, or the error.
 * The task runs in SHARE's code, so it outlives this program (spec/abi/kernel-v2.md#page-runs). */

void ShareGrow(void);

int main(void)
{
    return TaskSpawnFn(&ShareGrow, "SHARED", TASK_INTERACTIVE, 1);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
