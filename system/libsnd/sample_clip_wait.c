/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "sample_clip.h"

#if SND_SEQ_SAMPLE_CLIP && __CONS32_PROFILE__
#include "mod_sequence.h"
#include "seq_backend.h"

#include <cons32.h>
#include <kernel.h>

#define WAIT_POLL_EDGES 16000u
#define WAIT_TICK_EDGES 160000u
#define WAIT_TICK_MS 10u

static bool terminal_notice(const uint32_t *jobs, uint32_t *reported)
{
    bool ready = false;
    for (uint32_t i = 0; i < 3; i++) {
        if (jobs[i] != 0 && jobs[i] != reported[i] && snd_seq_terminal(jobs[i])) {
            reported[i] = jobs[i];
            ready = true;
        }
    }
    return ready;
}

static Cons32DeviceStatus wait_checkpoint(uint32_t job, bool other_jobs, uint32_t now,
                                          uint32_t distance)
{
    if (!other_jobs && distance >= 2u * WAIT_TICK_EDGES && (*CONS32_IRQ_ENABLE & (1u << 8)) != 0) {
        /* Leave at least one tick for edge-alarm checks before the absolute deadline. */
        uint32_t timeout = (distance / WAIT_TICK_EDGES - 1u) * WAIT_TICK_MS;
        if (snd_seq_wait_result(job, timeout) >= 0) {
            return CONS32_DEVICE_OK;
        }
    }
    uint32_t step = distance < WAIT_POLL_EDGES ? distance : WAIT_POLL_EDGES;
    return SleepUntil(now + step);
}

Cons32DeviceStatus snd_sample_clip_wait_jobs(SndQueuedSampleClip *clip, const SndEdge *deadline,
                                             const SndEdge *start)
{
    uint32_t jobs[3] = {clip->job, snd_synth_clip_seq_job(), 0};
#if SND_SEQ_MOD
    jobs[2] = snd_mod_seq_job();
#endif
    SndEdge now = *start;
    SndEdge limit = now;
    snd_edge_add_word(&limit, SND_WAIT_CHECKPOINT_EDGES);
    bool bounded = snd_edge_compare(&limit, deadline) < 0;
    const SndEdge *end = bounded ? &limit : deadline;

    for (;;) {
        if (terminal_notice(jobs, clip->wait_reported)) {
            return CONS32_DEVICE_PENDING;
        }
        if (snd_edge_compare(end, &now) <= 0) {
            return bounded ? CONS32_DEVICE_PENDING : CONS32_DEVICE_OK;
        }
        bool other_jobs = (jobs[1] != 0 && jobs[1] != clip->wait_reported[1]) ||
                          (jobs[2] != 0 && jobs[2] != clip->wait_reported[2]);
        Cons32DeviceStatus status = wait_checkpoint(jobs[0], other_jobs, now.low, end->low - now.low);
        if (status < 0) {
            return status;
        }
        snd_clock_sample(&now);
    }
}
#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
