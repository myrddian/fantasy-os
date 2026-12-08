/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "sample_clip.h"

#include "seq_backend.h"

#include <cons32.h>

#define SAMPLE_CLIP_HANDLE_INDEX (SND_CHANNELS + 1u)

static SndQueuedSampleClip clip;

static void release_clip(bool stop)
{
    snd_seq_close(clip.job);
    clip.job = 0;
    if (clip.lane != 0) {
        uint32_t lane = clip.lane - 1;
        if (stop) {
            snd_backend_channel_stop(lane);
        }
        snd_clear_pins(lane);
        snd_lane_retire(snd_session.channels, lane);
        clip.lane = 0;
    }
    snd_session.pending_sample_refs[clip.setup.sample_slot]--;
    clip.handle = 0;
}

void snd_sample_clip_reset(void)
{
    if (clip.handle != 0) {
        release_clip(true);
    }
}

void snd_sample_clip_reassign(void)
{
    /* The caller will program the stolen channel after revoking the list. */
    release_clip(false);
}

static bool resolve_event(const SndSampleEvent *event, uint32_t control, SndSampleWrite *write)
{
    write->offset = event->offset;
    write->value = event->value;
    switch (event->kind) {
    case SND_SAMPLE_CLIP_RATE:
        write->reg = SAMPLE_CLIP_RATE_REG;
        return event->value <= SND_RATE_MAX;
    case SND_SAMPLE_CLIP_VOLUME:
        write->reg = SAMPLE_CLIP_VOLUME_REG;
        return event->value <= 255u;
    case SND_SAMPLE_CLIP_PAN:
        write->reg = SAMPLE_CLIP_PAN_REG;
        return event->value <= 255u;
    case SND_SAMPLE_CLIP_RETRIGGER:
        write->reg = SAMPLE_CLIP_CONTROL_REG;
        write->value = control | CONS32_CHANNEL_PLAY;
        return event->value == 0;
    case SND_SAMPLE_CLIP_STOP:
        write->reg = SAMPLE_CLIP_CONTROL_REG;
        return event->value == 0;
    default:
        return false;
    }
}

static bool prepare_clip(const SndSampleClip *source, const SndEdge *origin)
{
    if (source->count == 0 || source->count > SND_SAMPLE_CLIP_MAX_EVENTS ||
        source->capacity < source->count ||
        !snd_buffer(source->events, source->count * sizeof(*source->events), 4)) {
        return false;
    }
    uint32_t previous = 0;
    uint32_t writes = 0;
    clip.batches = 0;
    for (uint32_t i = 0; i < source->count; i++) {
        SndSampleEvent event = source->events[i];
        bool last = i + 1 == source->count;
        if (event.offset == 0 || event.offset < previous || event.offset > 0x7fffffffu ||
            last != (event.kind == SND_SAMPLE_CLIP_STOP) || (last && event.offset == previous) ||
            !resolve_event(&event, clip.setup.control, &clip.writes[i])) {
            return false;
        }
        if (event.offset != previous) {
            clip.batches++;
            writes = 0;
        }
        if (++writes > SEQ_SAMPLE_MAX_WRITES) {
            return false;
        }
        previous = event.offset;
    }
    clip.finish = *origin;
    snd_edge_add_word(&clip.finish, previous + SAMPLE_CLIP_FINISH_GRACE);
    return snd_edge_compare(&clip.finish, origin) > 0;
}

Cons32DeviceStatus snd_sample_clip_at(const SndSampleClip *source, uint32_t priority,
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
    SndSampleClip input = *source;
    SndEdge start = *origin;
    status = snd_prepare_channel(&input.play, &clip.setup);
    if (status != CONS32_DEVICE_OK || !prepare_clip(&input, &start)) {
        return CONS32_DEVICE_INVALID;
    }
    clip.play = input.play;
    clip.origin = start;
    clip.priority = priority;
    clip.count = input.count;
    clip.cursor = 0;
    clip.generation++;
    clip.handle = snd_handle(SND_HANDLE_EFFECT, SAMPLE_CLIP_HANDLE_INDEX, clip.generation);
    snd_session.pending_sample_refs[clip.setup.sample_slot]++;
    *out = clip.handle;
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_sample_clip_cancel(uint32_t handle)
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

bool snd_sample_clip_due(SndEdge *out)
{
    if (clip.handle == 0) {
        return false;
    }
    *out = clip.origin;
    if (clip.job != 0) {
        *out = clip.finish;
    } else if (clip.lane != 0) {
        snd_edge_add_word(out, clip.writes[clip.cursor].offset);
    }
    return true;
}

static Cons32DeviceStatus start_clip(void)
{
    snd_reap_channels();
    int32_t lane = snd_lane_choose(snd_session.channels, clip.priority);
    if (lane < 0) {
        release_clip(false);
        return CONS32_DEVICE_BUSY;
    }
    snd_start_channel((uint32_t)lane, &clip.play, &clip.setup);
    snd_lane_claim(snd_session.channels, (uint32_t)lane, SND_LANE_CLIP, clip.priority);
    clip.lane = (uint32_t)lane + 1u;
#if SND_SEQ_SAMPLE_CLIP && __CONS32_PROFILE__
    clip.job = snd_sample_clip_seq_open(&clip);
    clip.wait_reported[0] = 0;
    clip.wait_reported[1] = 0;
    clip.wait_reported[2] = 0;
#endif
    return CONS32_DEVICE_OK;
}

static uint32_t next_write_group(uint32_t cursor)
{
    uint32_t offset = clip.writes[cursor].offset;
    do {
        cursor++;
    } while (cursor < clip.count && clip.writes[cursor].offset == offset);
    return cursor;
}

Cons32DeviceStatus snd_sample_clip_refresh(bool cutoff)
{
#if SND_SEQ_SAMPLE_CLIP && __CONS32_PROFILE__
    if (clip.job != 0 && (cutoff || snd_seq_terminal(clip.job))) {
        SeqStatusInfo terminal;
        if (!snd_seq_stop_sample(clip.job, &terminal)) {
            /* Unknown progress can include a retrigger that must not be replayed. */
            release_clip(true);
            return CONS32_DEVICE_REFUSED;
        }
        clip.job = 0;
        if (terminal.progress == clip.batches) {
            release_clip(false);
        } else if (terminal.progress > clip.batches) {
            release_clip(true);
            return CONS32_DEVICE_REFUSED;
        } else {
            for (uint32_t i = 0; i < terminal.progress; i++) {
                clip.cursor = next_write_group(clip.cursor);
            }
        }
    }
#else
    (void)cutoff;
#endif
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_sample_clip_service(void)
{
    if (clip.lane == 0) {
        return start_clip();
    }
    if (clip.job != 0) {
        return snd_sample_clip_refresh(true);
    }
    uint32_t base = (uint32_t)CONS32_CHANNEL_START(clip.lane - 1u);
    uint32_t end = next_write_group(clip.cursor);
    for (; clip.cursor < end; clip.cursor++) {
        const SndSampleWrite *write = &clip.writes[clip.cursor];
        *(volatile uint32_t *)(base + 4u * write->reg) = write->value;
    }
    if (clip.cursor == clip.count) {
        release_clip(false);
    }
    return CONS32_DEVICE_OK;
}

uint32_t snd_sample_clip_ended(void)
{
#if SND_SEQ_SAMPLE_CLIP && __CONS32_PROFILE__
    return clip.job != 0 && snd_owner() == CONS32_DEVICE_OK && snd_seq_terminal(clip.job);
#else
    return 0;
#endif
}

#if SND_SEQ_SAMPLE_CLIP && __CONS32_PROFILE__
bool snd_sample_clip_wait(const SndEdge *deadline, const SndEdge *now, Cons32DeviceStatus *status)
{
    if (clip.job == 0 || clip.wait_reported[0] == clip.job) {
        return false;
    }
    *status = snd_sample_clip_wait_jobs(&clip, deadline, now);
    return true;
}
#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
