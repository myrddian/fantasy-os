/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "kernel.h"

/* Supervise a session program from the kernel task (spec/abi/kernel-v1.md#session). The program
 * runs as a task at interactive priority, named for its file, as the home task of console input,
 * and runs again whenever it ends. One that ends within a second is run again only after a
 * second's pause, and after five such ends in a row supervision gives up, so a program that
 * fails at once cannot flood the console or the disk. A run that finds no task slot (-7) or no
 * memory (-3) is tried again every second, for as long as it takes or for a number of tries.
 * session.c decides what runs and says why supervision stopped. */

#define RESTART_PAUSE_MS 1000u /* the pause before a retry, and what counts as a quick end */

/* Runs path, retrying while the system is full, at most tries times or for ever for 0. Returns
 * its id, or the code of the run that failed last. */
static int32_t start(const char *path, uint32_t tries)
{
    uint32_t tried = 0;

    for (;;) {
        int32_t id = TaskRun(path, TASK_INTERACTIVE);

        tried++;
        if ((id != KERR_TOO_MANY && id != KERR_NO_SPACE) || tried == tries) {
            return id;
        }
        TaskSleep(RESTART_PAUSE_MS);
    }
}

/* Runs path for as long as it keeps running. Returns the negative code of a run that failed, -7
 * and -3 included once full_tries runs in a row found the system full (never for 0), or
 * SUPERVISE_GAVE_UP after SUPERVISE_QUICK_ENDS quick ends in a row. */
int32_t kernel_supervise(const char *path, uint32_t full_tries)
{
    uint32_t quick_ends = 0;

    for (;;) {
        uint32_t started;
        int32_t id = start(path, full_tries);

        if (id < 0) {
            return id;
        }
        started = TimeMs();
        input_set_home(id);
        task_wait_session(id);
        if (TimeMs() - started >= RESTART_PAUSE_MS) {
            quick_ends = 0;
            continue;
        }
        quick_ends++;
        if (quick_ends == SUPERVISE_QUICK_ENDS) {
            return SUPERVISE_GAVE_UP;
        }
        TaskSleep(RESTART_PAUSE_MS);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
