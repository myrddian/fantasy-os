/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fs.h"

/* The filesystem owner keeps the sector buffer through completion and copy. Only
 * early boot and non-schedulable kernel contexts must observe the device directly. */
enum { DISK_IDLE, DISK_BUSY, DISK_COMPLETE, DISK_INVALID };
enum { COMMAND_ACKNOWLEDGE, COMMAND_READ, COMMAND_WRITE };

static Task *disk_waiter;
#define SECTOR_WORDS 128u /* SECTOR_BYTES / 4, written out: cons32cc folds no constants */

static volatile uint32_t *const buffer = (volatile uint32_t *)CONS32_DISK_BUFFER;

/* Called with scheduling locked. A previous sticky IRQ can arrive while a new
 * command is still busy. Only a terminal controller status releases the owner. */
void disk_interrupt(void)
{
    *CONS32_IRQ_ACK = IRQ_DISK_READY;
    if (disk_waiter != NULL && *CONS32_DISK_STATUS != DISK_BUSY) {
        *CONS32_IRQ_ENABLE &= ~IRQ_DISK_READY;
        if (task_blocked(disk_waiter)) {
            sched_ready(disk_waiter);
        }
        disk_waiter = NULL;
    }
}

void disk_waiter_end(Task *task)
{
    if (disk_waiter == task) {
        disk_waiter = NULL;
        *CONS32_IRQ_ENABLE &= ~IRQ_DISK_READY;
    }
}

static uint32_t settle(void)
{
    uint32_t status = *CONS32_DISK_STATUS;
    if (status != DISK_BUSY) {
        return status;
    }
    Task *self = sched_current();
    if (sched_can_block_locked() && fs_call_active(self)) {
        do {
            disk_waiter = self;
            *CONS32_IRQ_ENABLE |= IRQ_DISK_READY;
            self->entry->state = TASK_BLOCKED;
            Schedule();
            status = *CONS32_DISK_STATUS;
        } while (status == DISK_BUSY);
        disk_waiter_end(self);
        return status;
    }
    while (status == DISK_BUSY) {
        status = *CONS32_DISK_STATUS;
    }
    return status;
}

/* Brings the disk to the idle status, acknowledging what an earlier command left. Each command
 * also ends with it, so a status is left behind only by a command that never finished. */
int32_t disk_idle_locked(void)
{
    uint32_t status = settle();

    if (status == DISK_BUSY) {
        return KERR_IO;
    }
    if (status != DISK_IDLE) {
        *CONS32_DISK_COMMAND = COMMAND_ACKNOWLEDGE;
    }
    return 0;
}

/* Runs command on lba from the idle status and waits for it to complete. */
static int32_t transfer(uint32_t lba, uint32_t command)
{
    *CONS32_DISK_LBA = lba;
    *CONS32_DISK_COMMAND = command;
    return settle() == DISK_COMPLETE ? 0 : KERR_IO;
}

/* Scheduled raw kernel callers use the same ownership as ordinary filesystem calls. */
static bool lock_sector(void)
{
    kernel_lock();
    if (!fs_call_active(sched_current()) && sched_can_block_locked()) {
        fs_enter();
        return true;
    }
    return false;
}

static void unlock_sector(bool acquired)
{
    if (acquired) {
        fs_leave();
    }
    kernel_unlock();
}

int32_t disk_read(uint32_t lba, Sector *sector)
{
#if __CONS32_PROFILE__
    /* Keep the scalar access and fault behavior for destinations outside an aligned RAM span. */
    if (((uint32_t)sector & 3u) == 0 && fs_check_buffer(sector, SECTOR_BYTES) == 0) {
        return disk_read_words(lba, sector->words);
    }
#endif
    int32_t result;
    uint32_t i;

    bool acquired = lock_sector();
    result = disk_idle_locked();
    if (result == 0) {
        result = transfer(lba, COMMAND_READ);
    }
    if (result == 0) {
        for (i = 0; i < SECTOR_WORDS; i++) {
            sector->words[i] = buffer[i];
        }
    }
    disk_idle_locked();
    unlock_sector(acquired);
    return result;
}

#if __CONS32_PROFILE__
/* Kernel sectors and pinned file destinations use the CPU's checked block transfer. A short
 * transfer leaves the same remaining words for the scalar path to finish. */
int32_t disk_read_words(uint32_t lba, uint32_t *out)
{
    bool acquired = lock_sector();
    int32_t result = disk_idle_locked();
    if (result == 0) {
        result = transfer(lba, COMMAND_READ);
    }
    if (result == 0) {
        uint32_t left = __builtin_movew(out, buffer, SECTOR_WORDS);
        for (uint32_t i = SECTOR_WORDS - left; i < SECTOR_WORDS; i++) {
            out[i] = buffer[i];
        }
    }
    disk_idle_locked();
    unlock_sector(acquired);
    return result;
}
#endif

int32_t disk_write(uint32_t lba, const Sector *sector)
{
    int32_t result;
    uint32_t i;

    bool acquired = lock_sector();
    result = disk_idle_locked();
    if (result == 0) {
        for (i = 0; i < SECTOR_WORDS; i++) {
            buffer[i] = sector->words[i];
        }
        result = transfer(lba, COMMAND_WRITE);
    }
    disk_idle_locked();
    unlock_sector(acquired);
    return result;
}

/* The medium's size in sectors, its read-only SECTORS register. */
uint32_t disk_sectors(void)
{
    return *CONS32_DISK_SECTORS;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
