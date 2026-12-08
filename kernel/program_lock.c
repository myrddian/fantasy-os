/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "kernel.h"

#define PROGRAM_LOCK_MAX 16u /* the ProgramLock levels a task may hold */

/* The C library's heap lock (spec/abi/kernel-v2.md#program-lock). Today it is the kernel lock,
 * which on one CPU with timer preemption keeps every other task out. The task counts its own
 * levels apart from the kernel's, so an unlock it does not hold, or a 17th level, is caught and
 * ends it with -4: task_end ends the running task for good and never returns here. */
void ProgramLock(void)
{
    kernel_lock();
    if (sched_running->program_depth == PROGRAM_LOCK_MAX) {
        task_end(sched_running, KERR_INVALID);
        return;
    }
    sched_running->program_depth++;
}

void ProgramUnlock(void)
{
    kernel_lock();
    if (sched_running->program_depth == 0) {
        task_end(sched_running, KERR_INVALID);
        return;
    }
    sched_running->program_depth--;
    kernel_unlock();
    kernel_unlock();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
