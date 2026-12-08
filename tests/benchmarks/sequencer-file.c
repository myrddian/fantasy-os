/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <kernel.h>
#include <string.h>

#include "../../kernel/seq_abi.h"

/* Reserved result words in this fixture, following the console benchmark at 0x1100. */
#define RESULT ((volatile uint32_t *)0x1100u)
#define FILE_BYTES 32768u

enum { READY = 1, RUNNING, DONE, FAILED, VERIFYING };
enum { MODE_FILE, MODE_NATIVE, MODE_UNALIGNED, MODE_SMALL, MODE_ROW, MODE_SECTOR, MODE_PAGE };

typedef int32_t (*OpenFn)(const SeqConfig *config);
typedef int32_t (*CloseFn)(uint32_t handle);

static volatile uint32_t worker_count;

static void worker(void)
{
    while (true) {
        worker_count++;
    }
}

static bool hold_channels(int32_t *jobs)
{
    static const uint32_t list[] = {0x20000000u, 0x7fffffffu, 0, 0};
    SeqConfig config = {list, 2, NULL, 0, 0, 0, 0, 0};
    OpenFn open = (OpenFn)SymLookup("SeqOpen");
    if (open == NULL) {
        return false;
    }
    for (uint32_t i = 0; i < 4; i++) {
        jobs[i] = open(&config);
        if (jobs[i] <= 0) {
            return false;
        }
    }
    return true;
}

static uint8_t expected_byte(uint32_t index)
{
    return (uint8_t)(index * 73u + (index >> 5) * 17u + 9u);
}

static bool result_valid(const uint8_t *bytes, uint32_t count, uint32_t *hash)
{
    uint32_t digest = 2166136261u;
    for (uint32_t i = 0; i < count; i++) {
        if (bytes[i] != expected_byte(i)) {
            return false;
        }
        digest = (digest ^ bytes[i]) * 16777619u;
    }
    *hash = digest;
    return true;
}

static uint32_t read_size(uint32_t mode)
{
    switch (mode) {
    case MODE_SMALL:
        return 73;
    case MODE_ROW:
        return 160;
    case MODE_SECTOR:
        return 512;
    case MODE_PAGE:
        return 4096;
    default:
        return FILE_BYTES;
    }
}

static bool file_bench(uint32_t mode, bool contend)
{
    uint32_t base = PagesTake(9);
    uint32_t count = read_size(mode);
    uint32_t offset = mode == MODE_UNALIGNED ? 1u : 0u;
    int32_t jobs[4];
    int32_t task = -1;
    uint32_t hash;
    if (base == 0 || (mode == MODE_NATIVE && !hold_channels(jobs))) {
        return false;
    }
    uint8_t *bytes = (uint8_t *)base + offset;
    memset((void *)base, 0x54, count + offset + 1u);
    if (contend) {
        task = TaskSpawnFn(&worker, "bench worker", TASK_BACKGROUND, 1);
        if (task <= 0) {
            return false;
        }
        TaskSleep(1);
        if (worker_count == 0) {
            return false;
        }
    }
    RESULT[0] = READY;
    while ((*CONS32_MAILBOX_STATUS & 1u) == 0) {
    }
    (void)*CONS32_MAILBOX_RECEIVE;
    uint32_t work_before = worker_count;
    RESULT[0] = RUNNING;
    uint32_t start = TimeEdges();
    int32_t size = FileRead("/SEQDATA.BIN", bytes, count);
    uint32_t elapsed = TimeEdges() - start;
    uint32_t work = worker_count - work_before;
    RESULT[0] = VERIFYING;
    if (task > 0 && (TaskKill(task) != 0 || TaskWait(task) != -1)) {
        return false;
    }
    if (size != FILE_BYTES || bytes[count] != 0x54 || (offset && bytes[-1] != 0x54) ||
        !result_valid(bytes, count, &hash)) {
        return false;
    }
    if (mode == MODE_NATIVE) {
        CloseFn close = (CloseFn)SymLookup("SeqClose");
        if (close == NULL) {
            return false;
        }
        for (uint32_t i = 0; i < 4; i++) {
            if (close((uint32_t)jobs[i]) != 0) {
                return false;
            }
        }
    }
    PagesGive(base);
    RESULT[1] = elapsed;
    RESULT[2] = work;
    RESULT[3] = hash;
    RESULT[4] = count;
    RESULT[0] = DONE;
    return true;
}

int main(int argc, char **argv)
{
    uint32_t mode = MODE_FILE;
    if (argc > 1 && strcmp(argv[1], "native") == 0) {
        mode = MODE_NATIVE;
    } else if (argc > 1 && strcmp(argv[1], "unaligned") == 0) {
        mode = MODE_UNALIGNED;
    } else if (argc > 1 && strcmp(argv[1], "small") == 0) {
        mode = MODE_SMALL;
    } else if (argc > 1 && strcmp(argv[1], "row") == 0) {
        mode = MODE_ROW;
    } else if (argc > 1 && strcmp(argv[1], "sector") == 0) {
        mode = MODE_SECTOR;
    } else if (argc > 1 && strcmp(argv[1], "page") == 0) {
        mode = MODE_PAGE;
    }
    if (!file_bench(mode, argc > 2 && strcmp(argv[2], "busy") == 0)) {
        RESULT[0] = FAILED;
        return 1;
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
