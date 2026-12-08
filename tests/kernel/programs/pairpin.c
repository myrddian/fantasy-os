/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>
#include <stddef.h>

#define PAGE_BYTES 4096u

static uint32_t shared;
static volatile int32_t ready;

static void holder(void)
{
    ready = PairArenaConfigure(shared) == 0 ? 1 : -1;
    while (ready == 1) {
        TaskSleep(10);
    }
}

static void give_shared(void)
{
    PagesGive(shared);
}

/* Each task of a program can pin its shared run. A different thread's PagesGive fails with
 * KERR_BAD_RUN while another binding exists, with the run and binding intact. */
int main(void)
{
    KTaskMem memory;
    int32_t argc;
    char **argv = TaskArgv(&argc);
    uint32_t other = PagesTake(1);
    uint32_t code = PagesTakeCode(2);
    int32_t held;
    int32_t giver;

    shared = PagesTake(2);
    if (shared == 0 || other == 0 || code == 0 || argv == NULL || argc != 1 ||
        TaskMem(TaskId(), &memory) != 0) {
        return 1;
    }
    if (PairArenaConfigure(shared + PAGE_BYTES) != KERR_INVALID ||
        PairArenaConfigure(shared + 1u) != KERR_INVALID ||
        PairArenaConfigure(0xFFFFF000u) != KERR_INVALID ||
        PairArenaConfigure(memory.heap_base) != KERR_INVALID ||
        PairArenaConfigure((uint32_t)argv) != KERR_INVALID ||
        PairArenaConfigure(code) != KERR_INVALID || PairArenaConfigure(shared) != 0 ||
        PairArenaConfigure(other) != KERR_BUSY || PairArenaConfigure(shared) != 0) {
        return 2;
    }
    held = TaskSpawnFn(holder, "PAIRHOLDER", TASK_BACKGROUND, 1);
    if (held < 0) {
        return 3;
    }
    while (ready == 0) {
        TaskSleep(10);
    }
    if (ready != 1 || PairArenaConfigure(0) != 0) {
        return 4;
    }

    /* Only the other thread pins it now. Its kill retires that last binding. */
    *(uint32_t *)shared = 0xD150FA11u;
    giver = TaskSpawnFn(give_shared, "PAIRGIVER", TASK_BACKGROUND, 1);
    if (giver < 0 || TaskWait(giver) != KERR_BAD_RUN || *(uint32_t *)shared != 0xD150FA11u ||
        TaskKill(held) != 0 || TaskWait(held) != -1) {
        return 5;
    }
    PagesGive(shared);
    PagesGive(other);
    PagesGive(code);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
