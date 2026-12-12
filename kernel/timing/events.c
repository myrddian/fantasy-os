/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "../timing.h"

#include "../gfx_device.h"
#include "../seq_internal.h"

/* The ready-queue link is free while a task waits for a frame or the Blitter. The single sound
 * claim has at most one sleeper. All access runs under the scheduler lock, and the interrupt
 * handlers take waiters off, so the lists are __shared (docs/adr/0035-value-model.md#the-audit):
 * a walk's link (TaskLink) is read fresh. */
typedef Task *__shared TaskLink;

static TaskLink frames;
static TaskLink *__shared frame_tail = &frames;
static TaskLink blits;
static TaskLink *__shared blit_tail = &blits;
static TaskLink sound_waiter;
static __shared uint32_t sound_mask;

uint32_t WaitFrame(void)
{
    Task *task;
    uint32_t frame;

    kernel_lock();
    task = sched_current();
    frame = *CONS32_VIDEO_FRAME;
    if (task->entry->id != 0) {
        task->wake_value = frame;
        task->entry->state = TASK_BLOCKED;
        task->next = NULL;
        *frame_tail = task;
        frame_tail = &task->next;
        Schedule();
        frame = task->wake_value;
    }
    kernel_unlock();
    return frame;
}

static void unlink_task(TaskLink *at, TaskLink *__shared *tail)
{
    *at = (*at)->next;
    if (*at == NULL) {
        *tail = at;
    }
}

static void unlink_frame(TaskLink *at)
{
    unlink_task(at, &frame_tail);
}

void frame_interrupt(void)
{
    uint32_t frame;
    TaskLink *at = &frames;

    *CONS32_IRQ_ACK = CONS32_IRQ_VBLANK;
    frame = *CONS32_VIDEO_FRAME;
    while (*at != NULL) {
        Task *task = *at;

        if (task->wake_value == frame) {
            at = &task->next;
        } else {
            unlink_frame(at);
            task->wake_value = frame;
            sched_ready(task);
        }
    }
}

static bool blitter_busy(void)
{
    return !gfx_device_quiet();
}

/* Returns 0 once the Blitter is idle (spec/abi/kernel-v6.md). The caller sleeps until source 7
 * and looks again, so a blit that another task started meanwhile is waited for too. The idle task
 * cannot sleep and polls instead. A V2 machine has no Blitter, and source 7 never rises there:
 * BlitWait waits for a quiet device (graphics_wait.c, kernel v9 §BlitWait). */
int32_t BlitWait(void)
{
    Task *task;

    if (gfx_device_v2) {
        return blit_wait_v2();
    }
    kernel_lock();
    task = sched_current();
    if (task->entry->id == 0) {
        kernel_unlock();
        while (blitter_busy()) {
        }
        return 0;
    }
    while (blitter_busy()) {
        task->entry->state = TASK_BLOCKED;
        task->next = NULL;
        *blit_tail = task;
        blit_tail = &task->next;
        Schedule();
    }
    kernel_unlock();
    return 0;
}

/* Source 7: an accepted blit retired. Every waiter becomes ready, in the order it slept. */
void blit_interrupt(void)
{
    Task *task = blits;

    *CONS32_IRQ_ACK = CONS32_IRQ_BLIT;
    blits = NULL;
    blit_tail = &blits;
    while (task != NULL) {
        Task *next = task->next;

        task->next = NULL;
        sched_ready(task);
        task = next;
    }
}

static void unlink_waiter(TaskLink *list, TaskLink *__shared *tail, Task *task)
{
    TaskLink *at = list;

    while (*at != NULL && *at != task) {
        at = &(*at)->next;
    }
    if (*at == task) {
        unlink_task(at, tail);
        task->next = NULL;
    }
}

static bool sound_mask_enabled(uint32_t mask)
{
    uint32_t channel;

    for (channel = 0; mask != 0; channel++, mask >>= 1) {
        if ((mask & 1u) != 0 && (*CONS32_CHANNEL_CONTROL(channel) & CONS32_CHANNEL_IRQ) == 0) {
            return false;
        }
    }
    return true;
}

static uint32_t consume_sound(uint32_t mask)
{
    uint32_t ready = *CONS32_SOUND_STATUS & mask;

    if (ready != 0) {
        *CONS32_SOUND_STATUS = ready;
    }
    return ready;
}

int32_t SoundWait(uint32_t mask)
{
    Task *task;
    int32_t result;

    if (mask == 0 || mask > 255u) {
        return KERR_INVALID;
    }

    kernel_lock();
    task = sched_current();
    if (!sound_owned(task)) {
        result = KERR_BUSY;
    } else if (!sound_mask_enabled(mask)) {
        result = KERR_INVALID;
    } else {
        result = (int32_t)consume_sound(mask);
        if (result == 0) {
            sound_waiter = task;
            sound_mask = mask;
            task->entry->state = TASK_BLOCKED;
            Schedule();
            result = (int32_t)task->wake_value;
        }
    }
    kernel_unlock();
    return result;
}

void sound_interrupt(void)
{
    uint32_t ready;

    *CONS32_IRQ_ACK = CONS32_IRQ_SOUND;
    if (sound_waiter == NULL) {
        return;
    }
    ready = consume_sound(sound_mask);
    if (ready != 0) {
        Task *task = sound_waiter;

        sound_waiter = NULL;
        task->wake_value = ready;
        sched_ready(task);
    }
}

/* A hold that takes task's sound claim (sound.c) ends its SoundWait with KERR_BUSY, what a new
 * SoundWait without the claim returns, so no wake is lost: the task sees it once resumed. */
void sound_wait_end(Task *task)
{
    if (sound_waiter == task) {
        sound_waiter = NULL;
        task->wake_value = (uint32_t)KERR_BUSY;
        sched_ready(task);
    }
}

void event_task_end(Task *task)
{
    unlink_waiter(&frames, &frame_tail, task);
    unlink_waiter(&blits, &blit_tail, task);
    graphics_wait_task_end(task);
    if (sound_waiter == task) {
        sound_waiter = NULL;
    }
}

static bool listed(const Task *list, const Task *task)
{
    while (list != NULL && list != task) {
        list = list->next;
    }
    return list != NULL;
}

/* The list task waits on: EVENT_WAIT_FRAME, EVENT_WAIT_BLIT, or 0 for neither. A waiter must be
 * made ready by its list's interrupt alone, since the lists use the ready-queue link. */
uint32_t event_waiting(const Task *task)
{
    if (listed(frames, task)) {
        return EVENT_WAIT_FRAME;
    }
    return listed(blits, task) ? EVENT_WAIT_BLIT : 0u;
}

/* Whether list is whole: at most every task once, each blocked (or held while blocked), and
 * the tail at its end. */
static bool list_sound(const TaskLink *list, const TaskLink *tail)
{
    const TaskLink *at = list;

    for (uint32_t n = 0; *at != NULL; n++) {
        if (n == TASK_CAPACITY || !task_blocked(*at)) {
            return false;
        }
        at = &(*at)->next;
    }
    return at == tail;
}

/* A check for the tests: both wait lists are whole. */
bool event_lists_sound(void)
{
    return list_sound(&frames, frame_tail) && list_sound(&blits, blit_tail);
}

/* The interrupt handler's (sched.c) timing and device sources in the profile build, in kernel
 * v9's order: the frame source, then source 10, then the Blitter's, sound's and the sequencer's. */
void device_interrupts(uint32_t pending)
{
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
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
