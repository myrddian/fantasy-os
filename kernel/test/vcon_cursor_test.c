/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include "../vcon.h"

/* ConCursor (spec/abi/kernel-v6.md#console-size-and-cursor), which reads any task's console. */

static volatile int32_t made;

static uint32_t pool_used(void)
{
    KMemInfo info;

    MemInfo(&info);
    return info.pool_pages_used;
}

/* Makes a console, puts its cursor at 7, 2 and sleeps. */
static void cursor_maker(void)
{
    made = ConCreate(20, 4);
    sched_current()->vcon = vcon_get(made);
    ConGoto(7, 2);
    TaskSleep(100000);
}

/* ConCursor reads another task's console, and gives -4 for a free id or a pointer outside RAM. */
bool test_vcon_cursor(void)
{
    uint32_t used = pool_used();
    int32_t x = -1;
    int32_t y = -1;
    int32_t task;

    made = 0;
    task = TaskSpawnFn(&cursor_maker, "cursor", TASK_SYSTEM, 1);
    while (made == 0) {
        TaskSleep(MS_PER_TICK);
    }
    TaskSleep(5 * MS_PER_TICK);
    CHECK(task > 0 && made > VCON_SYSTEM && ConCursor(made, &x, &y) == 0 && x == 7 && y == 2);
    CHECK(ConCursor(made, NULL, &y) == 0 && y == 2);
    CHECK(ConCursor(made, (int32_t *)0xF0000000u, NULL) == KERR_INVALID);
    CHECK(TaskKill(task) == 0 && TaskWait(task) == -1);
    CHECK(ConCursor(made, &x, NULL) == KERR_INVALID && ConCursor(0, NULL, NULL) == KERR_INVALID);
    return pool_used() == used;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
