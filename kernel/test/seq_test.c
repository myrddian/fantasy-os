/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include "../seq_internal.h"

#if __CONS32_PROFILE__
static const uint32_t signal_list[] = {0x50000003u, 0, 0, 0};
static const uint32_t wait_list[] = {0x20000001u, 10000000u, 0x50000004u, 0, 0, 0};
static volatile int32_t child_handle;
static volatile bool sample_cancelled;

static void child_job(void)
{
    const SeqConfig config = {wait_list, 3, NULL, 0, 4, 0, 0, 0};
    SeqStatusInfo status;

    child_handle = SeqOpen(&config);
    if (child_handle > 0) {
        SeqWait((uint32_t)child_handle, 16, 0xffffffffu, &status);
    }
    TaskExit(90);
}

static bool wait_kill(void)
{
    SeqStatusInfo status;
    KMemInfo before, after;

    child_handle = 0;
    if (MemInfo(&before) != 0) {
        return false;
    }
    int32_t task = TaskSpawnFn(&child_job, "seq wait", TASK_BACKGROUND, 1);
    if (task <= 0) {
        return false;
    }
    for (uint32_t i = 0; i < 6 && child_handle == 0; i++) {
        TaskSleep(1);
    }
    bool foreign = child_handle > 0 && SeqStatus((uint32_t)child_handle, &status) == KERR_INVALID;
    return foreign && TaskKill(task) == 0 && TaskWait(task) == -1 &&
           SeqClose((uint32_t)child_handle) == KERR_INVALID && MemInfo(&after) == 0 &&
           after.pool_pages_used == before.pool_pages_used;
}

static void sample_job(void)
{
    uint32_t target = TimeEdges() + 800000u;
    uint32_t pairs[] = {0x20000005u, target, SEQ_SAMPLE_BATCH | 1u, 0,
                        SEQ_SAMPLE_STORE | (6u << 22) | 79u, 0,
                        0x20000005u, target + 16000000u, SEQ_SAMPLE_BATCH, 0, 0, 0};
    SeqConfig config = {pairs, 6, NULL, 0, 0, SEQ_AUTH_SOUND | (1u << SEQ_AUTH_SAMPLE_SHIFT), 0, 0};
    SeqStatusInfo status;
    if (SoundAcquire() != 0) {
        TaskExit(91);
    }
    int32_t first = SeqOpen(&config);
    if (first <= 0 || SeqOpen(&config) != KERR_BUSY) {
        TaskExit(92);
    }
    SleepUntil(target + 4096u);
    if (SeqStopStatus((uint32_t)first, &status) != 0 || status.state != 10 ||
        status.progress != 1 || status.pc != 3 || *CONS32_CHANNEL_PAN(0) != 79u ||
        SeqStatus((uint32_t)first, &status) != KERR_INVALID) {
        TaskExit(93);
    }
    pairs[1] = TimeEdges() + 16000000u;
    pairs[7] = pairs[1] + 16000000u;
    child_handle = SeqOpen(&config);
    sample_cancelled = true;
    if (child_handle > 0) {
        SeqWait((uint32_t)child_handle, SEQ_EVENT_DONE, 0xffffffffu, &status);
    }
    TaskExit(94);
}

static bool sample_lifecycle(void)
{
    if (!seq_sample_available()) {
        return true;
    }
    KMemInfo before, after;
    SeqStatusInfo status;
    child_handle = 0;
    sample_cancelled = false;
    if (MemInfo(&before) != 0) {
        return false;
    }
    int32_t task = TaskSpawnFn(&sample_job, "seq sample", TASK_BACKGROUND, 1);
    if (task <= 0) {
        return false;
    }
    for (uint32_t i = 0; i < 20 && !sample_cancelled; i++) {
        TaskSleep(10);
    }
    bool ready = sample_cancelled && child_handle > 0;
    bool foreign = ready && SeqStopStatus((uint32_t)child_handle, &status) == KERR_INVALID;
    bool killed = TaskKill(task) == 0 && TaskWait(task) == -1;
    return foreign && killed && MemInfo(&after) == 0 && after.pool_pages_used == before.pool_pages_used;
}

bool test_seq_private_abi(void)
{
    SeqConfig config = {signal_list, 2, NULL, 0, 4, 0, 0, 0};
    SeqStatusInfo status;
    uint32_t base, bytes;

    if (SymLookup("SeqFinish") == 0 || SeqOpen(NULL) != KERR_INVALID) {
        return false;
    }
    if (!seq_available()) {
        return SeqOpen(&config) == KERR_BUSY && (*CONS32_IRQ_ENABLE & IRQ_SEQ) == 0;
    }
    config.authority = 4;
    if (SeqOpen(&config) != KERR_INVALID) {
        return false;
    }
    config.authority = SEQ_AUTH_SOUND;
    if (SeqOpen(&config) != KERR_NOT_FOUND) {
        return false;
    }
    config.authority = 0;
    int32_t handle = SeqOpen(&config);
    if (handle <= 0 || SeqData((uint32_t)handle, &base, &bytes) != 0 ||
        bytes != 4 || base == 0 || *(uint32_t *)base != 0) {
        return false;
    }
    bool ok = SeqWait((uint32_t)handle, 8, 50, &status) == 0 && (status.events & 8) &&
              SeqStatus((uint32_t)handle, &status) == 0 && (status.events & 8) == 0;
    ok = SeqClose((uint32_t)handle) == 0 && SeqStatus((uint32_t)handle, &status) == KERR_INVALID && ok;
    config.list = wait_list;
    config.list_count = 3;
    int32_t next = SeqOpen(&config);
    if (next <= 0) {
        return false;
    }
    ok = next != handle && SeqWait((uint32_t)next, 16, 1, &status) == 1 &&
         (status.events & 16) == 0 && ok;
    return SeqClose((uint32_t)next) == 0 && ok && wait_kill() && sample_lifecycle();
}
#else
bool test_seq_private_abi(void)
{
    return true;
}
#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
