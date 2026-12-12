/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "seq_internal.h"

#if __CONS32_PROFILE__
#include "console_switch.h"
#include "gfx_device.h"
#include "timing.h"

#include <string.h>

#define SEQ_MAX_PAIRS 4096u
#define SEQ_MAX_DESCRIPTORS 256u
#define SEQ_MAX_DATA 1048576u

static bool config_valid(const SeqConfig *config)
{
    uint32_t authority = config->authority & 3u;
    uint32_t sound_masks = config->authority & (SEQ_VOICE_MASK | SEQ_AUTH_SAMPLE_MASK);

    if (config->list_count == 0 || config->list_count > SEQ_MAX_PAIRS ||
        !seq_ram(config->list, config->list_count * 8u) ||
        config->descriptor_count > SEQ_MAX_DESCRIPTORS ||
        config->data_bytes > SEQ_MAX_DATA || (config->data_bytes & 3u) != 0 ||
        (config->authority & ~(SEQ_VOICE_MASK | SEQ_AUTH_SAMPLE_MASK | 3u)) != 0 ||
        authority == 3u || (authority != SEQ_AUTH_SOUND && sound_masks != 0)) {
        return false;
    }
    if ((sound_masks & SEQ_AUTH_SAMPLE_MASK) != 0 &&
        (!seq_sample_available() || (sound_masks & SEQ_VOICE_MASK) != 0 ||
         config->descriptor_count != 0 || config->data_bytes != 0)) {
        return false;
    }
    if (config->descriptor_count != 0) {
        if (!seq_ram(config->descriptors, config->descriptor_count * 16u) || authority == 0) {
            return false;
        }
    }
    if (config->scratch_bytes == 0) {
        return config->scratch_base == 0;
    }
    if (gfx_device_v2) {
        return false; /* peripherals v14 retires Blitter scratch (kernel v9 §The sequencer, K17) */
    }
    uint32_t offset = config->scratch_base - (uint32_t)CONS32_BLIT_SCRATCH;
    return authority == SEQ_AUTH_GRAPHICS &&
           ((config->scratch_base | config->scratch_bytes) & 3u) == 0 &&
           config->scratch_bytes <= 262144u && offset <= 262144u - config->scratch_bytes;
}

/* Test every descriptor's storage extent after copying it to the kernel's pool run. The
 * device still validates the opcode and endpoint when it fetches the immutable descriptor. */
static bool rebase_descriptors(const SeqConfig *config, uint32_t *desc, uint32_t data,
                               bool immutable_data)
{
    for (uint32_t i = 0; i < config->descriptor_count; i++, desc += 4) {
        uint32_t offset = desc[0];
        uint32_t words = desc[2];
        if (config->authority & SEQ_AUTH_SOUND) {
            words = desc[1];
            if (words < 64 || words > 65536u || (words & (words - 1u)) ||
                desc[2] > words || desc[3] != 0) {
                return false;
            }
        } else if (words == 0 || words > SEQ_MAX_DATA / 4u || desc[3] > 1 ||
                   (immutable_data && desc[3] != 0) ||
                   (desc[1] & 3u)) {
            return false;
        }
        if ((offset & 3u) || offset > config->data_bytes ||
            words > (config->data_bytes - offset) / 4u) {
            return false;
        }
        desc[0] = data + offset;
    }
    return true;
}

static bool claims_conflict(const SeqConfig *config, const SeqJob *job)
{
    if (job->pages == 0) {
        return false;
    }
    if ((job->authority & config->authority & (SEQ_VOICE_MASK | SEQ_AUTH_SAMPLE_MASK)) != 0) {
        return true;
    }
    return config->scratch_bytes != 0 && job->scratch_bytes != 0 &&
           config->scratch_base < job->scratch + job->scratch_bytes &&
           job->scratch < config->scratch_base + config->scratch_bytes;
}

static SeqJob *available_job(const SeqConfig *config)
{
    SeqJob *slot = NULL;

    for (uint32_t i = 0; i < SEQ_CHANNELS; i++) {
        SeqJob *job = &seq_jobs[i];

        if (claims_conflict(config, job)) {
            return NULL;
        }
        if (slot == NULL && job->owner == NULL && job->pages == 0 &&
            job->generation == 0 && seq_terminal(SEQ_BANK(i)[SQ_STATUS] & 0xffu)) {
            slot = job;
        }
    }
    return slot;
}

/* The driver holds the scheduler lock and supplies RAM whose lifetime it controls. */
int32_t seq_system_open(uint32_t authority, uint32_t target, uint32_t data, uint32_t bytes)
{
    if (!seq_system_available(authority) || !seq_ram((void *)data, bytes)) {
        return KERR_INVALID;
    }
    SeqConfig config = {0};
    seq_reap();
    SeqJob *job = available_job(&config);
    if (job == NULL) {
        return KERR_BUSY;
    }
    volatile uint32_t *bank = seq_job_bank(job);
    uint32_t saved[SQ_CONTROL];
    uint32_t fields[SQ_CONTROL] = {0, 0, 0, 0, data, bytes, authority, 0, 0};
    uint32_t saved_target = bank[SQ_SYSTEM_TARGET];
    for (uint32_t i = 0; i < SQ_CONTROL; i++) {
        saved[i] = bank[i];
        bank[i] = fields[i];
    }
    bank[SQ_SYSTEM_TARGET] = target;
    uint32_t refused = __builtin_mmio_write32(bank + SQ_CONTROL, SQ_START_SYSTEM_COPY);
    bank = seq_job_bank(job);
    if (refused != 0) {
        for (uint32_t i = 0; i < SQ_CONTROL; i++) {
            bank[i] = saved[i];
        }
        bank[SQ_SYSTEM_TARGET] = saved_target;
        return (refused & 0xffu) == 4u ? KERR_BUSY : KERR_INVALID;
    }
    job->owner = sched_current();
    job->authority = authority;
    job->generation = bank[SQ_GENERATION];
    return seq_new_handle(job);
}

static int32_t start_job(SeqJob *job)
{
    volatile uint32_t *bank = seq_job_bank(job);
    uint32_t desc = job->descriptor_count == 0 ? 0 : job->allocation + job->list_count * 8u;
    uint32_t saved[SQ_CONTROL];
    uint32_t fields[SQ_CONTROL] = {
        job->allocation, job->list_count, desc, job->descriptor_count, job->data, job->bytes,
        job->authority, job->scratch, job->scratch_bytes
    };
    for (uint32_t i = 0; i < SQ_CONTROL; i++) {
        saved[i] = bank[i];
        bank[i] = fields[i];
    }
    uint32_t saved_target = 0;
    if (seq_system_available(SEQ_AUTH_DISK) || seq_system_available(SEQ_AUTH_CONSOLE)) {
        saved_target = bank[SQ_SYSTEM_TARGET];
        bank[SQ_SYSTEM_TARGET] = 0;
    }
    uint32_t refused = __builtin_mmio_write32(bank + SQ_CONTROL, SQ_START);
    if (refused != 0) {
        for (uint32_t i = 0; i < SQ_CONTROL; i++) {
            bank[i] = saved[i];
        }
        if (saved_target != 0) {
            bank[SQ_SYSTEM_TARGET] = saved_target;
        }
        return (refused & 0xffu) == 4u ? KERR_BUSY : KERR_INVALID;
    }
    job->generation = bank[SQ_GENERATION];
    return 0;
}

static bool permitted(const Task *task, const SeqConfig *config)
{
    if (task->entry->id == 0) {
        return false;
    }
    return (!(config->authority & SEQ_AUTH_SOUND) || sound_owned(task)) &&
           (!(config->authority & SEQ_AUTH_GRAPHICS) || graphics_owned(task));
}

/* The reserved channel tracks its pages while the task makes private copies outside the lock.
 * If the task ends before START, its generation is zero and teardown frees it without MMIO. */
static bool prepare(SeqJob *job, const SeqConfig *config, const void *source)
{
    uint32_t base = job->allocation;
    uint32_t list_bytes = 8u * config->list_count;
    uint32_t desc_bytes = 16u * config->descriptor_count;
    uint32_t desc = base + list_bytes;

    memcpy((void *)base, config->list, list_bytes);
    if (desc_bytes != 0) {
        memcpy((void *)desc, config->descriptors, desc_bytes);
        if (!rebase_descriptors(config, (uint32_t *)desc, job->data, source != NULL)) {
            return false;
        }
    }
    if (source != NULL) {
        memcpy((void *)job->data, source, job->bytes);
    } else if (job->bytes != 0) {
        memset((void *)job->data, 0, job->bytes);
    }
    return true;
}

static int32_t admit(SeqJob *job, Task *owner, const SeqConfig *config, const void *source)
{
    uint32_t list_bytes = 8u * config->list_count;
    uint32_t desc_bytes = 16u * config->descriptor_count;
    uint32_t pages = (list_bytes + desc_bytes + config->data_bytes + PAGE_SIZE - 1u) / PAGE_SIZE;
    uint32_t base = PagesAlloc(pages);

    if (base == 0) {
        return KERR_NO_SPACE;
    }
    job->allocation = base;
    job->pages = pages;
    job->owner = owner;
    job->authority = config->authority;
    job->scratch = config->scratch_base;
    job->scratch_bytes = config->scratch_bytes;
    job->data = config->data_bytes == 0 ? 0 : base + list_bytes + desc_bytes;
    job->bytes = config->data_bytes;
    job->list_count = config->list_count;
    job->descriptor_count = config->descriptor_count;

    kernel_unlock();
    bool valid = prepare(job, config, source);
    kernel_lock();
    int32_t rejected = valid ? KERR_NOT_FOUND : KERR_INVALID;
    if (!valid || !permitted(owner, config)) {
        seq_free_job(job);
        return rejected;
    }
    if ((config->authority & SEQ_AUTH_GRAPHICS) != 0 && console_switch_holds_jobs()) {
        seq_free_job(job); /* a text console is shown over the owner (ruling G1-R20) */
        return KERR_BUSY;
    }
    job->immutable_data = source != NULL;
    int32_t started = job->immutable_data ? 0 : start_job(job);
    if (started != 0) {
        seq_free_job(job);
        return started;
    }
    return seq_new_handle(job);
}

static int32_t open_job(const SeqConfig *input, const void *source)
{
    if (!seq_ram(input, sizeof *input)) {
        return KERR_INVALID;
    }
    kernel_lock();
    SeqConfig config = *input;
    int32_t result = KERR_INVALID;
    if (config_valid(&config) && (source == NULL || (config.authority == SEQ_AUTH_GRAPHICS &&
        config.data_bytes != 0 && seq_ram(source, config.data_bytes)))) {
        Task *task = sched_current();

        result = KERR_NOT_FOUND;
        if (permitted(task, &config)) {
            result = KERR_BUSY;
            if (seq_available()) {
                seq_reap();
                SeqJob *job = available_job(&config);
                if (job != NULL) {
                    result = admit(job, task, &config, source);
                }
            }
        }
    }
    kernel_unlock();
    return result;
}

int32_t SeqOpen(const SeqConfig *input)
{
    return open_job(input, NULL);
}

int32_t SeqPrepareGraphics(const SeqConfig *input, const void *source)
{
    return source == NULL ? KERR_INVALID : open_job(input, source);
}

int32_t SeqStartGraphics(uint32_t handle)
{
    int32_t result = KERR_INVALID;
    kernel_lock();
    SeqJob *job = seq_find_prepared(handle);
    if (job != NULL) {
        if (!graphics_owned(job->owner)) {
            result = KERR_NOT_FOUND;
        } else if (SceneLessee() != 0 || console_switch_holds_jobs() ||
                   !seq_terminal(seq_job_bank(job)[SQ_STATUS] & 0xffu)) {
            result = KERR_BUSY;
        } else {
            result = start_job(job);
        }
    }
    kernel_unlock();
    return result;
}
#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
