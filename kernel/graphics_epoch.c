/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "graphics_lend.h"

#include "timing.h"

/* The epoch and the owner's declarations (spec/abi/kernel-v9.md §The epoch and §Exports, Stage 8
 * ruling K11). The epoch counts the changes of the graphics owner since boot, modulo 2^32, on
 * both machines. graphics_set_owner raises it in the span under the lock that changes the
 * owner, so GraphicsEpoch and GraphicsOwned read with interrupts off are from one side of it. */

static __shared uint32_t epoch;
static bool restores[TASK_CAPACITY]; /* GraphicsRestores(1), per task slot */

/* One rise, and every GraphicsWait sleeper made ready to find it. Called with the lock held. */
void graphics_epoch_bump(void)
{
    epoch++;
#if __CONS32_PROFILE__
    graphics_waiters_wake();
#endif
}

uint32_t GraphicsEpoch(void)
{
    return epoch;
}

/* 1 for the owner itself; a thread of the owner's program reads 0. */
int32_t GraphicsOwned(void)
{
    return graphics_owner() == sched_current() ? 1 : 0;
}

/* The owner declares that it handles LOST itself, so a hold may keep it (owner decision D3).
 * Returns 0, -1 from a task that is not the owner, -4 for an on other than 0 or 1. */
int32_t GraphicsRestores(int32_t on)
{
    int32_t result = 0;

    if (on != 0 && on != 1) {
        return KERR_INVALID;
    }
    kernel_lock();
    Task *task = sched_current();
    if (graphics_owner() != task) {
        result = KERR_NOT_FOUND;
    } else {
        restores[task->entry->id] = on != 0;
    }
    kernel_unlock();
    return result;
}

bool graphics_restores(const Task *task)
{
    return restores[task->entry->id];
}

/* The flag is cleared at the task's end, as every per-task flag. */
void graphics_restores_end(const Task *task)
{
    restores[task->entry->id] = false;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
