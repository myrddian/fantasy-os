/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "sequencer-wav-fixture.h"

#include <kernel.h>

#define JOBS 120u
#define WORDS 4096u
#define PERIOD_EDGES 1600000u

static volatile uint32_t start;
static volatile bool stop;

static void checksum_load(void)
{
    uint32_t sample = 0;
    uint32_t hash = 2166136261u;
    while (!start && !stop) {
        TaskSleep(10);
    }
    for (uint32_t job = 0; job < JOBS && !stop; job++) {
        uint32_t release = job * PERIOD_EDGES;
        while (!stop && TimeEdges() - start < release) {
            TaskSleep(10);
        }
        if (stop) {
            break;
        }
        for (uint32_t i = 0; i < WORDS; i++) {
            sample += 0x9e3779b9u;
            hash = (hash ^ (sample ^ (sample >> 11))) * 16777619u;
        }
        uint32_t service = TimeEdges() - start - release;
        if (service > RESULT[WORK_WORST_EDGES]) {
            RESULT[WORK_WORST_EDGES] = service;
        }
        RESULT[WORK_MISSES] += service > PERIOD_EDGES;
        RESULT[WORK_HASH] = hash;
        RESULT[WORK_JOBS] = job + 1;
    }
}

int32_t wav_load_spawn(void)
{
    return TaskSpawnFn(&checksum_load, "wav cpu load", TASK_INTERACTIVE, 1);
}

void wav_load_release(void)
{
    start = TimeEdges();
}

int32_t wav_load_join(int32_t worker)
{
    stop = true;
    return TaskWait(worker);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
