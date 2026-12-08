/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include "../fs.h"

#define PROGRAM "/BIN/TST/TRAPGUARD"
#define CRASH_SEQUENCE 0u
#define CRASH_TASK 1u
#define CRASH_REASON 6u
#define CRASH_IE 16u
#define REASON_DIVIDE 9u

static bool clean_guard(int32_t id)
{
    const Task *task = task_get((uint32_t)id);

    return task->trap_guard.pc == 0 && task->trap_guard.recovery_entry == 0 &&
           task->trap_guard.reason_mask == 0 && task->trap_result.reason == 0 &&
           task->trap_result.pc == 0 && task->trap_result.npc == 0 &&
           task->trap_result.fault_address == 0 && task->trap_result.dsp == 0 &&
           task->trap_result.rsp == 0 && task->trap_result.fp == 0;
}

static int32_t run_guard(const char *mode)
{
    return TaskRunWith(PROGRAM, mode, TASK_INTERACTIVE, 0);
}

bool test_guard_recovery(void)
{
    LoadSnapshot baseline;
    uint32_t sequence = kernel_crash_record[CRASH_SEQUENCE];
    int32_t id;

    load_snapshot(&baseline);
    id = run_guard(NULL);
    CHECK(id > 0 && TaskWait(id) == 0 && clean_guard(id));
    CHECK(kernel_crash_record[CRASH_SEQUENCE] == sequence);
    baseline.symbols += 2; /* The withdrawn GuardFault and GuardForeign entries remain. */
    CHECK(load_unchanged(&baseline));
    return true;
}

static bool fatal_guard(const char *mode, uint32_t ie)
{
    uint32_t sequence = kernel_crash_record[CRASH_SEQUENCE];
    int32_t id = run_guard(mode);

    return id > 0 && TaskWait(id) == -1 && clean_guard(id) &&
           kernel_crash_record[CRASH_SEQUENCE] == sequence + 1u &&
           kernel_crash_record[CRASH_TASK] == (uint32_t)id &&
           kernel_crash_record[CRASH_REASON] == REASON_DIVIDE && kernel_crash_record[CRASH_IE] == ie;
}

bool test_guard_mismatch(void)
{
    uint32_t sequence;
    int32_t id;

    CHECK(fatal_guard("pc", 1) && fatal_guard("reason", 1));
    CHECK(fatal_guard("disarm", 1) && fatal_guard("ie", 0));
    CHECK(fatal_guard("unarmed", 1));

    /* A sibling at the exact PC does not inherit a guard from the same owning program. */
    sequence = kernel_crash_record[CRASH_SEQUENCE];
    id = run_guard("other");
    CHECK(id > 0 && TaskWait(id) == 0 && clean_guard(id));
    CHECK(kernel_crash_record[CRASH_SEQUENCE] == sequence + 1u &&
          kernel_crash_record[CRASH_TASK] != (uint32_t)id &&
          kernel_crash_record[CRASH_REASON] == REASON_DIVIDE);
    return true;
}

static void unguarded(void)
{
    int32_t id = TaskId();
    KTrapResult result;

    TaskExit(clean_guard(id) && TrapGuard(NULL) == KERR_INVALID &&
             TrapTake(&result) == KERR_INVALID ? 0 : 1);
}

bool test_guard_slot_reuse(void)
{
    int32_t armed = run_guard("armed");
    int32_t pending;
    bool reused_armed = false;
    bool reused_pending = false;
    uint32_t sequence = kernel_crash_record[CRASH_SEQUENCE];

    CHECK(armed > 0 && TaskWait(armed) == 0 && clean_guard(armed));
    pending = run_guard("pending");
    CHECK(pending > 0 && TaskWait(pending) == 0 && clean_guard(pending));
    CHECK(kernel_crash_record[CRASH_SEQUENCE] == sequence);

    for (uint32_t i = 0; i < TASK_CAPACITY && (!reused_armed || !reused_pending); i++) {
        int32_t id = TaskSpawnFn(unguarded, "guard reuse", TASK_INTERACTIVE, 1);
        CHECK(id > 0 && TaskWait(id) == 0);
        reused_armed = reused_armed || id == armed;
        reused_pending = reused_pending || id == pending;
    }
    CHECK(reused_armed && reused_pending);
    return true;
}

static void call_fault(void)
{
    void (*fault)(void) = (void (*)(void))sched_current()->entry->entry;

    fault();
    TaskExit(1);
}

static void locked_fault(void)
{
    kernel_lock();
    call_fault();
}

static void file_fault(void)
{
    fs_enter();
    call_fault();
}

static bool fatal_entry(void (*start)(void), uint32_t entry)
{
    uint32_t sequence = kernel_crash_record[CRASH_SEQUENCE];
    int32_t id = task_create(start, entry, "guard lock", TASK_SYSTEM, 1);

    return id > 0 && TaskWait(id) == -1 && clean_guard(id) &&
           kernel_crash_record[CRASH_SEQUENCE] == sequence + 1u &&
           kernel_crash_record[CRASH_TASK] == (uint32_t)id &&
           kernel_crash_record[CRASH_REASON] == REASON_DIVIDE && kernel_crash_record[CRASH_IE] == 1;
}

bool test_guard_kernel_context(void)
{
    uint32_t mask = *CONS32_IRQ_ENABLE;
    int32_t id = run_guard("wait");
    uint32_t pc;
    int (*foreign)(void);
    bool blocked;

    CHECK(id > 0);
    pc = task_entry_of(SymLookup("GuardFault"));
    foreign = (int (*)(void))SymLookup("GuardForeign");
    CHECK(pc != 0 && foreign != NULL && foreign() == 0);

    /* The guest fixture enables IE explicitly. With external IRQs masked this isolates
     * rejection by scheduler lock depth from rejection by the saved IE flag. */
    *CONS32_IRQ_ENABLE = 0;
    blocked = fatal_entry(locked_fault, pc);
    *CONS32_IRQ_ENABLE = mask;

    CHECK(blocked && fatal_entry(file_fault, pc));
    CHECK(TaskKill(id) == 0 && TaskWait(id) == -1);
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
