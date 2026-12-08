/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "kernel.h"

#include "irq_span.h"

/* The trap handler and the crash record (spec/abi/kernel-v1.md#traps). A trap is delivered to
 * KernelTrap on a trap stack of its own in kernel BSS (spec/isa/native-v3.md#trap-delivery). The
 * handler can enter a task-local recovery continuation on fresh stacks. Other traps are recorded,
 * kill the task and run the next one. A trap in the idle task is a panic. */

/* Word indexes of the trap frame (spec/isa/native-v3.md and spec/isa/native-v5.1.md). */
enum {
    FRAME_STATUS,
    FRAME_REASON,
    FRAME_PC,
    FRAME_NPC,
    FRAME_DSP,
    FRAME_RSP,
    FRAME_FP,
    FRAME_DS_LIMIT,
    FRAME_DS_BASE,
    FRAME_RS_LIMIT,
    FRAME_RS_BASE,
    FRAME_IE,
    FRAME_FAULT_ADDRESS,
    FRAME_TRAP_DS_LIMIT,
    FRAME_TRAP_DS_BASE,
    FRAME_TRAP_DSP,
    FRAME_TRAP_RS_LIMIT,
    FRAME_TRAP_RS_BASE,
    FRAME_TRAP_RSP,
#if __CONS32_PROFILE__
    FRAME_REFUSAL_CAUSE,
#endif
    FRAME_WORDS
};

/* Word indexes of the crash record. */
enum {
    CRASH_SEQUENCE,
    CRASH_TASK,
    CRASH_NAME,
    CRASH_FRAME = CRASH_NAME + TASK_NAME_SIZE / 4,
    CRASH_BACKTRACE_COUNT = CRASH_FRAME + FRAME_FAULT_ADDRESS,
    CRASH_BACKTRACE
};

/* The trap path's locals live on the data stack (ADR 0034). The TRAP line and the task's end run
 * on the task's own slot (end_trapped), so make bench-stacks measures 22 data and 7 return words
 * here. The backtrace's owner walk opens a window (owner.c), whose interrupt runs on this stack
 * too: the deepest task slot, handlers included, measures 69 data and 286 return words. */
#define TRAP_DATA_WORDS 512u    /* 2 KiB */
#define TRAP_RETURN_WORDS 1024u /* 4 KiB */

uint32_t kernel_crash_record[CRASH_RECORD_WORDS];

static uint32_t trap_frame[FRAME_WORDS];
static uint32_t trap_data_stack[TRAP_DATA_WORDS];
static uint32_t trap_return_stack[TRAP_RETURN_WORDS];

/* Fills the frame's trap stack and installs KernelTrap. */
void trap_init(void)
{
    uint32_t ds_base = (uint32_t)&trap_data_stack[TRAP_DATA_WORDS];
    uint32_t rs_base = (uint32_t)&trap_return_stack[TRAP_RETURN_WORDS];

    trap_frame[FRAME_STATUS] = 0;
    trap_frame[FRAME_TRAP_DS_LIMIT] = (uint32_t)trap_data_stack;
    trap_frame[FRAME_TRAP_DS_BASE] = ds_base;
    trap_frame[FRAME_TRAP_DSP] = ds_base;
    trap_frame[FRAME_TRAP_RS_LIMIT] = (uint32_t)trap_return_stack;
    trap_frame[FRAME_TRAP_RS_BASE] = rs_base;
    trap_frame[FRAME_TRAP_RSP] = rs_base;
    __builtin_settvec(trap_frame, &KernelTrap);
}

/* Writes the record for a trap in task, the sequence last. */
static void record_crash(const Task *task)
{
    uint32_t *record = kernel_crash_record;
    const uint32_t *name = (const uint32_t *)task->entry->name;
    uint32_t i;

    record[CRASH_TASK] = task->entry->id;
    for (i = 0; i < TASK_NAME_SIZE / 4; i++) {
        record[CRASH_NAME + i] = name[i];
    }
    for (i = FRAME_REASON; i <= FRAME_FAULT_ADDRESS; i++) {
        record[CRASH_FRAME + i - FRAME_REASON] = trap_frame[i];
    }
    for (i = 0; i < BACKTRACE_MAX; i++) {
        record[CRASH_BACKTRACE + i] = 0;
    }
    record[CRASH_BACKTRACE_COUNT] =
        trap_backtrace(task->entry->id, trap_frame[FRAME_RSP], trap_frame[FRAME_FP],
                       &record[CRASH_BACKTRACE]);
#if __CONS32_PROFILE__
    record[CRASH_REFUSAL_CAUSE] = trap_frame[FRAME_REASON] == KTRAP_DEVICE_REFUSAL ?
                                  trap_frame[FRAME_REFUSAL_CAUSE] : 0;
#endif
    record[CRASH_SEQUENCE]++;
}

/* A delivered task context must still describe its assigned slots, not an interrupt handler,
 * another task, or a partially installed stack replacement. */
static bool original_stacks(uint32_t slot)
{
    uint32_t ds = slot_data_limit(slot);
    uint32_t rs = slot_return_limit(slot);
    uint32_t dsp = trap_frame[FRAME_DSP];
    uint32_t rsp = trap_frame[FRAME_RSP];
    uint32_t fp = trap_frame[FRAME_FP];

    return trap_frame[FRAME_DS_LIMIT] == ds && trap_frame[FRAME_DS_BASE] == ds + SLOT_SIZE &&
           trap_frame[FRAME_RS_LIMIT] == rs && trap_frame[FRAME_RS_BASE] == rs + SLOT_SIZE &&
           dsp >= ds && dsp <= ds + SLOT_SIZE && rsp >= rs && rsp <= rs + SLOT_SIZE &&
           fp >= rsp && fp <= rs + SLOT_SIZE && (dsp | rsp | fp) % 4u == 0;
}

static bool can_recover(const Task *task)
{
    const KTrapGuard *guard = &task->trap_guard;
    uint32_t reason = trap_frame[FRAME_REASON];

    return guard->recovery_entry != 0 && guard->pc == trap_frame[FRAME_PC] && reason < 32u &&
           ((1u << reason) & guard->reason_mask) != 0 && trap_frame[FRAME_STATUS] == 1 &&
           trap_frame[FRAME_IE] == 1 && sched_trap_recoverable() && !fs_call_active(task) &&
           original_stacks(task->entry->id)
#if __CONS32_PROFILE__
           && (reason != KTRAP_DEVICE_REFUSAL ||
               trap_guard_device_matches(task, trap_frame[FRAME_FAULT_ADDRESS],
                                         trap_frame[FRAME_REFUSAL_CAUSE]))
#endif
           ;
}

/* Called on the trap stack with interrupts off and the scheduler unlocked. The context switch
 * installs IE together with the recovery PC, after the trap frame and the stacks are ready. */
static void recover(Task *task)
{
    void (*entry)(void) = (void (*)(void))task->trap_guard.recovery_entry;
    uint32_t pair_base = __builtin_rdctx(8);
    uint32_t pair_cursor = __builtin_rdctx(9);
    uint32_t pair_limit = __builtin_rdctx(10);
    KTrapResult *result = &task->trap_result;

    task->trap_guard.recovery_entry = 0;
#if __CONS32_PROFILE__
    task->trap_guard_address = 0;
    task->trap_guard_opcode = 0;
    task->trap_refusal_cause = trap_frame[FRAME_REASON] == KTRAP_DEVICE_REFUSAL ?
                              trap_frame[FRAME_REFUSAL_CAUSE] : 0;
#endif
    result->reason = trap_frame[FRAME_REASON];
    result->pc = trap_frame[FRAME_PC];
    result->npc = trap_frame[FRAME_NPC];
    result->fault_address = trap_frame[FRAME_FAULT_ADDRESS];
    result->dsp = trap_frame[FRAME_DSP];
    result->rsp = trap_frame[FRAME_RSP];
    result->fp = trap_frame[FRAME_FP];

    slots_fresh_context(task->entry->id, entry, 1, task->context);
    task->context[CONTEXT_PAIR_BASE] = pair_base;
    task->context[CONTEXT_PAIR_CURSOR] = pair_cursor;
    task->context[CONTEXT_PAIR_LIMIT] = pair_limit;
#if __CONS32_PROFILE__
    task->context[CONTEXT_FAULT_COUNT] = __builtin_rdctx(11);
    task->context[CONTEXT_FAULT_FIRST] = __builtin_rdctx(12);
    task->context[CONTEXT_FAULT_KIND] = __builtin_rdctx(13);
    task->context[CONTEXT_FAULT_CONTROL] = __builtin_rdctx(14);
    task->context[CONTEXT_CLOCK_HIGH_LATCH] = __builtin_rdctx(17);
#endif
    trap_frame[FRAME_STATUS] = 0;
    span_chain = SPAN_LOCK; /* the fresh context sets IE after the trap's span */
    switch_task_context(0, task->context);
    Panic("KernelTrap: recovery returned");
}

/* trap_line_hook is a test kernel's stand-in for a fault in a trapped task's TRAP line. printing
 * marks the tasks restarted in end_trapped, before their end begins: a second trap there, in the
 * line, restarts the task in end_quietly, so a fault that repeats cannot loop. */
void (*trap_line_hook)(void);
static bool printing[TASK_CAPACITY];

/* Forgets that task prints its TRAP line, from trap_task_release: a task killed in its line, or
 * held by F12 there and killed, ends by task_end and not end_quietly, and the next task in its
 * slot must not skip its own line. */
void trap_line_release(const Task *task)
{
    printing[task->entry->id] = false;
}

/* The trapped task's end, with no line, which may open windows. Called without the lock. */
static void end_quietly(void)
{
    Task *self = sched_current();

    kernel_lock();
    task_prepare_reap();
    printing[self->entry->id] = false; /* from here on its end is marked ending (task_end.c) */
    task_end(self, -1);
    Panic("KernelTrap: the trapped task did not end");
}

/* A trapped task's end, started afresh on its own stack slot (sched_restart), so neither its
 * TRAP line nor its end keeps interrupts off throughout, as they did on the trap stack: the line
 * is printed as any Print is, and the end opens interrupt windows (kernel_window). A task the
 * trap left half made in task_prepare gives its runs back before the line, which may block. */
static void end_trapped(void)
{
    Task *self = sched_current();

    if (trap_line_hook != NULL) {
        trap_line_hook();
    }
    kernel_lock();
    task_prepare_reap();
    kernel_unlock();
    Print("TRAP task %u %s: reason %u at %08x\n", self->entry->id, self->entry->name,
          self->trap_result.reason, self->trap_result.pc);
    end_quietly();
}

/* Entered by trap delivery on the trap stack with interrupts off. It never returns. A trap in a
 * task's own end, once it is marked ending, has left the release half done, which a second
 * release cannot finish: the kernel panics rather than lose the task or free its runs twice. */
void KernelTrap(void)
{
    Task *task = sched_current();
    uint32_t id = task->entry->id;

    task_prepare_trapped();
    if (can_recover(task)) {
        recover(task);
    }
    kernel_lock();
    record_crash(task);
    if (id == 0) {
        Panic("trap in the idle task");
    }
    if (task->ending) {
        Panic("KernelTrap: a trap in a task's end");
    }
    sched_trap_reset();
    task->trap_result.reason = trap_frame[FRAME_REASON]; /* for the TRAP line (end_trapped) */
    task->trap_result.pc = trap_frame[FRAME_PC];
    trap_frame[FRAME_STATUS] = 0;
    if (printing[id]) {
        sched_restart(task, &end_quietly); /* the TRAP line trapped */
    }
    printing[id] = true;
    sched_restart(task, &end_trapped);
    Panic("KernelTrap: the trapped task did not end");
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
