/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "synth_clip.h"

#include "seq_backend.h"

#include <cons32.h>

#define CLIP_HANDLE_INDEX SND_CHANNELS
#define SEQ_DONE_STATE 9u

static SndQueuedClip clip;

static void release_clip(bool stop_voice)
{
    snd_seq_close(clip.job);
    clip.job = 0;
    if (clip.lane != 0) {
        uint32_t voice = clip.lane & 63u;
        if (snd_session.voice_holds[voice] == clip.lane) {
            snd_session.voice_holds[voice] = 0;
        }
        if (stop_voice && snd_lane_find(snd_session.voices, SND_HANDLE_VOICE, clip.lane) >= 0) {
            snd_backend_voice_stop(voice);
            snd_lane_retire(snd_session.voices, voice);
        }
        clip.lane = 0;
    }
    clip.handle = 0;
}

void snd_clip_reset(void)
{
    if (clip.handle != 0) {
        release_clip(true);
    }
}

void snd_clip_voice_reassign(uint32_t voice)
{
    if (clip.lane != 0 && (clip.lane & 63u) == voice) {
        /* The allocator overwrites this voice only after the private list has stopped. */
        release_clip(false);
    }
}

static bool prepare_clip(const SndSynthClip *source, const SndEdge *origin)
{
    if (source->count == 0 || source->count > SND_SYNTH_CLIP_MAX_EVENTS ||
        source->capacity < source->count || !snd_valid_voice(&source->voice) ||
        !snd_buffer(source->events, source->count * sizeof(*source->events), 4)) {
        return false;
    }
    uint32_t previous = 0;
    uint32_t control = source->voice.control | 1u;
    for (uint32_t i = 0; i < source->count; i++) {
        SndSynthEvent event = source->events[i];
        if (event.offset <= previous || event.offset > 0x7fffffffu ||
            !snd_clip_resolve(&event, &control, &clip.writes[i])) {
            return false;
        }
        if (i + 1 == source->count && (event.kind != SND_SYNTH_GATE || event.value != 0)) {
            return false;
        }
        previous = event.offset;
    }
    clip.reconcile = *origin;
    snd_edge_add_word(&clip.reconcile, previous + CLIP_READY_GRACE);
    return snd_edge_compare(&clip.reconcile, origin) > 0;
}

Cons32DeviceStatus snd_synth_clip_at(const SndSynthClip *source, uint32_t priority,
                                     const SndEdge *origin, uint32_t *out)
{
    Cons32DeviceStatus status = snd_owner();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!snd_buffer(source, sizeof(*source), 4) || !snd_buffer(origin, sizeof(*origin), 4) ||
        !snd_buffer(out, sizeof(*out), 4)) {
        return CONS32_DEVICE_INVALID;
    }
    if (clip.handle != 0) {
        return CONS32_DEVICE_BUSY;
    }
    if (clip.generation == SND_GEN_MAX) {
        return CONS32_DEVICE_NO_SPACE;
    }
    SndSynthClip input = *source;
    SndEdge start = *origin;
    if (!prepare_clip(&input, &start)) {
        return CONS32_DEVICE_INVALID;
    }
    clip.voice = input.voice;
    clip.origin = start;
    clip.priority = priority;
    clip.count = input.count;
    clip.cursor = 0;
    clip.generation++;
    clip.handle = snd_handle(SND_HANDLE_EFFECT, CLIP_HANDLE_INDEX, clip.generation);
    *out = clip.handle;
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_synth_clip_cancel(uint32_t handle)
{
    Cons32DeviceStatus status = snd_owner();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (handle == 0 || handle != clip.handle) {
        return CONS32_DEVICE_INVALID;
    }
    release_clip(true);
    return CONS32_DEVICE_OK;
}

bool snd_clip_due(SndEdge *out)
{
    if (clip.handle == 0) {
        return false;
    }
    *out = clip.origin;
    if (clip.job != 0) {
        *out = clip.reconcile;
    } else if (clip.lane != 0) {
        snd_edge_add_word(out, clip.writes[clip.cursor].offset);
    }
    return true;
}

Cons32DeviceStatus snd_clip_refresh(bool cutoff)
{
    if (clip.job == 0) {
        return CONS32_DEVICE_OK;
    }
    SeqStatusInfo status;
    if (!snd_seq_status(clip.job, &status)) {
        release_clip(true);
        return CONS32_DEVICE_REFUSED;
    }
    if (status.state >= SEQ_DONE_STATE) {
        /* PC precedes STATUS in the kernel's readout. A second terminal read is stable. */
        if (!snd_seq_status(clip.job, &status)) {
            release_clip(true);
            return CONS32_DEVICE_REFUSED;
        }
    } else if (!cutoff) {
        return CONS32_DEVICE_OK;
    }
    /* At cutoff every possible timed MOVE has already reached its service limit. */
    uint32_t prefix = status.pc / CLIP_TIMED_PAIRS;
    if (prefix >= clip.count) {
        release_clip(false);
    } else {
        snd_seq_close(clip.job);
        clip.job = 0;
        clip.cursor = prefix;
    }
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_clip_service(void)
{
    if (clip.lane == 0) {
        Cons32DeviceStatus status = snd_voice_start(&clip.voice, clip.priority, &clip.lane);
        if (status != CONS32_DEVICE_OK) {
            release_clip(false);
            return status;
        }
        snd_session.voice_holds[clip.lane & 63u] = clip.lane;
        clip.job = snd_clip_seq_open(&clip);
    } else if (clip.job != 0) {
        return snd_clip_refresh(true);
    } else {
        const SndClipWrite *write = &clip.writes[clip.cursor++];
        uint32_t base = (uint32_t)CONS32_VOICE_FREQ(clip.lane & 63u);
        *(__device uint32_t *)(base + write->reg) = write->value;
        if (clip.cursor == clip.count) {
            release_clip(false);
        }
    }
    return CONS32_DEVICE_OK;
}

#if __CONS32_PROFILE__
uint32_t snd_synth_clip_seq_job(void)
{
    return clip.job;
}

bool snd_clip_wait_terminal(const SndEdge *deadline, const SndEdge *distance)
{
    if (clip.job == 0 || distance->low < 320000u) {
        return false;
    }
    /* A clip error can make fallback work due before any current sound deadline. */
    SndEdge first;
    if (snd_next_deadline(&first) != CONS32_DEVICE_OK || snd_edge_compare(deadline, &first) != 0) {
        return false;
    }
    /* SeqWait uses 10 ms scheduler ticks. Leave at least one tick for the exact edge wait. */
    uint32_t timeout = (distance->low / 160000u - 1u) * 10u;
    return snd_seq_wait_terminal(clip.job, timeout);
}
#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
