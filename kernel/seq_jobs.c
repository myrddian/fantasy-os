/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "seq_internal.h"

#if __CONS32_PROFILE__
#include <string.h>

SeqJob seq_jobs[SEQ_CHANNELS];
static bool available;
static uint32_t system_services;

void seq_init(void)
{
    /* The old controller ignores bit 8. Probe it without touching an unmapped aperture. */
    uint32_t enabled = *CONS32_IRQ_ENABLE;

    *CONS32_IRQ_ENABLE = enabled | IRQ_SEQ;
    available = (*CONS32_IRQ_ENABLE & IRQ_SEQ) != 0;
    if (available) {
        __builtin_mmio_read32((const volatile uint32_t *)0xf005e018u, &system_services);
    }
}

bool seq_available(void)
{
    return available;
}

/* Whether the machine carries the Graphics V2 device (peripherals v14 §Device selection): bit 3
 * of SYSTEM_FEATURES, read at boot behind the bit-8 probe as LIBGFX reads it. A machine without
 * the CPU control aperture predates the register and is a V1 machine. */
bool graphics_v2(void)
{
    return (system_services & CONS32_FEATURE_GRAPHICS_V2) != 0;
}

bool seq_system_available(uint32_t authority)
{
    return (authority == SEQ_AUTH_DISK || authority == SEQ_AUTH_CONSOLE) &&
           (system_services & (authority >> 2)) != 0;
}

bool seq_sample_available(void)
{
    return (system_services & SEQ_FEATURE_SAMPLE_BATCH) != 0;
}

bool seq_ram(const void *pointer, uint32_t bytes)
{
    uint32_t address = (uint32_t)pointer;

    return address != 0 && (address & 3u) == 0 && address < RAM_END && bytes <= RAM_END - address;
}

bool seq_terminal(uint32_t state)
{
    return state == 0 || (state >= 9 && state <= 11);
}

volatile uint32_t *seq_job_bank(const SeqJob *job)
{
    return SEQ_BANK((uint32_t)(job - seq_jobs));
}

SeqJob *seq_find(uint32_t handle)
{
    SeqJob *job = &seq_jobs[handle & 3u];

    if (job->owner != sched_current() || job->generation == 0 ||
        job->handle_generation != handle >> 2 ||
        job->generation != seq_job_bank(job)[SQ_GENERATION]) {
        return NULL;
    }
    return job;
}

SeqJob *seq_find_prepared(uint32_t handle)
{
    SeqJob *job = &seq_jobs[handle & 3u];

    if (job->owner != sched_current() || !job->immutable_data || job->generation != 0 ||
        job->handle_generation != handle >> 2) {
        return NULL;
    }
    return job;
}

int32_t seq_new_handle(SeqJob *job)
{
    job->handle_generation = job->handle_generation == SEQ_HANDLE_MASK
        ? 1u : job->handle_generation + 1u;
    return (int32_t)((job->handle_generation << 2) | (uint32_t)(job - seq_jobs));
}

uint32_t seq_status_read(const SeqJob *job, SeqStatusInfo *out)
{
    volatile uint32_t *bank = seq_job_bank(job);

    out->generation = job->generation;
    out->pc = bank[SQ_PC];
    out->progress = bank[SQ_PROGRESS];
    out->error_address = bank[SQ_ERROR_ADDRESS];
    out->stream_head = bank[SQ_HEAD];
    out->stream_tail = bank[SQ_TAIL];
    out->stream_capacity = bank[SQ_CAPACITY];
    uint32_t status = bank[SQ_STATUS];
    out->state = status & 0xffu;
    out->error = status >> 8;
    uint32_t live = bank[SQ_EVENTS];
    out->events = job->events | live;
    return live;
}

void seq_free_job(SeqJob *job)
{
    uint32_t handle_generation = job->handle_generation;

    if (job->pages != 0) {
        PagesFree(job->allocation, job->pages);
    }
    memset(job, 0, sizeof *job);
    job->handle_generation = handle_generation;
}

/* A revoked job has no public handle, but its pages stay pinned to the old hardware
 * generation until its STOP and any dependent Blitter entry have retired. */
static void reap_job(SeqJob *job)
{
    if (job->owner == NULL && job->generation != 0) {
        volatile uint32_t *bank = seq_job_bank(job);

        if (job->generation == bank[SQ_GENERATION] && seq_terminal(bank[SQ_STATUS] & 0xffu)) {
            seq_free_job(job);
        }
    }
}

void seq_reap(void)
{
    for (uint32_t i = 0; i < SEQ_CHANNELS; i++) {
        reap_job(&seq_jobs[i]);
    }
}

static void revoke(SeqJob *job)
{
    if (job->generation == 0) {
        seq_free_job(job);
        return;
    }
    volatile uint32_t *bank = seq_job_bank(job);

    job->owner = NULL;
    job->wait_mask = 0;
    if (bank[SQ_GENERATION] == job->generation) {
        bank[SQ_CONTROL] = SQ_STOP;
        reap_job(job);
    }
}

void seq_task_end(const Task *task)
{
    for (uint32_t i = 0; i < SEQ_CHANNELS; i++) {
        if (seq_jobs[i].owner == task) {
            revoke(&seq_jobs[i]);
        }
    }
}

/* A lent screen's hold and borrow (spec/abi/kernel-v6.md#the-sequencer-while-lent) end task's
 * started jobs that hold any of authority, as SeqClose does, and wake a SeqWait on one, which then
 * returns -4. A job that SeqOpen is still preparing has written nothing and is left to finish. */
void seq_task_hold(Task *task, uint32_t authority)
{
    for (uint32_t i = 0; i < SEQ_CHANNELS; i++) {
        SeqJob *job = &seq_jobs[i];

        if (job->owner == task && job->generation != 0 && (job->authority & authority) != 0) {
            bool waiting = job->wait_mask != 0;

            revoke(job);
            if (waiting) {
                sched_ready(task);
            }
        }
    }
}

int32_t SeqClose(uint32_t handle)
{
    kernel_lock();
    SeqJob *job = seq_find(handle);
    if (job == NULL) {
        job = seq_find_prepared(handle);
    }
    if (job != NULL) {
        revoke(job);
    }
    kernel_unlock();
    return job == NULL ? KERR_INVALID : 0;
}

int32_t SeqStopStatus(uint32_t handle, SeqStatusInfo *out)
{
    if (!seq_ram(out, sizeof *out)) {
        return KERR_INVALID;
    }
    int32_t result = KERR_INVALID;
    kernel_lock();
    SeqJob *job = seq_find(handle);
    if (job != NULL && (job->authority & SEQ_AUTH_SAMPLE_MASK) != 0) {
        volatile uint32_t *bank = seq_job_bank(job);
        if (!seq_terminal(bank[SQ_STATUS] & 0xffu)) {
            bank[SQ_CONTROL] = SQ_STOP;
        }
        /* STOP completes before this read, so the saved progress cannot advance. */
        SeqStatusInfo terminal;
        seq_status_read(job, &terminal);
        result = KERR_BUSY;
        if (seq_terminal(terminal.state)) {
            *out = terminal;
            seq_free_job(job);
            result = 0;
        }
    }
    kernel_unlock();
    return result;
}

int32_t SeqStatus(uint32_t handle, SeqStatusInfo *out)
{
    if (!seq_ram(out, sizeof *out)) {
        return KERR_INVALID;
    }
    kernel_lock();
    SeqJob *job = seq_find(handle);
    if (job != NULL) {
        seq_status_read(job, out);
    }
    kernel_unlock();
    return job == NULL ? KERR_INVALID : 0;
}

int32_t SeqData(uint32_t handle, uint32_t *base, uint32_t *bytes)
{
    if (base == bytes || !seq_ram(base, sizeof *base) || !seq_ram(bytes, sizeof *bytes)) {
        return KERR_INVALID;
    }
    kernel_lock();
    SeqJob *job = seq_find(handle);
    if (job != NULL && job->immutable_data) {
        job = NULL;
    }
    if (job != NULL) {
        *base = job->data;
        *bytes = job->bytes;
    }
    kernel_unlock();
    return job == NULL ? KERR_INVALID : 0;
}

static int32_t stream_write(uint32_t handle, uint32_t reg, uint32_t data)
{
    int32_t result = KERR_INVALID;

    kernel_lock();
    SeqJob *job = seq_find(handle);
    if (job != NULL && (job->authority & SEQ_AUTH_SOUND) &&
        __builtin_mmio_write32(seq_job_bank(job) + reg, data) == 0) {
        result = 0;
    }
    kernel_unlock();
    return result;
}

int32_t SeqPublish(uint32_t handle, uint32_t tail)
{
    return stream_write(handle, SQ_TAIL, tail);
}

int32_t SeqFinish(uint32_t handle)
{
    return stream_write(handle, SQ_CONTROL, SQ_FINISH);
}
#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
