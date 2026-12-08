/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "timing.h"

/* The owner holds a cooperative claim until task_release. MMIO remains available to standalone
 * programs. The kernel keeps no pointers to guest code and runs the cleanup with the lock held. */
static Task *owner;

int32_t SoundAcquire(void)
{
    Task *current;
    int32_t result = 0;

    kernel_lock();
    current = sched_current();
    if (current->entry->id == 0) {
        result = KERR_INVALID;
    } else if (owner != NULL && owner != current) {
        result = KERR_BUSY;
    } else {
        owner = current;
    }
    kernel_unlock();
    return result;
}

#if __CONS32_PROFILE__
bool sound_owned(const Task *task)
{
    return owner == task;
}
#endif

static void silence(void)
{
    uint32_t index;

    for (index = 0; index < 8; index++) {
        *CONS32_CHANNEL_CONTROL(index) = 0;
        *CONS32_VOICE_CONTROL(index) = 0;
    }
    *CONS32_SOUND_FILTER_MODE = 0;
}

void sound_task_end(Task *task)
{
    if (owner != task) {
        return;
    }
    silence();
    owner = NULL;
}

/* The hold of a lent screen's borrower (spec/abi/kernel-v6.md#the-hold-key) silences sound as
 * task end does and frees the claim, so the lender may take it. A SoundWait of task ends with
 * KERR_BUSY, since no sound interrupt comes once silenced. Returns whether task held the claim. */
bool sound_hold(Task *task)
{
    if (owner != task) {
        return false;
    }
    silence();
    owner = NULL;
#if __CONS32_PROFILE__
    sound_wait_end(task);
#endif
    return true;
}

/* GraphicsResume gives a resumed task back the claim the hold took, unless another task has
 * taken it since. */
void sound_resume(Task *task)
{
    if (owner == NULL) {
        owner = task;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
