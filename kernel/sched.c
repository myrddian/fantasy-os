/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "timing.h"

#include "console_switch.h"
#include "gfx_device.h"
#include "irq_span.h"
#include "seq_internal.h"
#include "vcon.h"

/* The scheduler (spec/abi/kernel-v1.md#scheduling): the lock, the running task, task switches,
 * the interrupt handler, yield and sleep. The ready queues and the sleep list are in queue.c.
 *
 * Every scheduler operation runs with interrupts off. kernel_lock and kernel_unlock nest, and the
 * depth belongs to the running task: a switch saves it in the old task's control block and loads
 * the new task's, and each context keeps its own IE. So a task that blocks while it holds the
 * lock resumes holding it, and the interrupt handler, which counts itself as one level, never
 * enables interrupts inside itself. The idle task is never queued: it runs when no queue holds a
 * task, and every task outranks it. */

#define IRQ_TIMER_0 1u

/* __shared marks what the interrupt handler or a switch to another task writes behind the code's
 * back (docs/adr/0035-value-model.md#the-audit): each is read fresh at every use. */
static Task *idle_task;
Task *__shared sched_running; /* the running task, which kernel.h shares so the console reads it */
static uint32_t depth;
static __shared uint32_t ticks;
static __shared uint32_t slice_left;
static bool scheduling; /* set while Schedule runs, to catch a reentry */
static Task *taken;     /* the task Schedule took off a queue and has not yet entered */
static bool windows_ready;       /* set by sched_start: a window may serve interrupts */
static __shared bool in_interrupt; /* set while the interrupt handler runs */
static __shared bool windowed;     /* set during a window: no task switch until it closes */
static __shared bool switch_owed;  /* a switch asked for in a window, made at the lock's release */
void (*kernel_window_hook)(void); /* a test kernel's stand-in for an interrupt in a window */

__interrupt void sched_interrupt(void);

void kernel_lock(void)
{
    __builtin_di();
    depth++;
}

/* How many kernel_lock levels the running code holds. */
uint32_t kernel_lock_depth(void)
{
    return depth;
}

void kernel_unlock(void)
{
    if (depth == 0) {
        Panic("kernel_unlock without kernel_lock");
    }
    if (depth == 1 && switch_owed) {
        switch_owed = false; /* a window's switch, made as the operation lets the lock go */
        if (slice_left == 0) {
            Schedule();
        } else {
            sched_preempt();
        }
    }
    depth--;
    if (depth == 0) {
        span_chain = SPAN_LOCK;
        __builtin_ei();
        span_chain = SPAN_NONE;
        if (input_paused) {
            input_resume_open(); /* the FIFO's next drains, now that interrupts have been on */
        }
    }
}

/* With the lock held, serves the interrupts pending now and goes on holding it (ADR 0028
 * Amendment 1: no span with interrupts off over 8,295 clocks). No task switch happens in a
 * window, so no other task sees the caller's work half done: only the interrupt handlers run, and
 * a long operation opens one only between steps that leave what they read as consistent as
 * between two lock spans. A switch they ask for is made when the operation lets the lock go, or
 * earlier at its own sched_preempt. Nothing is served in boot or inside the interrupt handler. */
void kernel_window(void)
{
    if (!windows_ready || in_interrupt || depth == 0) {
        return;
    }
    windowed = true;
    if (kernel_window_hook != NULL) {
        in_interrupt = true;
        kernel_window_hook();
        in_interrupt = false;
    }
    span_chain = SPAN_LOCK;
    __builtin_ei();
    __builtin_di();
    span_chain = SPAN_NONE;
    windowed = false;
}

/* Starts task, which has trapped, afresh at entry on its own stack slot, with interrupts on and
 * no lock level, as trap.c's recovery starts a task: so its end runs off the trap stack and may
 * open windows. Called on the trap stack; it does not return. */
void sched_restart(Task *task, void (*entry)(void))
{
    slots_fresh_context(task->entry->id, entry, 1, task->context);
    depth = 0;
    windowed = false;
    in_interrupt = false;
    span_chain = SPAN_LOCK;
    switch_task_context(0, task->context);
}

/* Boot runs as the idle task, with interrupts off: one lock level until sched_start. */
void sched_init(Task *idle)
{
    idle_task = idle;
    sched_running = idle;
    depth = 1;
    slice_left = SLICE_TICKS;
}

/* Starts timer 0 and enables interrupts, ending boot's lock level. */
void sched_start(void)
{
    __builtin_setivec(sched_interrupt);
    sched_set_period(TIMER_PERIOD_EDGES);
#if __CONS32_PROFILE__
    *CONS32_IRQ_ENABLE |=
        IRQ_TIMER_0 | IRQ_TIMER_1 | CONS32_IRQ_SOUND | CONS32_IRQ_VBLANK | CONS32_IRQ_BLIT;
    seq_init();
    gfx_device_init();
    if (gfx_device_v2) {
        *CONS32_IRQ_ENABLE |= CONS32_IRQ_FRAME_PUBLISHED; /* kernel v9 §Interrupts */
    }
#else
    *CONS32_IRQ_ENABLE |= IRQ_TIMER_0;
#endif
    windows_ready = true;
    kernel_unlock();
}

/* The real kernel keeps TIMER_PERIOD_EDGES. The test kernel shortens it for a stress test. */
void sched_set_period(uint32_t edges)
{
    *CONS32_TIMER_PERIOD(0) = edges;
}

Task *sched_current(void)
{
    return sched_running;
}

static bool outranks(const Task *a, const Task *b)
{
    return a != idle_task && (b == idle_task || a->entry->priority < b->entry->priority);
}

/* The next task to run: the first of the highest ready queue, or the idle task. */
static Task *take_highest(void)
{
    Task *task = queue_take();

    return task != NULL ? task : idle_task;
}

/* Makes next the running task. The caller switches to its context. Its one call comes first, so
 * a trap there leaves current unchanged. */
static void enter(Task *next)
{
    info_set(INFO_CURRENT_TASK, next->entry->id);
    sched_running = next;
    depth = next->depth;
    windowed = false; /* a switch, as a trap's, made inside a window leaves none open */
    switch_owed = false;
    in_interrupt = false; /* a switch from inside the handler leaves it for the next task */
    span_chain = SPAN_LOCK; /* a fresh context sets IE as it is entered */
    slice_left = SLICE_TICKS;
    next->entry->state = TASK_RUNNING;
}

/* Runs the highest-priority ready task, which may be the caller. A running caller goes to the
 * back of its queue first; a caller that is sleeping or blocked stays off the queues. Called
 * with the lock held; the caller resumes here when it next runs. */
void Schedule(void)
{
    Task *prev = sched_running;
    Task *next;

    if (windowed) {
        switch_owed = true; /* an interrupt in a window: the switch waits (kernel_window) */
        return;
    }
    if (scheduling || depth == 0) {
        Panic("Schedule reentered or called without the lock");
    }
    scheduling = true;
    if (prev != idle_task && prev->entry->state == TASK_RUNNING) {
        sched_ready(prev);
    }
    next = take_highest();
    taken = next;
    if (next == prev) {
        slice_left = SLICE_TICKS;
        prev->entry->state = TASK_RUNNING;
        taken = NULL;
        scheduling = false;
        return;
    }
    if (prev == idle_task) {
        prev->entry->state = TASK_READY; /* only once it is switched out, so idling shows running */
    }
    prev->depth = depth;
    enter(next);
    taken = NULL;
    scheduling = false;
    switch_task_context(prev->context, next->context);
}

/* A blocking device call may switch only at its own lock level and after IRQ setup. */
bool sched_can_block_locked(void)
{
    return windows_ready && depth == 1 && !in_interrupt && !windowed && !scheduling &&
           sched_running != idle_task;
}

/* Trap entry has already disabled interrupts. Check the previous scheduler state before the
 * handler acquires a lock. Recovery leaves the current task and its scheduling state in place. */
bool sched_trap_recoverable(void)
{
    return depth == 0 && !scheduling && taken == NULL && sched_running != idle_task &&
           sched_running->entry->state == TASK_RUNNING;
}

/* Called by KernelTrap, with the lock held, before it ends the trapped task. A task that runs
 * out of stack at a call inside Schedule traps with the switch half done: the reentry flag is set
 * and the task Schedule took to run next may be on no queue. This clears the flag and puts that
 * task back on its queue, so the next Schedule runs normally and loses no task. A trap outside
 * Schedule finds nothing to undo. */
void sched_trap_reset(void)
{
    if (taken != NULL && taken != idle_task && taken != sched_running) {
        sched_ready(taken);
    }
    taken = NULL;
    scheduling = false;
    windowed = false; /* a trap inside a window's interrupt leaves no window open */
    in_interrupt = false;
}

/* Switches away from the running task, which has ended, for good. */
void sched_leave(void)
{
    Task *next = take_highest();

    enter(next);
    switch_task_context(0, next->context);
    Panic("sched_leave resumed");
}

/* Schedules when a ready task outranks the running one, as after a wake or a spawn. */
void sched_preempt(void)
{
    Task *first = queue_first();

    if (first != NULL && outranks(first, sched_running)) {
        Schedule();
    }
}

/* Timer 0: one tick. It ends the running task's slice. */
static void tick(void)
{
    *CONS32_TIMER_EXPIRED(0) = 1;
    *CONS32_IRQ_ACK = IRQ_TIMER_0;
    ticks++;
    info_set(INFO_TICKS, ticks);
    queue_wake(ticks);
    if (workspace_pending()) {
        task_wake_session();
    }
#if __CONS32_PROFILE__
    if (seq_available()) {
        seq_tick(ticks * MS_PER_TICK);
    }
#endif
    vcon_repaint_step(); /* a row of a repaint that no running call finishes */
    con_record_tick();
    console_switch_tick();
    if (slice_left != 0) {
        slice_left--; /* a slice that ended in a window stays ended until it is acted on */
    }
#if !__CONS32_PROFILE__
    if (slice_left == 0) {
        Schedule();
    }
#endif
}

/* In v5.1, acknowledge recognized enabled sources and make all resulting waiters
 * ready before making the scheduler decision. The legacy path retains its original order. */
__interrupt void sched_interrupt(void)
{
    uint32_t pending = *CONS32_IRQ_PENDING;
    uint32_t now;

    SPAN_CLOCK(now); /* where this span began (irq_span.c) */
    if (span_chain == SPAN_LOCK) {
        span_start = now - SPAN_LIMIT;
    } else if (span_chain == SPAN_FRESH || now - span_end >= SPAN_CHAIN_GAP) {
        span_start = now; /* a resume's EI follows a span of a few instructions, however soon */
    }
    span_chain = SPAN_NONE;
#if __CONS32_PROFILE__
    pending &= *CONS32_IRQ_ENABLE;
#endif
    depth++;
    in_interrupt = true;
    if ((pending & IRQ_DISK_READY) != 0 && (*CONS32_IRQ_ENABLE & IRQ_DISK_READY) != 0) {
        disk_interrupt();
    }
    if ((pending & IRQ_INPUT) != 0) {
        input_interrupt();
    }
    if ((pending & IRQ_TIMER_0) != 0) {
        tick();
    }
#if __CONS32_PROFILE__
    if ((pending & IRQ_TIMER_1) != 0) {
        alarm_interrupt();
    }
    if ((pending & CONS32_IRQ_VBLANK) != 0) {
        frame_interrupt();
    }
    if ((pending & CONS32_IRQ_FRAME_PUBLISHED) != 0) {
        publish_interrupt();
    }
    if ((pending & CONS32_IRQ_BLIT) != 0) {
        blit_interrupt();
    }
    if ((pending & CONS32_IRQ_SOUND) != 0) {
        sound_interrupt();
    }
    if ((pending & IRQ_SEQ) != 0) {
        seq_interrupt();
    }
    if (input_paused) {
        input_interrupt_end((pending & IRQ_TIMER_0) != 0);
    }
    if (slice_left == 0) {
        Schedule();
    } else {
        sched_preempt();
    }
#else
    if (input_paused) {
        input_interrupt_end((pending & IRQ_TIMER_0) != 0);
    }
    sched_preempt();
#endif
    in_interrupt = false;
    depth--;
    span_chain = SPAN_NONE; /* a switch into another handler's return set it */
    SPAN_CLOCK(span_end);
}

void TaskYield(void)
{
    kernel_lock();
    Schedule();
    kernel_unlock();
}

/* Sleeps until TimeMs has advanced by at least ms. TaskSleep(0) yields. */
void TaskSleep(uint32_t ms)
{
    uint32_t wait = ms / MS_PER_TICK + (ms % MS_PER_TICK != 0);

    kernel_lock();
    if (wait != 0 && sched_running != idle_task) {
        queue_sleep(sched_running, ticks + wait);
    }
    Schedule();
    kernel_unlock();
}

uint32_t TimeMs(void)
{
    return ticks * MS_PER_TICK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
