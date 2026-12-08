/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// FILL, for the shell's restart test. It spawns sleeping threads until the task table is full and
// TaskSpawnFn returns -7. Then its thread SWAP, at system priority, kills the shell and takes the
// shell's slot at once, so the kernel cannot start a new shell (-7). Three seconds later SWAP
// ends, which frees a slot, and FILL's other threads sleep for ever.
#include <kernel.h>
#include <string.h>

static U0 Rest()
{
    for (;;) {
        TaskSleep(1000);
    }
}

static I32 FindShell()
{
    KTaskInfo info;
    I32 id;

    for (id = 1; id < 64; id++) {
        if (TaskInfo(id, &info) == 0 && strcmp(info.name, "SHELL") == 0) {
            return id;
        }
    }
    return -1;
}

// At system priority the kernel task, which waits for the shell, cannot run between the kill and
// the spawn.
static U0 Swap()
{
    TaskKill(FindShell);
    "FILL took slot %d\n", TaskSpawnFn(&Rest, "REST", TASK_BACKGROUND, 1);
    TaskSleep(3000);
    "FILL frees task %d\n", TaskId;
}

I32 main()
{
    I32 threads = 0;
    I32 last = 0;
    I32 id;

    while ((id = TaskSpawnFn(&Rest, "REST", TASK_BACKGROUND, 1)) > 0) {
        last = id;
        threads++;
    }
    "FILL holds %d threads, error %d\n", threads, id;
    TaskKill(last);
    TaskSpawnFn(&Swap, "SWAP", TASK_SYSTEM, 1);
    Rest;
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
