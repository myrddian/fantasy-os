/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fs.h"
#include "seq_internal.h"
#include "seq_policy.h"

#if __CONS32_PROFILE__
enum { DISK_INVALID = 3, SEQ_DONE = 9 };

#define DISK_WAIT_MS 20u
#define DISK_FINISHED (SEQ_EVENT_DONE | SEQ_EVENT_ERROR | SEQ_EVENT_CANCELLED)

/* The filesystem lock admits only one file reader. A physical pin survives the existing
 * program-to-waiting-thread metadata handover and remains held through CPU fallback. */
static Task *pin_owner;
static uint32_t pin_base;

bool disk_file_run_pinned(uint32_t base)
{
    return pin_base != 0 && pin_base == base;
}

bool disk_file_pin(uint32_t frame, uint8_t *out, uint32_t bytes)
{
    if ((uint32_t)out & 3u || bytes < SECTOR_BYTES ||
        !sched_trap_recoverable()) {
        return false;
    }
    kernel_lock();
    Task *task = sched_current();
    Task *program = calling_program(frame);
    uint32_t base = 0;
    if (pin_owner == NULL && fs_call_active(task) && program == task->owner) {
        base = heap_file_run(program, (uint32_t)out, bytes);
        if (base != 0) {
            pin_owner = task;
            pin_base = base;
        }
    }
    kernel_unlock();
    return base != 0;
}

/* Teardown calls here after revoking this task's channel and before freeing any pool run. */
void disk_file_task_end(const Task *task)
{
    if (pin_owner == task) {
        pin_owner = NULL;
        pin_base = 0;
    }
}

void disk_file_unpin(void)
{
    kernel_lock();
    disk_file_task_end(sched_current());
    kernel_unlock();
}

/* The file lock and physical pin cover admission, the IRQ wait, and either backend's final
 * destination write. Leave the scheduler unlocked during the wait so the idle task can park. */
int32_t disk_read_file(uint32_t lba, uint8_t *out)
{
    if (!seq_disk_preferred()) {
        return disk_read_words(lba, (uint32_t *)out);
    }
    kernel_lock();
    int32_t result = disk_idle_locked();
    int32_t handle = result == 0 ?
        seq_system_open(SEQ_AUTH_DISK, lba, (uint32_t)out, SECTOR_BYTES) : KERR_BUSY;
    kernel_unlock();
    if (result != 0) {
        return result;
    }
    if (handle <= 0) {
        return disk_read_words(lba, (uint32_t *)out);
    }

    SeqStatusInfo status;
    int32_t waited = SeqWait((uint32_t)handle, DISK_FINISHED, DISK_WAIT_MS, &status);
    bool copied = waited == 0 && status.state == SEQ_DONE && status.progress == SECTOR_BYTES / 4;
    kernel_lock();
    if (SeqClose((uint32_t)handle) != 0) {
        Panic("disk: lost sequencer job");
    }
    bool media_failed = *CONS32_DISK_STATUS >= DISK_INVALID;
    result = disk_idle_locked();
    kernel_unlock();
    if (result != 0 || media_failed) {
        return KERR_IO;
    }
    return copied ? 0 : disk_read_words(lba, (uint32_t *)out);
}
#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
