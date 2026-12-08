/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include "../fs.h"
#include "../seq_internal.h"

#include <string.h>

#if __CONS32_PROFILE__
enum { FILE_BYTES = 1100, READER_PAGES = 16, READER_BYTES = READER_PAGES * PAGE_SIZE };

static const char filename[] = "/B.TXT"; /* Created by test_fat_files. */
static const char reader_file[] = "/BIN/CC";
static uint8_t file_data[FILE_BYTES];
static const uint32_t parked_list[] = {0x20000003u, 0, 0, 0};
static volatile uint32_t reader_base;
static volatile bool reader_returned;

static uint32_t generations(void)
{
    uint32_t result = 0;
    if (seq_system_available(SEQ_AUTH_DISK)) {
        for (uint32_t i = 0; i < SEQ_CHANNELS; i++) {
            result += SEQ_BANK(i)[SQ_GENERATION];
        }
    }
    return result;
}

static bool direct_and_bounce(uint8_t *out)
{
    uint32_t before = generations();
    uint32_t increment = seq_system_available(SEQ_AUTH_DISK) ? 2u : 0u;

    memset(out, 0x6d, FILE_BYTES + 4u);
    CHECK(FileRead(filename, out, FILE_BYTES + 4u) == FILE_BYTES);
    CHECK(memcmp(out, file_data, FILE_BYTES) == 0 && out[FILE_BYTES] == 0x6d);
    CHECK(generations() - before == increment && *CONS32_DISK_STATUS == 0);
    before = generations();
    memset(out, 0x3c, FILE_BYTES + 4u);
    CHECK(FileRead(filename, out + 1, 2 * SECTOR_BYTES) == FILE_BYTES);
    CHECK(memcmp(out + 1, file_data, 2 * SECTOR_BYTES) == 0 && out[0] == 0x3c);
    CHECK(FileReadAt(filename, out, 550, SECTOR_BYTES + 3) == FILE_BYTES);
    CHECK(memcmp(out, file_data + SECTOR_BYTES + 3, 550) == 0);
    CHECK(FileReadAt(filename, out, SECTOR_BYTES, FILE_BYTES) == FILE_BYTES);
    CHECK(generations() == before && *CONS32_DISK_STATUS == 0);
    return true;
}

/* With all channels retained by admitted jobs, the same FileRead uses the CPU block path. */
static bool busy_fallback(uint8_t *out)
{
    SeqConfig config = {parked_list, 2, NULL, 0, 0, 0, 0, 0};
    int32_t handles[SEQ_CHANNELS];

    if (!seq_system_available(SEQ_AUTH_DISK)) {
        return true;
    }
    for (uint32_t i = 0; i < SEQ_CHANNELS; i++) {
        handles[i] = SeqOpen(&config);
        CHECK(handles[i] > 0);
    }
    uint32_t before = generations();
    memset(out, 0x19, FILE_BYTES + 4u);
    bool good = FileRead(filename, out, FILE_BYTES + 4u) == FILE_BYTES &&
                memcmp(out, file_data, FILE_BYTES) == 0 && out[FILE_BYTES] == 0x19 &&
                generations() == before && *CONS32_DISK_STATUS == 0;

    for (uint32_t i = 0; i < SEQ_CHANNELS; i++) {
        good = SeqClose((uint32_t)handles[i]) == 0 && good;
    }
    return good;
}

static void read_in_child(void)
{
    reader_base = PagesTake(READER_PAGES);
    if (reader_base != 0) {
        FileRead(reader_file, (uint8_t *)reader_base, READER_BYTES);
    }
    reader_returned = true;
}

/* The large read keeps its pin across a time slice, even if a sector finishes before
 * SeqWait blocks. The child can yield earlier while its file chain is still validated. */
static bool defer_reader_kill(int32_t task)
{
    for (uint32_t attempt = 0; attempt < 32u; attempt++) {
        TaskYield();
        kernel_lock();
        uint32_t state = kernel_task_table[task].state;
        bool pinned = disk_file_run_pinned(reader_base);
        if (pinned && (state == TASK_BLOCKED || state == TASK_READY)) {
            bool deferred = TaskKill(task) == 0 && kernel_task_table[task].state != TASK_FREE;
            kernel_unlock();
            return deferred;
        }
        kernel_unlock();
        if (state == TASK_FREE || reader_returned) {
            break;
        }
    }
    TaskKill(task);
    return false;
}

static bool kill_waiting_reader(void)
{
    if (!seq_system_available(SEQ_AUTH_DISK)) {
        return true;
    }
    CHECK(FileSize(reader_file) >= (int32_t)READER_BYTES);
    reader_base = 0;
    reader_returned = false;
    int32_t task = TaskSpawnFn(&read_in_child, "disk reader", TASK_SYSTEM, 1);
    CHECK(task > 0);
    CHECK(defer_reader_kill(task));
    CHECK(TaskWait(task) == -1 && !reader_returned && !disk_file_run_pinned(reader_base));
    CHECK(*CONS32_DISK_STATUS == 0);
    return true;
}

bool test_fat_disk_sequencer(void)
{
    uint32_t base = PagesTake(1);
    CHECK(base != 0);
    fat_pattern(file_data, 4, FILE_BYTES);
    bool good = direct_and_bounce((uint8_t *)base) && busy_fallback((uint8_t *)base) &&
                !disk_file_run_pinned(base) && kill_waiting_reader();
    PagesGive(base);
    return good;
}
#else
bool test_fat_disk_sequencer(void)
{
    return true;
}
#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
