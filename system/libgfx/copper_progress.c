/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "copper.h"

typedef struct CopperWork {
    uint32_t domain, requested, selection, bank, count, offset;
} CopperWork;

static CopperWork work;

static Cons32DeviceStatus begin(uint32_t domain, bool commit)
{
    Cons32DeviceStatus status = gfx_copper_idle(domain);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (GFX_V2() && domain == CONS32_GFX_COPPER_SCENE) {
        return GFX2_UNPORTED;
    }
    work.domain = domain;
    work.requested = *gfx_copper_selector(domain);
    work.count = 0;
    work.offset = 0;
    work.selection = 0;
    if (commit) {
        uint32_t effective = domain == CONS32_GFX_COPPER_DISPLAY ?
                                 (*CONS32_DISPLAY_COPPER_STATUS & COPPER_SELECTED) : 0u;
        work.bank = gfx_copper_choose_bank(work.requested, effective);
        work.selection = CONS32_COPPER_ENABLE | (work.bank << 1);
        work.count = 2u * (gfx_copper_draft.count + 1u);
        gfx_copper_draft.words[work.count - 2u] = 0;
        gfx_copper_draft.words[work.count - 1u] = 0;
    }
    gfx_job_begin(GFX_COPPER);
    return CONS32_DEVICE_PENDING;
}

Cons32DeviceStatus gfx_copper_commit_begin(void)
{
    if (!gfx_copper_draft.open) {
        return CONS32_DEVICE_INVALID;
    }
    return begin(gfx_copper_draft.domain, true);
}

Cons32DeviceStatus gfx_copper_off_begin(uint32_t domain)
{
    if (domain > CONS32_GFX_COPPER_DISPLAY) {
        return CONS32_DEVICE_INVALID;
    }
    return begin(domain, false);
}

static Cons32DeviceStatus selected(GfxJob *job)
{
    uint32_t enabled = gfx_irq_save();
    Cons32DeviceStatus status = work.count == 0 ? gfx_copper_emit_guard(work.domain) :
        gfx_copper_check_bank(work.domain, work.requested, work.selection);
    if (status == CONS32_DEVICE_OK && *gfx_copper_selector(work.domain) != work.requested) {
        status = CONS32_DEVICE_CONFLICT;
    }
    if (status == CONS32_DEVICE_OK) {
        *gfx_copper_selector(work.domain) = work.selection;
        job->epoch = *CONS32_VIDEO_FRAME;
        if (work.count != 0) {
            gfx_copper_draft.open = false;
        }
    }
    gfx_irq_restore(enabled);
    if (status == CONS32_DEVICE_OK && work.domain == CONS32_GFX_COPPER_DISPLAY) {
        job->admitted = true;
        job->wait = CONS32_GFX_WAIT_FRAME;
        return CONS32_DEVICE_PENDING;
    }
    return status;
}

static Cons32DeviceStatus write_batch(void)
{
    uint32_t end = work.offset + GFX_BATCH;
    if (end > work.count) {
        end = work.count;
    }
    volatile uint32_t *target = work.domain == CONS32_GFX_COPPER_DISPLAY ?
                                    CONS32_DISPLAY_COPPER_BANK(work.bank) :
                                    CONS32_SCENE_COPPER_BANK(work.bank);
    uint32_t enabled = gfx_irq_save();
    Cons32DeviceStatus status = gfx_copper_check_bank(work.domain, work.requested, work.selection);
    if (status == CONS32_DEVICE_OK) {
        while (work.offset < end) {
            target[work.offset] = gfx_copper_draft.words[work.offset];
            work.offset++;
        }
    }
    gfx_irq_restore(enabled);
    return status == CONS32_DEVICE_OK ? CONS32_DEVICE_PENDING : status;
}

Cons32DeviceStatus gfx_copper_step(void)
{
    GfxJob *job = &gfx_state.job;
    if (job->admitted) {
        Cons32DeviceStatus status =
            gfx_copper_poll_display(work.selection, job->epoch, &job->result);
        if (status == CONS32_DEVICE_PENDING) {
            job->wait = CONS32_GFX_WAIT_FRAME;
        }
        return status;
    }
    return work.offset < work.count ? write_batch() : selected(job);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
