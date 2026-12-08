/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "console_bench.h"

/* The scene lease phases of the console benchmark (kernel-v6.md#the-scene-lease), run while the
 * bench task owns graphics. The host records each phase's clocks and its longest span with
 * interrupts off; nothing is checked.
 *
 * - 26: SceneLease from the owner and SceneReturn from the lessee, a task of the same priority,
 *   SCENE_COUNT times each, with the yields between them that hand the turn over.
 * - 27: TaskKill of a lessee that holds the lease, whose task end returns it: to set against
 *   phase 19, a task not held. */

#define SCENE_COUNT 50u

typedef int32_t (*LeaseFn)(int32_t task);
typedef int32_t (*ReturnFn)(void);

static LeaseFn lease_fn;
static ReturnFn return_fn;
static ReturnFn lessee_fn;
static volatile uint32_t returns;

/* Gives the lease back each time it holds it, until it is killed. */
static void returning_lessee(void)
{
    int32_t me = TaskId();

    for (;;) {
        if (lessee_fn() == me) {
            return_fn();
            returns++;
        }
        TaskYield();
    }
}

static void bench_lease_round(int32_t lessee)
{
    for (uint32_t i = 0; i < SCENE_COUNT; i++) {
        while (lease_fn(lessee) != 0) {
            TaskYield();
        }
        while (lessee_fn() != 0) {
            TaskYield();
        }
    }
}

void bench_scene(void)
{
    int32_t lessee;

    lease_fn = (LeaseFn)bench_export("SceneLease");
    return_fn = (ReturnFn)bench_export("SceneReturn");
    lessee_fn = (ReturnFn)bench_export("SceneLessee");
    if (lease_fn == NULL || return_fn == NULL || lessee_fn == NULL) {
        return;
    }
    lessee = TaskSpawnFn(&returning_lessee, "lessee", TASK_SYSTEM, 1);
    bench_phase(26);
    bench_lease_round(lessee);
    bench_phase(0);
    return_fn = lessee_fn; /* from now on the lessee only reads, so the kill finds it leased */
    TaskSleep(10);
    lease_fn(lessee);
    bench_phase(27);
    TaskKill(lessee);
    bench_phase(0);
    TaskWait(lessee);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
