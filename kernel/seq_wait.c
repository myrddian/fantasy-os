/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "seq_internal.h"

#if __CONS32_PROFILE__
#define SQ_FOREVER 0xffffffffu

static bool check_wait(const SeqJob *job, uint32_t now)
{
    return job->wait_mask != 0 && job->wait_ms != SQ_FOREVER &&
           now - job->wait_start >= job->wait_ms;
}

static void wake(SeqJob *job)
{
    job->wait_mask = 0;
    sched_ready(job->owner);
}

/* Called by timer 0. Waking here does not consume events. A later sequencer result in the
 * same interrupt, or live events in the waiter's recheck, win a simultaneous timeout. */
void seq_tick(uint32_t now)
{
    for (uint32_t i = 0; i < SEQ_CHANNELS; i++) {
        if (check_wait(&seq_jobs[i], now)) {
            wake(&seq_jobs[i]);
        }
    }
}

static void receive(SeqJob *job, volatile uint32_t *bank)
{
    uint32_t events = bank[SQ_EVENTS];
    if (events == 0) {
        return;
    }
    if (job->owner != NULL && job->generation == bank[SQ_GENERATION]) {
        job->events |= events;
        if (job->wait_mask != 0 && ((events & job->wait_mask) != 0 ||
                                  seq_terminal(bank[SQ_STATUS] & 0xffu))) {
            wake(job);
        }
    }
    bank[SQ_ACK] = events;
}

void seq_interrupt(void)
{
    uint32_t pending = *(__device uint32_t *)0xf005e008u;
    for (uint32_t i = 0; i < SEQ_CHANNELS; i++) {
        if ((pending & (1u << i)) != 0) {
            receive(&seq_jobs[i], SEQ_BANK(i));
        }
    }
    *CONS32_IRQ_ACK = IRQ_SEQ;
    seq_reap();
}

static int32_t wait_locked(uint32_t handle, uint32_t mask, uint32_t timeout, SeqStatusInfo *out)
{
    uint32_t start = TimeMs();
    for (;;) {
        SeqJob *job = seq_find(handle);
        if (job == NULL) {
            return KERR_INVALID;
        }
        uint32_t live = seq_status_read(job, out);
        uint32_t ready = mask & out->events;
        if (ready != 0 || seq_terminal(out->state)) {
            if (ready != 0) {
                job->events &= ~ready;
                if ((live & ready) != 0) {
                    seq_job_bank(job)[SQ_ACK] = live & ready;
                }
            }
            return 0;
        }
        if (timeout != SQ_FOREVER && TimeMs() - start >= timeout) {
            return 1;
        }
        job->wait_mask = mask;
        job->wait_start = start;
        job->wait_ms = timeout;
        job->owner->entry->state = TASK_BLOCKED;
        Schedule();
    }
}

int32_t SeqWait(uint32_t handle, uint32_t mask, uint32_t timeout, SeqStatusInfo *out)
{
    if (mask == 0 || (mask & ~SEQ_EVENT_MASK) || !seq_ram(out, sizeof *out) ||
        (timeout > 0x7fffffffu && timeout != SQ_FOREVER) ||
        (timeout != 0 && sched_current()->entry->id == 0)) {
        return KERR_INVALID;
    }
    kernel_lock();
    int32_t result = wait_locked(handle, mask, timeout, out);
    kernel_unlock();
    return result;
}
#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
