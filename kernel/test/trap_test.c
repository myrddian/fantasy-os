/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include <string.h>

/* Trap delivery to the kernel (spec/abi/kernel-v1.md#traps): the crash record, the killed task
 * and the tasks that keep running. */

#define UNMAPPED 0x01000000u
#define REASON_HIGH_BITS 8u /* FFFFFFFF, the null page's word, as an instruction */
#define REASON_DIVIDE 9u
#define REASON_BUS_ERROR 12u
#define HEADROOM_MAX 320u /* bytes of return stack, more than a yield's deepest call chain needs */

/* Crash record word indexes (spec/abi/kernel-v1.md#crash-record). */
enum {
    RECORD_SEQUENCE = 0,
    RECORD_TASK = 1,
    RECORD_NAME = 2,
    RECORD_REASON = 6,
    RECORD_PC = 7,
    RECORD_IE = 16,
    RECORD_FAULT_ADDRESS = 17,
    RECORD_BACKTRACE_COUNT = 18,
    RECORD_BACKTRACE = 19
};

typedef void (*PutsFn)(const char *);
typedef void (*VoidFn)(void);
typedef int (*PrintFn)(const char *, ...);

extern char __bss_start[];

static volatile int zero;
static volatile int quotient;
static volatile uint32_t ticker;
static volatile uint32_t headroom;

static void tick_along(void)
{
    for (;;) {
        ticker++;
    }
}

static void divide_by_zero(void)
{
    quotient = 1 / zero;
}

static bool named(const char *want)
{
    return strcmp((const char *)&kernel_crash_record[RECORD_NAME], want) == 0;
}

/* Division by zero kills the task with -1 and records reason 9, the PC in the function and a
 * backtrace into the kernel. A background task runs on afterwards. */
bool test_trap_divide(void)
{
    const uint32_t *record = kernel_crash_record;
    uint32_t sequence = record[RECORD_SEQUENCE];
    uint32_t pc = (uint32_t)&divide_by_zero;
    int32_t other = TaskSpawnFn(&tick_along, "ticker", TASK_BACKGROUND, 1);
    int32_t id = TaskSpawnFn(&divide_by_zero, "divider", TASK_BACKGROUND, 1);
    uint32_t before;
    bool ok;

    ok = other > 0 && id > 0 && TaskWait(id) == -1;
    ok = ok && record[RECORD_SEQUENCE] == sequence + 1 && record[RECORD_TASK] == (uint32_t)id;
    ok = ok && named("divider") && record[RECORD_REASON] == REASON_DIVIDE;
    ok = ok && record[RECORD_PC] >= pc && record[RECORD_PC] < pc + 256u;
    ok = ok && record[RECORD_BACKTRACE_COUNT] >= 1 && record[RECORD_BACKTRACE] != 0;
    ok = ok && record[RECORD_BACKTRACE] < (uint32_t)__bss_start;
    before = ticker;
    TaskSleep(50);
    ok = ok && ticker != before && kernel_task_table[other].state != TASK_FREE;
    return TaskKill(other) == 0 && ok;
}

/* Recurses until less than floor's worth of return stack is left below this frame, then
 * yields. */
static void descend(uint32_t floor)
{
    volatile uint32_t here = 0;

    if ((uint32_t)&here >= floor) {
        descend(floor);
        return;
    }
    TaskYield();
}

/* Yields with only headroom bytes of its return stack left, so it may trap at any call on the
 * way into and through Schedule. Interrupts stay off, so no interrupt lands in what is left. */
static void yield_at_the_edge(void)
{
    kernel_lock();
    descend(slot_return_limit((uint32_t)TaskId()) + headroom);
    kernel_unlock();
}

static void return_at_once(void)
{
}

/* Tasks that yield with less and less return stack left trap at every call on the way, those
 * inside Schedule included, or yield and end. The scheduler goes on: the ticker beside them keeps
 * its turns, and a task spawned afterwards runs and ends. */
bool test_trap_schedule(void)
{
    int32_t other = TaskSpawnFn(&tick_along, "ticker", TASK_BACKGROUND, 1);
    uint32_t runs = 0;
    uint32_t traps = 0;
    uint32_t before;
    bool ok = other > 0;

    for (headroom = HEADROOM_MAX; ok && headroom > 0; headroom -= 4u) {
        int32_t code = TaskWait(TaskSpawnFn(&yield_at_the_edge, "edge", TASK_BACKGROUND, 1));

        ok = code == 0 || code == -1;
        traps += code == -1;
        runs++;
    }
    before = ticker;
    TaskSleep(50);
    ok = ok && traps > 0 && traps < runs && ticker != before;
    ok = ok && TaskWait(TaskSpawnFn(&return_at_once, "after", TASK_BACKGROUND, 1)) == 0;
    return TaskKill(other) == 0 && ok;
}

/* Reads an unmapped string inside the console export, which holds interrupts off. */
static void puts_unmapped(void)
{
    ((PutsFn)SymLookup("cons32_puts"))((const char *)UNMAPPED);
}

/* Prints through the export, then sees a tick, which needs interrupts on. Exits 0 when both
 * worked. */
static void print_and_tick(void)
{
    uint32_t start = TimeMs();
    uint32_t spins = 0;

    ((PrintFn)SymLookup("Print"))("console ok\n");
    while (TimeMs() == start && spins < 1000000u) {
        spins++;
    }
    TaskExit(TimeMs() != start ? 0 : 1);
}

/* A bus error inside the console export is recorded with IE 0 and the fault address, and the
 * next task can still print and be interrupted. */
bool test_trap_console(void)
{
    const uint32_t *record = kernel_crash_record;
    uint32_t sequence = record[RECORD_SEQUENCE];
    int32_t id = TaskSpawnFn(&puts_unmapped, "badputs", TASK_BACKGROUND, 1);
    bool ok;

    ok = id > 0 && TaskWait(id) == -1 && record[RECORD_SEQUENCE] == sequence + 1;
    ok = ok && named("badputs") && record[RECORD_REASON] == REASON_BUS_ERROR;
    ok = ok && record[RECORD_FAULT_ADDRESS] == UNMAPPED && record[RECORD_IE] == 0;
    return ok && TaskWait(TaskSpawnFn(&print_and_tick, "printer", TASK_BACKGROUND, 1)) == 0;
}

static volatile VoidFn null_function;

static void call_null(void)
{
    null_function();
}

/* A call through a NULL function pointer runs the null page, whose first word traps with reason
 * 8 at address 0, and the task ends with -1. */
bool test_trap_null_call(void)
{
    const uint32_t *record = kernel_crash_record;
    uint32_t sequence = record[RECORD_SEQUENCE];
    int32_t id = TaskSpawnFn(&call_null, "nullcall", TASK_BACKGROUND, 1);
    bool ok;

    ok = id > 0 && TaskWait(id) == -1 && record[RECORD_SEQUENCE] == sequence + 1;
    return ok && named("nullcall") && record[RECORD_REASON] == REASON_HIGH_BITS && record[RECORD_PC] == 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
