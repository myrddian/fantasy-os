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
