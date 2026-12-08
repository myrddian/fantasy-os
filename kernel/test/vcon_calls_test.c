/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include "../input.h"

/* The console calls (spec/abi/kernel-v5.md#the-console-calls) where tests/integration/kernel/
 * vcon.sh cannot reach: the FIFO's pointer events, a creator's end and running out of consoles.
 * Each test gives back the pool pages it takes. */

#define POINTER_MOVE 0x02001405u
#define POINTER_BUTTON 0x03010001u

static volatile int32_t made;
static volatile int32_t reader;

static uint32_t pool_used(void)
{
    KMemInfo info;

    MemInfo(&info);
    return info.pool_pages_used;
}

static uint32_t pending(int32_t console)
{
    uint32_t n;

    kernel_lock();
    n = input_pending(console);
    kernel_unlock();
    return n;
}

static void put(uint32_t event)
{
    kernel_lock();
    input_queue_put(event);
    kernel_unlock();
}

static void sleep_long(void)
{
    TaskSleep(100000);
}

static void read_char(void)
{
    GetChar();
}

/* The FIFO's pointer events reach the shown console only while it has opted in, and a task
 * started on a new console takes its input. */
bool test_vcon_calls_pointer(void)
{
    uint32_t used = pool_used();
    int32_t id = ConCreate(0, 0);
    int32_t sleeper;

    CHECK(id > VCON_SYSTEM && vcon_get(id)->width == 80 && vcon_get(id)->height == 30);
    CHECK(ConChildren(id) == 0);
    sleeper = TaskSpawnFn(&sleep_long, "sleeper", TASK_SYSTEM, 1);
    CHECK(sleeper > 0 && ConChildren(0) == 0 && task_get((uint32_t)sleeper)->vcon->id == id);
    CHECK(ConShow(id) == 0 && vcon_shown() == id);
    put(POINTER_MOVE);
    CHECK(pending(id) == 0u && ConPointer(id, 1) == 0);
    put(POINTER_MOVE);
    put(POINTER_BUTTON);
    CHECK(pending(id) == 2u && ConPointer(id, 0) == 0);
    put(POINTER_MOVE);
    CHECK(pending(id) == 2u && ConPush(id, POINTER_MOVE) == KERR_NO_SPACE);
    CHECK(TaskKill(sleeper) == 0 && TaskWait(sleeper) == -1);
    CHECK(ConFree(id) == 0 && vcon_get(id) == NULL && vcon_shown() == VCON_SYSTEM);
    return pool_used() == used;
}

/* Makes a console, shows it, starts a reader on it and sleeps. */
static void creator(void)
{
    made = ConCreate(20, 4);
    ConShow(made);
    ConChildren(made);
    reader = TaskSpawnFn(&read_char, "reader", TASK_SYSTEM, 1);
    TaskSleep(100000);
}

/* Waits up to a second for the creator's reader to block in GetChar: how long the creator takes
 * to get there depends on the code generator, so the test does not assume a fixed sleep. */
static void wait_reader_blocked(void)
{
    uint32_t ms;

    for (ms = 0; ms < 1000u; ms += MS_PER_TICK) {
        if (reader > 0 && kernel_task_table[reader].state == TASK_BLOCKED) {
            return;
        }
        TaskSleep(MS_PER_TICK);
    }
}

/* A console goes when the task that made it ends, the system console is shown again, and a task
 * reading on it carries on on the system console. */
bool test_vcon_calls_creator_end(void)
{
    uint32_t used = pool_used();
    int32_t maker;

    made = 0;
    reader = 0;
    maker = TaskSpawnFn(&creator, "creator", TASK_SYSTEM, 1);
    wait_reader_blocked();
    CHECK(maker > 0 && made > VCON_SYSTEM && vcon_shown() == made && reader > 0);
    CHECK(kernel_task_table[reader].state == TASK_BLOCKED && ConFree(made) == KERR_NOT_FOUND);
    CHECK(TaskKill(maker) == 0 && TaskWait(maker) == -1);
    CHECK(vcon_get(made) == NULL && vcon_shown() == VCON_SYSTEM);
    TaskSleep(20);
    CHECK(task_get((uint32_t)reader)->vcon == vcon_get(VCON_SYSTEM));
    CHECK(kernel_task_table[reader].state == TASK_BLOCKED);
    CHECK(TaskKill(reader) == 0 && TaskWait(reader) == -1);
    return pool_used() == used;
}

/* ConCreate gives -3 once all 64 consoles exist. An 80 x 30 console's input fits in its grid's
 * second page, and the largest console takes 5 pages, its grid's 4 and one for its input. */
bool test_vcon_calls_exhaust(void)
{
    uint32_t used = pool_used();
    int32_t ids[VCON_CAPACITY];
    int32_t n = 0;
    int32_t i;

    ids[0] = ConCreate(0, 0);
    CHECK(ids[0] > VCON_SYSTEM && pool_used() == used + 2u && ConFree(ids[0]) == 0);
    while (n < VCON_CAPACITY && (ids[n] = ConCreate(128, 64)) > 0) {
        n++;
    }
    CHECK(n == VCON_CAPACITY - 1 && ids[n] == KERR_NO_SPACE);
    CHECK(pool_used() == used + 5u * (uint32_t)n);
    for (i = 0; i < n; i++) {
        CHECK(ConFree(ids[i]) == 0);
    }
    return pool_used() == used;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
