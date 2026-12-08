/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include "../../kernel/seq_abi.h"

#if __CONS32_PROFILE__

/* A direct CPU kick measured lower latency on the single-write submission path. */
#ifndef GFX_SEQ_QUEUE_TRIAL
#define GFX_SEQ_QUEUE_TRIAL 0
#endif

#define QUEUE_KICK 0x1005c108u
#define SIGNAL_ADMITTED 0x50000000u
#define ADMITTED_EVENT 1u
#define ADMISSION_MS 2u

#define SEQ_CHANNEL_BASE ((const __device uint32_t *)0xf005e100u)
#define SEQ_CHANNEL_STRIDE 32u
enum { SEQ_GENERATION_WORD = 11, SEQ_PC_WORD = 14 };

typedef int32_t (*OpenFn)(const SeqConfig *);
typedef int32_t (*CloseFn)(uint32_t);
typedef int32_t (*WaitFn)(uint32_t, uint32_t, uint32_t, SeqStatusInfo *);

static OpenFn open_job;
static CloseFn close_job;
static WaitFn wait_job;

static bool sequencer_available(void)
{
    if ((*CONS32_IRQ_ENABLE & (1u << 8)) == 0) {
        return false;
    }
    if (open_job == NULL) {
        close_job = (CloseFn)SymLookup("SeqClose");
        wait_job = (WaitFn)SymLookup("SeqWait");
        if (close_job != NULL && wait_job != NULL) {
            open_job = (OpenFn)SymLookup("SeqOpen");
        }
    }
    return open_job != NULL;
}

/* STOP and the retained PC establish whether the same generation reached its kick.
 * SeqClose may enable IE. Mask it again before reading either word of the stopped channel. */
static bool stop_before_kick(uint32_t job, uint32_t generation)
{
    uint32_t enabled = gfx_irq_save();
    int32_t closed = close_job(job);
    __builtin_di();
    const volatile uint32_t *channel = SEQ_CHANNEL_BASE + (job & 3u) * SEQ_CHANNEL_STRIDE;
    bool untouched = closed == 0 && channel[SEQ_GENERATION_WORD] == generation &&
                     channel[SEQ_PC_WORD] == 0;
    gfx_irq_restore(enabled);
    return untouched;
}

static bool admitted(uint32_t job, Cons32DeviceStatus *status)
{
    SeqStatusInfo result = {0};
    int32_t waited = wait_job(job, ADMITTED_EVENT | SEQ_EVENT_ERROR | SEQ_EVENT_DONE |
                                  SEQ_EVENT_CANCELLED, ADMISSION_MS, &result);
    /* The status read samples PC before EVENTS. The later admission signal is also proof. */
    if (waited >= 0 && (result.pc != 0 || (result.events & ADMITTED_EVENT) != 0)) {
        gfx_state.queue_job = job;
        *status = CONS32_DEVICE_OK;
        return true;
    }
    if (stop_before_kick(job, result.generation)) {
        return false;
    }
    *status = CONS32_DEVICE_CONFLICT;
    return true;
}

bool gfx_queue_try_seq(uint32_t flags, Cons32DeviceStatus *status)
{
    if (!GFX_SEQ_QUEUE_TRIAL || flags != 0 || !gfx_state.queue_raster_only ||
        gfx_state.route == 0 || __builtin_rdctx(7) == 0 || !sequencer_available()) {
        return false;
    }

    uint32_t enabled = gfx_irq_save();
    Cons32DeviceStatus ready = gfx_guard(true);
    if (ready == CONS32_DEVICE_OK) {
        *CONS32_BLIT_QUEUE_CONTROL = 0;
    }
    gfx_irq_restore(enabled);
    if (ready != CONS32_DEVICE_OK) {
        return false;
    }

    uint32_t base = gfx_state.queue_base;
    uint32_t list[6] = {QUEUE_KICK, base, SIGNAL_ADMITTED, 0, 0, 0};
    SeqConfig config = {list, 3, NULL, 0, 0, SEQ_AUTH_GRAPHICS, base,
                        GFX_DESCRIPTOR_BYTES * gfx_state.queue_count};
    int32_t job = open_job(&config);
    return job > 0 && admitted((uint32_t)job, status);
}

void gfx_queue_close_seq(void)
{
    if (gfx_state.queue_job != 0) {
        close_job(gfx_state.queue_job);
        gfx_state.queue_job = 0;
    }
}

#else

bool gfx_queue_try_seq(uint32_t flags, Cons32DeviceStatus *status)
{
    (void)flags;
    (void)status;
    return false;
}

void gfx_queue_close_seq(void)
{
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
