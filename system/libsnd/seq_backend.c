/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "seq_backend.h"

#include <cons32.h>
#include <kernel.h>

typedef int32_t (*OpenFn)(const SeqConfig *);
typedef int32_t (*CloseFn)(uint32_t);
typedef int32_t (*StatusFn)(uint32_t, SeqStatusInfo *);
#if __CONS32_PROFILE__
typedef int32_t (*WaitFn)(uint32_t, uint32_t, uint32_t, SeqStatusInfo *);
typedef int32_t (*StopStatusFn)(uint32_t, SeqStatusInfo *);
#define SEQ_FEATURES ((const volatile uint32_t *)0xf005e018u)
#define SEQ_STATE(handle) ((const volatile uint32_t *)(0xf005e128u + 0x80u * ((handle) & 3u)))
#define SEQ_TERMINAL_STATE 9u
#endif
#if SND_SEQ_RESIDENT_TRIAL
typedef int32_t (*DataFn)(uint32_t, uint32_t *, uint32_t *);
typedef int32_t (*PublishFn)(uint32_t, uint32_t);
#endif

static OpenFn open_job;
static CloseFn close_job;
static StatusFn status_job;
#if __CONS32_PROFILE__
static WaitFn wait_job;
static StopStatusFn stop_sample_job;
#endif
#if SND_SEQ_RESIDENT_TRIAL
static DataFn data_job;
static PublishFn publish_job;
#endif

bool snd_seq_available(void)
{
    /* Both old machines and old kernels leave bit 8 clear. Avoid probing an unmapped page. */
    if ((*CONS32_IRQ_ENABLE & (1u << 8)) == 0) {
        return false;
    }
    if (open_job == 0) {
        close_job = (CloseFn)SymLookup("SeqClose");
        status_job = (StatusFn)SymLookup("SeqStatus");
#if SND_SEQ_RESIDENT_TRIAL
        data_job = (DataFn)SymLookup("SeqData");
        publish_job = (PublishFn)SymLookup("SeqPublish");
        if (data_job == 0 || publish_job == 0) {
            return false;
        }
#endif
        if (close_job != 0 && status_job != 0) {
            open_job = (OpenFn)SymLookup("SeqOpen");
        }
    }
    return open_job != 0;
}

uint32_t snd_seq_open(const SeqConfig *config)
{
    int32_t result = open_job(config);

    return result > 0 ? (uint32_t)result : 0;
}

void snd_seq_close(uint32_t handle)
{
    if (handle != 0) {
        close_job(handle);
    }
}

bool snd_seq_status(uint32_t handle, SeqStatusInfo *out)
{
    return handle != 0 && status_job(handle, out) == 0;
}

#if __CONS32_PROFILE__
bool snd_seq_sample_available(void)
{
    if (!snd_seq_available()) {
        return false;
    }
    if (stop_sample_job == NULL) {
        stop_sample_job = (StopStatusFn)SymLookup("SeqStopStatus");
    }
    uint32_t features;
    return stop_sample_job != NULL && __builtin_mmio_read32(SEQ_FEATURES, &features) == 0 &&
           (features & SEQ_FEATURE_SAMPLE_BATCH) != 0;
}

bool snd_seq_stop_sample(uint32_t handle, SeqStatusInfo *out)
{
    return stop_sample_job(handle, out) == 0;
}

bool snd_seq_terminal(uint32_t handle)
{
    return (*SEQ_STATE(handle) & 0xffu) >= SEQ_TERMINAL_STATE;
}

int32_t snd_seq_wait_result(uint32_t handle, uint32_t timeout_ms)
{
    if (wait_job == 0) {
        wait_job = (WaitFn)SymLookup("SeqWait");
    }
    SeqStatusInfo status;
    uint32_t terminal = SEQ_EVENT_DONE | SEQ_EVENT_ERROR | SEQ_EVENT_CANCELLED;
    return wait_job != 0 ? wait_job(handle, terminal, timeout_ms, &status)
                         : CONS32_DEVICE_FAULT_UNAVAILABLE;
}

bool snd_seq_wait_terminal(uint32_t handle, uint32_t timeout_ms)
{
    return snd_seq_wait_result(handle, timeout_ms) == 0;
}
#endif

#if SND_SEQ_RESIDENT_TRIAL
bool snd_seq_data(uint32_t handle, uint32_t **data, uint32_t bytes)
{
    uint32_t base;
    uint32_t available;

    if (data_job(handle, &base, &available) != 0 || available != bytes || base == 0) {
        return false;
    }
    *data = (uint32_t *)base;
    return true;
}

bool snd_seq_publish(uint32_t handle, uint32_t tail)
{
    return publish_job(handle, tail) == 0;
}
#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
