/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "../../../kernel/input.h"

/* The input FIFO's resume points (kernel/input_drain.c, precheck I3), on the real drain: the host
 * (tests/timing/input_flow_test.odin) pushes twelve character events into the FIFO when asked, more
 * than one handler's budget drains, and each check needs one resume point to bring the rest:
 *
 * - A: the task spins without a kernel call, so only the handlers' ends drain: all twelve arrive
 *   within a few ticks, and the FIFO's interrupt is unmasked again.
 * - B: the task sleeps, so the idle task's resume drains: all twelve are queued before the next
 *   tick, which the host checks as the tick starts (the task's own lock end would hide it), from
 *   the queue's count, whose address KernelMain gives it.
 * - C: the task makes kernel calls that take the lock and touch no input, so the lock's end
 *   drains: all twelve arrive before the next tick.
 *
 * - D: a second console is shown and the FIFO is filled, 26 characters and then Ctrl+Alt+F1, the
 *   rescue key, last. One kernel call's lock end must drain all of it, round after round, each a
 *   span of its own (the review's SPAN_FRESH case), and the next tick shows console 1.
 * - E: the task switches out of a lock span and back (TaskYield inside kernel_lock), the events
 *   come while it then keeps interrupts off for 7,000 clocks, and the handler served as it lets
 *   the lock go must drain nothing: the host fails the test if any span in which the FIFO lost
 *   an event lasted over 8,295 clocks, here or anywhere else in the run.
 *
 * - F: the handlers are made to move nothing (input_drain_stalled), so no resume makes progress:
 *   the idle task must still sleep (the host watches for WAITIRQ), and the reading calls, which
 *   drain on their own, then get every event.
 *
 * B also has the host check that the idle task sleeps (WAITIRQ) once the events are queued, before
 * the next tick. Each also checks the order. KernelMain halts with 600D, or BAD0 plus the failed
 * check. */

#define PHASE ((volatile uint32_t *)0x1100u)
#define REQUEST ((volatile uint32_t *)0x1104u)
#define LIST ((volatile uint32_t *)0x1108u)
#define COUNT_ADDRESS ((volatile uint32_t *)0x1110u)
#define REQUEST_TAG 0x1A5E0000u
#define EVENTS 12u
#define FIFO_EVENTS 32u
#define KEY_PRESS 0x01010000u
#define KEY_RELEASE 0x01000000u
#define KEY_LCTRL 224u
#define KEY_LALT 226u
#define KEY_F1 58u
#define HELD_CLOCKS 7000u
#define CHARACTER_A 0x07000061u
#define SPIN_LIMIT 50000000u
#define TICK_LIMIT 20u
#define PASSED 0x600Du
#define FAILED 0xBAD0u

static uint32_t ticks(void)
{
    return ((volatile uint32_t *)INFO_BLOCK_ADDRESS)[INFO_TICKS];
}

static void check(bool ok, uint32_t which)
{
    if (!ok) {
        kernel_halt(FAILED + which);
    }
}

static uint32_t events[FIFO_EVENTS];

/* Asks for the first count of events and waits until they are pushed. */
static void push_list(uint32_t count)
{
    *LIST = (uint32_t)events;
    *REQUEST = REQUEST_TAG | count;
    while (*REQUEST != 0) {
    }
}

/* Waits for a tick, then pushes the twelve characters, interrupts on. */
static uint32_t push(void)
{
    uint32_t now = ticks();

    while (ticks() == now) {
    }
    now = ticks();
    for (uint32_t i = 0; i < EVENTS; i++) {
        events[i] = CHARACTER_A + i;
    }
    push_list(EVENTS);
    return now;
}

static uint32_t queued(void)
{
    return input_pending(VCON_SYSTEM);
}

static bool in_order(void)
{
    for (uint32_t i = 0; i < EVENTS; i++) {
        if ((uint32_t)GetEvent() != CHARACTER_A + i) {
            return false;
        }
    }
    return !EventAvail() && (*CONS32_IRQ_ENABLE & IRQ_INPUT) != 0;
}

static void busy(void)
{
    uint32_t from = push();

    for (uint32_t i = 0; i < SPIN_LIMIT && queued() < EVENTS && ticks() - from < TICK_LIMIT; i++) {
    }
    check(queued() == EVENTS, 1);
    check(in_order(), 2);
}

static void sleeping(void)
{
    *PHASE = 2;
    push();
    TaskSleep(30);
    *PHASE = 0;
    check(queued() == EVENTS, 3);
    check(in_order(), 4);
}

static void calling(void)
{
    uint32_t from = push();

    for (uint32_t i = 0; i < 64u && queued() < EVENTS; i++) {
        TaskYield();
    }
    check(queued() == EVENTS && ticks() == from, 5);
    check(in_order(), 6);
}

static void rescue(void)
{
    int32_t other = ConCreate(0, 0);
    static const uint32_t key[6] = {
        KEY_PRESS | KEY_LCTRL,   KEY_PRESS | KEY_LALT,   KEY_PRESS | KEY_F1,
        KEY_RELEASE | KEY_F1,    KEY_RELEASE | KEY_LALT, KEY_RELEASE | KEY_LCTRL,
    };

    check(other > 1 && ConShow(other) == 0, 7);
    for (uint32_t i = 0; i < FIFO_EVENTS; i++) {
        events[i] = i < FIFO_EVENTS - 6u ? CHARACTER_A + i : key[i - (FIFO_EVENTS - 6u)];
    }
    push_list(FIFO_EVENTS);
    TaskYield();
    check(*CONS32_INPUT_COUNT == 0, 8);
    TaskSleep(30);
    check(vcon_shown() == VCON_SYSTEM, 9);
    ConFree(other);
    while (EventAvail()) {
        GetEvent(); /* the Alt and Ctrl releases, routed to console 1 after the key */
    }
}

static void yielder(void)
{
    for (;;) {
        TaskYield();
    }
}

static void held(void)
{
    int32_t helper = TaskSpawnFn(&yielder, "yielder", TASK_SYSTEM, 1);
    uint32_t start;

    check(helper > 0, 10);
    for (uint32_t i = 0; i < EVENTS; i++) {
        events[i] = CHARACTER_A + i;
    }
    kernel_lock();
    TaskYield(); /* out to the yielder and back, the lock held */
    *LIST = (uint32_t)events;
    *REQUEST = REQUEST_TAG | EVENTS;
    while (*REQUEST != 0) {
    }
    start = __builtin_rdctx(15);
    while (__builtin_rdctx(15) - start < HELD_CLOCKS) {
    }
    kernel_unlock();
    for (uint32_t i = 0; i < 64u && queued() < EVENTS; i++) {
        TaskYield();
    }
    check(TaskKill(helper) == 0 && TaskWait(helper) == -1, 11);
    check(in_order(), 12);
}

static void stalled(void)
{
    input_drain_stalled = true;
    *PHASE = 6;
    push();
    TaskSleep(30);
    *PHASE = 0;
    input_drain_stalled = false;
    check(in_order(), 13);
}

void KernelMain(void)
{
    *COUNT_ADDRESS = (uint32_t)&input_console(VCON_SYSTEM)->count;
    check(TaskForeground(TaskId()) == 0, 0);
    busy();
    sleeping();
    calling();
    rescue();
    held();
    stalled();
    kernel_halt(PASSED);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
