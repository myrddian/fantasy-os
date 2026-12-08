/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

/* ProgramLock and ProgramUnlock, the C library's heap lock (spec/abi/kernel-v2.md#program-lock).
 * The nesting tests call them through their shims, as a program does. Interrupts are off while
 * TimeMs stands still for longer than a tick, because only the timer interrupt advances it. */

#define TICKS_OFF 3u /* the ticks a stretch spans that must see no interrupt */

typedef void (*KCall)(void);

static KCall program_lock;
static KCall program_unlock;

/* The iterations of time_moves's loop that one tick lasts, from one tick's start to the next. */
static uint32_t loops_per_tick(void)
{
    uint32_t t = TimeMs();
    uint32_t n = 0;

    while (TimeMs() == t) {
    }
    t = TimeMs();
    while (TimeMs() == t) {
        n++;
    }
    return n;
}

/* Whether TimeMs moves during loops iterations, which last loops / loops_per_tick ticks. */
static bool time_moves(uint32_t loops)
{
    uint32_t start = TimeMs();
    bool moved = false;
    uint32_t i;

    for (i = 0; i < loops; i++) {
        if (TimeMs() != start) {
            moved = true;
        }
    }
    return moved;
}

static bool find_calls(void)
{
    program_lock = (KCall)SymLookup("ProgramLock");
    program_unlock = (KCall)SymLookup("ProgramUnlock");
    return program_lock != NULL && program_unlock != NULL;
}

/* Lock, lock, unlock leaves interrupts off; the second unlock turns them on. */
bool test_lock_nesting(void)
{
    uint32_t loops;
    bool inner;
    bool outer;

    CHECK(find_calls());
    loops = TICKS_OFF * loops_per_tick();
    CHECK(loops > 0 && time_moves(loops));
    program_lock();
    program_lock();
    inner = time_moves(loops);
    program_unlock();
    outer = time_moves(loops);
    program_unlock();
    CHECK(!inner && !outer && time_moves(loops));
    return true;
}

static void unlock_unheld(void)
{
    program_unlock();
    TaskExit(0);
}

/* A ProgramUnlock that the calling task does not hold ends it with -4, and the kernel runs on. */
bool test_lock_unheld(void)
{
    CHECK(find_calls());
    CHECK(TaskWait(TaskSpawnFn(&unlock_unheld, "UNHELD", TASK_INTERACTIVE, 1)) == KERR_INVALID);
    CHECK(time_moves(TICKS_OFF * loops_per_tick()));
    return true;
}

#define LOCK_LEVELS 16u /* the levels a task may hold */

static bool levels_balanced;

/* Takes and gives back the most levels, then takes one more than that. */
static void lock_too_deep(void)
{
    uint32_t i;

    for (i = 0; i < LOCK_LEVELS; i++) {
        program_lock();
    }
    for (i = 0; i < LOCK_LEVELS; i++) {
        program_unlock();
    }
    levels_balanced = true;
    for (i = 0; i <= LOCK_LEVELS; i++) {
        program_lock();
    }
    TaskExit(0);
}

/* 16 levels nest; a 17th ProgramLock ends the task with -4, and the kernel runs on. */
bool test_lock_overflow(void)
{
    CHECK(find_calls());
    levels_balanced = false;
    CHECK(TaskWait(TaskSpawnFn(&lock_too_deep, "DEEP", TASK_INTERACTIVE, 1)) == KERR_INVALID);
    CHECK(levels_balanced && time_moves(TICKS_OFF * loops_per_tick()));
    return true;
}

static void unlock_kernel_level(void)
{
    kernel_lock();
    program_unlock();
    TaskExit(0);
}

/* The check counts the task's ProgramLock levels apart from its kernel lock levels: a
 * ProgramUnlock made holding only a kernel level ends the task with -4. */
bool test_lock_kernel_level(void)
{
    CHECK(find_calls());
    CHECK(TaskWait(TaskSpawnFn(&unlock_kernel_level, "KLEVEL", TASK_INTERACTIVE, 1)) == KERR_INVALID);
    CHECK(time_moves(TICKS_OFF * loops_per_tick()));
    return true;
}

/* BIGCLEAR's large calloc and realloc clear and copy with interrupts on: TimeMs advances across
 * each. */
bool test_lock_clear_outside(void)
{
    CHECK(TaskWait(TaskRun("/BIN/TST/BIGCLEAR", TASK_INTERACTIVE)) == 0);
    return true;
}

/* HEAPLOCK's two threads churn 1,000 blocks each through the program's one heap while the timer
 * preempts them. Every block keeps its contents, the program exits 0, and the pool goes back to
 * what it was. */
bool test_lock_heap_threads(void)
{
    LoadSnapshot before;

    load_snapshot(&before);
    CHECK(TaskWait(TaskRun("/BIN/TST/HEAPLOCK", TASK_INTERACTIVE)) == 0);
    CHECK(load_unchanged(&before));
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
