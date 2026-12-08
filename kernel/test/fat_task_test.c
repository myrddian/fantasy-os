/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include <stdlib.h>
#include <string.h>

#include "../fs.h"

/* Tasks that end inside the file system (spec/abi/kernel-v1.md#files-and-directories). They
 * run after fat_test.c's tests and before fat_full_test.c's in the sequence that
 * tests/integration/kernel/fat.sh replays: a trap leaves no lock or disk status behind, and a
 * kill waits for the call to end. */

#define UNMAPPED 0x01000000u
#define STATUS_COMPLETE 2u
#define KILL_CLUSTERS 60u
#define KILL_BYTES (KILL_CLUSTERS * SECTOR_BYTES)
#define KILL_SEED 13u

static Sector scratch;
static uint8_t *kill_data;
static volatile bool written;

/* The read completes, then the copy out of the buffer traps, so the task dies holding interrupts
 * off and leaves the disk's complete status unacknowledged. */
static void disk_trap(void)
{
    disk_read(fat_geometry.root_start, (Sector *)UNMAPPED);
}

/* Traps while it holds the file system lock, reading its path. A bad buffer cannot trap: the
 * calls reject a buffer outside RAM first (fat_test.c). */
static void file_trap(void)
{
    FileSize((const char *)UNMAPPED);
}

/* A task that traps inside the driver or a file call leaves no lock or disk status behind. */
bool test_fat_trap(void)
{
    int32_t id = TaskSpawnFn(&disk_trap, "baddisk", TASK_SYSTEM, 1);

    CHECK(id > 0 && TaskWait(id) == -1 && *CONS32_DISK_STATUS == STATUS_COMPLETE);
    CHECK(disk_read(fat_geometry.root_start, &scratch) == 0 && *CONS32_DISK_STATUS == 0);
    id = TaskSpawnFn(&file_trap, "badfile", TASK_SYSTEM, 1);
    CHECK(id > 0 && TaskWait(id) == -1);
    CHECK(FileSize("/A.TXT") == 300);
    return true;
}

/* Writes /K.DAT, 60 clusters, then waits if the kill was not delivered. */
static void kill_writer(void)
{
    FileWrite("/K.DAT", kill_data, KILL_BYTES);
    written = true;
    for (;;) {
        TaskSleep(1000);
    }
}

/* The writer is killed inside its FileWrite. The kill returns at once but the writer finishes
 * the call before it ends, so the file is whole and the table and its counters agree. */
static bool kill_inside_write(uint8_t *back)
{
    uint32_t before = fat_free_count();
    int32_t id = TaskSpawnFn(&kill_writer, "writer", TASK_BACKGROUND, 1);

    CHECK(id > 0);
    bool deferred = false;
    for (uint32_t tick = 0; tick < 30 && !written; tick++) {
        kernel_lock();
        if (fs_call_active(task_get(id))) {
            deferred = TaskKill(id) == 0 && kernel_task_table[id].state != TASK_FREE;
            kernel_unlock();
            break;
        }
        kernel_unlock();
        TaskSleep(MS_PER_TICK);
    }
    CHECK(deferred);
    CHECK(TaskWait(id) == -1 && !written);
    CHECK(fat_free_count() == before - KILL_CLUSTERS);
    CHECK(FileRead("/K.DAT", back, KILL_BYTES) == (int32_t)KILL_BYTES);
    CHECK(memcmp(back + KILL_BYTES - SECTOR_BYTES, kill_data + KILL_BYTES - SECTOR_BYTES,
                 SECTOR_BYTES) == 0);
    CHECK(FileDelete("/K.DAT") == 0 && fat_free_count() == before);
    return true;
}

bool test_fat_kill(void)
{
    uint8_t *back = malloc(KILL_BYTES);
    bool ok;

    kill_data = malloc(KILL_BYTES);
    CHECK(back != NULL && kill_data != NULL);
    fat_pattern(kill_data, KILL_SEED, KILL_BYTES);
    ok = kill_inside_write(back);
    free(back);
    free(kill_data);
    return ok;
}

/* DiskFree counts the free 512-byte data clusters: a 1,500-byte file takes 3, and deleting it
 * gives them back (spec/abi/kernel-v6.md#diskfree). */
bool test_disk_free(void)
{
    uint32_t before = DiskFree();

    CHECK(before == fat_free_count() && before >= 3u);
    CHECK(fat_write_pattern("/D.DAT", 21u, 1500u) == 0 && DiskFree() == before - 3u);
    CHECK(FileDelete("/D.DAT") == 0);
    return DiskFree() == before;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
