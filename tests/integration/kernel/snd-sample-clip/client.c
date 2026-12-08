/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_snd.h>
#include <kernel.h>
#include <string.h>

#include "../../../../kernel/seq_abi.h"

#define OK CONS32_DEVICE_OK
#define SENTINEL 0x12345678u
#define START_LEAD 320000u
#define FIRST_EVENT 640000u
#define CHECK(test) do { if (!(test)) { Print("snd-sample-clip line %d\n", __LINE__); return false; } } while (0)

static const uint8_t pcm[128] = {32u, 64u, 96u, 127u, 64u, 32u, 16u, 8u};

static SndEdge after(SndEdge start, uint32_t delta)
{
    SndEdge result = {start.low + delta, start.high + (start.low + delta < start.low)};
    return result;
}

static bool wait_until(SndEdge deadline)
{
    Cons32DeviceStatus status;
    do {
        status = snd_wait(&deadline);
    } while (status == CONS32_DEVICE_PENDING);
    return status == OK;
}

static bool playing(uint32_t channel)
{
    return (*CONS32_CHANNEL_CONTROL(channel) & CONS32_CHANNEL_PLAY) != 0;
}

static SndSamplePlay segment(uint32_t sample, uint32_t loop_length)
{
    SndSamplePlay play = {sample, 0, sizeof pcm, 0, loop_length, 0x10000u, 100, 128, 0};
    return play;
}

static bool start(const SndEdge *origin)
{
    SndEdge deadline;
    CHECK(snd_next_deadline(&deadline) == OK);
    CHECK(deadline.low == origin->low && deadline.high == origin->high);
    CHECK(wait_until(*origin) && snd_update() == OK);
    return true;
}

static bool reject_invalid(uint32_t sample)
{
    SndSampleEvent events[] = {{FIRST_EVENT, SND_SAMPLE_CLIP_VOLUME, 200},
                               {FIRST_EVENT + 80000u, SND_SAMPLE_CLIP_STOP, 0}};
    SndSampleClip clip = {segment(sample, 0), events, 2, 2};
    SndEdge origin;
    uint32_t handle = SENTINEL;
    CHECK(snd_time(&origin) == OK);
    CHECK(snd_sample_clip_at(&clip, 0, &origin, NULL) == CONS32_DEVICE_INVALID);
    events[0].offset = 0;
    CHECK(snd_sample_clip_at(&clip, 0, &origin, &handle) == CONS32_DEVICE_INVALID);
    events[0].offset = events[1].offset + 1;
    CHECK(snd_sample_clip_at(&clip, 0, &origin, &handle) == CONS32_DEVICE_INVALID);
    events[0].offset = FIRST_EVENT;
    events[0].value = 256;
    CHECK(snd_sample_clip_at(&clip, 0, &origin, &handle) == CONS32_DEVICE_INVALID);
    events[0].kind = SND_SAMPLE_CLIP_RETRIGGER;
    CHECK(snd_sample_clip_at(&clip, 0, &origin, &handle) == CONS32_DEVICE_INVALID);
    events[0].value = 0;
    events[0].kind = SND_SAMPLE_CLIP_STOP;
    CHECK(snd_sample_clip_at(&clip, 0, &origin, &handle) == CONS32_DEVICE_INVALID);
    events[0].kind = SND_SAMPLE_CLIP_RETRIGGER;
    events[1].kind = SND_SAMPLE_CLIP_VOLUME;
    CHECK(snd_sample_clip_at(&clip, 0, &origin, &handle) == CONS32_DEVICE_INVALID);
    events[1].kind = SND_SAMPLE_CLIP_STOP;
    clip.capacity = 1;
    CHECK(snd_sample_clip_at(&clip, 0, &origin, &handle) == CONS32_DEVICE_INVALID);
    CHECK(handle == SENTINEL && snd_next_deadline(&origin) == CONS32_DEVICE_PENDING);
    return true;
}

static bool cancel_pending(void)
{
    const SndSampleEvent events[] = {{FIRST_EVENT, SND_SAMPLE_CLIP_STOP, 0}};
    SndEdge origin;
    uint32_t sample, handle;
    CHECK(snd_sample_upload(pcm, sizeof pcm, SND_SAMPLE_S8, &sample) == OK);
    SndSampleClip clip = {segment(sample, 0), events, 1, 1};
    CHECK(snd_time(&origin) == OK);
    origin = after(origin, START_LEAD);
    CHECK(snd_sample_clip_at(&clip, 0, &origin, &handle) == OK);
    CHECK(snd_sample_free(sample) == CONS32_DEVICE_BUSY && !playing(0));
    CHECK(snd_sample_clip_cancel(handle) == OK);
    CHECK(snd_sample_clip_cancel(handle) == CONS32_DEVICE_INVALID);
    CHECK(snd_sample_free(sample) == OK);
    CHECK(wait_until(after(origin, FIRST_EVENT + 8000u)) && snd_update() == OK);
    CHECK(!playing(0) && snd_next_deadline(&origin) == CONS32_DEVICE_PENDING);
    return true;
}

static bool replay_one_shot(uint32_t sample, bool delegated)
{
    SndSampleEvent events[] = {{FIRST_EVENT, SND_SAMPLE_CLIP_RATE, 0x15000u},
                               {FIRST_EVENT, SND_SAMPLE_CLIP_VOLUME, 20},
                               {FIRST_EVENT, SND_SAMPLE_CLIP_PAN, 40},
                               {FIRST_EVENT, SND_SAMPLE_CLIP_RETRIGGER, 0},
                               {FIRST_EVENT, SND_SAMPLE_CLIP_VOLUME, 225},
                               {FIRST_EVENT + 24000u, SND_SAMPLE_CLIP_STOP, 0}};
    SndSampleClip clip = {segment(sample, 0), events, 6, 6};
    SndEdge origin;
    uint32_t handle, other = SENTINEL;
    CHECK(snd_time(&origin) == OK);
    origin = after(origin, START_LEAD);
    CHECK(snd_sample_clip_at(&clip, 0, &origin, &handle) == OK);
    CHECK(snd_sample_clip_at(&clip, 0, &origin, &other) == CONS32_DEVICE_BUSY && other == SENTINEL);
    events[0].value = 0;
    events[1].value = 255;
    events[2].value = 255;
    clip.play.rate = 0;
    CHECK(start(&origin));
    CHECK(*CONS32_CHANNEL_RATE(0) == 0x10000u);
    CHECK(wait_until(after(origin, 180000u)));
    CHECK(!playing(0) && *CONS32_CHANNEL_POSITION(0) == sizeof pcm);
    CHECK(snd_sample_free(sample) == CONS32_DEVICE_BUSY);
    CHECK(wait_until(after(origin, FIRST_EVENT + 2600u)));
    CHECK(playing(0) == delegated);
    CHECK(*CONS32_CHANNEL_VOLUME(0) == (delegated ? 225u : 100u));
    CHECK(snd_update() == OK);
    CHECK(playing(0) && *CONS32_CHANNEL_POSITION(0) < sizeof pcm);
    CHECK(*CONS32_CHANNEL_RATE(0) == 0x15000u && *CONS32_CHANNEL_VOLUME(0) == 225u);
    CHECK(*CONS32_CHANNEL_PAN(0) == 40u);
    CHECK(wait_until(after(origin, FIRST_EVENT + 26000u)) && snd_update() == OK);
    CHECK(!playing(0) && *CONS32_CHANNEL_POSITION(0) < sizeof pcm);
    CHECK(snd_sample_clip_cancel(handle) == CONS32_DEVICE_INVALID);
    CHECK(snd_next_deadline(&origin) == CONS32_DEVICE_PENDING);
    return true;
}

static bool steal_after_prefix(uint32_t sample)
{
    const SndSampleEvent events[] = {{FIRST_EVENT, SND_SAMPLE_CLIP_RATE, 0x17000u},
                                    {FIRST_EVENT + 400000u, SND_SAMPLE_CLIP_PAN, 214},
                                    {FIRST_EVENT + 800000u, SND_SAMPLE_CLIP_STOP, 0}};
    SndSampleClip clip = {segment(sample, sizeof pcm), events, 3, 3};
    SndSamplePlay replacement = segment(sample, sizeof pcm);
    SndEdge origin;
    uint32_t handle, others[3], taken = SENTINEL;
    CHECK(snd_music_reserve(4) == OK && snd_time(&origin) == OK);
    origin = after(origin, START_LEAD);
    CHECK(snd_sample_clip_at(&clip, 0, &origin, &handle) == OK && start(&origin));
    CHECK(playing(4));
    for (uint32_t i = 0; i < 3; i++) {
        CHECK(snd_sample_play(&replacement, 2, &others[i]) == OK && (others[i] & 63u) == 5u + i);
    }
    CHECK(wait_until(after(origin, FIRST_EVENT + 18000u)) && snd_update() == OK);
    CHECK(*CONS32_CHANNEL_RATE(4) == 0x17000u);
    CHECK(snd_sample_play(&replacement, 0, &taken) == CONS32_DEVICE_BUSY && taken == SENTINEL);
    CHECK(snd_sample_play(&replacement, 1, &taken) == OK && (taken & 63u) == 4u);
    CHECK(snd_sample_clip_cancel(handle) == CONS32_DEVICE_INVALID);
    CHECK(wait_until(after(origin, FIRST_EVENT + 940000u)) && snd_update() == OK);
    CHECK(playing(4) && *CONS32_CHANNEL_RATE(4) == 0x10000u && *CONS32_CHANNEL_PAN(4) == 128u);
    CHECK(snd_sample_stop(taken) == OK);
    for (uint32_t i = 0; i < 3; i++) {
        CHECK(snd_sample_stop(others[i]) == OK);
    }
    CHECK(snd_music_release() == OK);
    return true;
}

static bool refuse_list(uint32_t sample)
{
    typedef int32_t (*OpenFn)(const SeqConfig *config);
    typedef int32_t (*CloseFn)(uint32_t handle);
    OpenFn open = (OpenFn)SymLookup("SeqOpen");
    CloseFn close_job = (CloseFn)SymLookup("SeqClose");
    const SndSampleEvent events[] = {{FIRST_EVENT, SND_SAMPLE_CLIP_VOLUME, 212},
                                    {FIRST_EVENT + 500000u, SND_SAMPLE_CLIP_STOP, 0}};
    SndSampleClip clip = {segment(sample, sizeof pcm), events, 2, 2};
    SndEdge origin;
    uint32_t handle;
    CHECK(open != NULL && close_job != NULL && snd_time(&origin) == OK);
    origin = after(origin, START_LEAD);
    uint32_t words[] = {0x20000005u, origin.low + 2400000u, SEQ_SAMPLE_BATCH, 0, 0, 0};
    SeqConfig config = {words, 3, NULL, 0, 0, SEQ_AUTH_SOUND | (1u << SEQ_AUTH_SAMPLE_SHIFT), 0, 0};
    int32_t blocker = open(&config);
    CHECK(blocker > 0);
    CHECK(snd_sample_clip_at(&clip, 0, &origin, &handle) == OK && start(&origin));
    CHECK(wait_until(after(origin, FIRST_EVENT + 8000u)));
    CHECK(*CONS32_CHANNEL_VOLUME(0) == 100u);
    CHECK(snd_update() == OK && *CONS32_CHANNEL_VOLUME(0) == 212u);
    CHECK(snd_sample_clip_cancel(handle) == OK && !playing(0));
    CHECK(close_job((uint32_t)blocker) == 0);
    return true;
}

static bool recover_after_prefix(uint32_t sample)
{
    const uint32_t second = FIRST_EVENT + 320000u;
    const uint32_t rate = second + 640000u;
    const uint32_t stop = second + 12000000u;
    const SndSampleEvent events[] = {{FIRST_EVENT, SND_SAMPLE_CLIP_VOLUME, 201},
                                    {second, SND_SAMPLE_CLIP_PAN, 231},
                                    {second, SND_SAMPLE_CLIP_RETRIGGER, 0},
                                    {rate, SND_SAMPLE_CLIP_RATE, 0x10000u},
                                    {stop, SND_SAMPLE_CLIP_STOP, 0}};
    SndSampleClip clip = {segment(sample, 0), events, 5, 5};
    SndSamplePlay effect = segment(sample, 0);
    SndEdge origin, deadline, woke;
    uint32_t handle, pending;
    clip.play.rate = 0;
    CHECK(snd_time(&origin) == OK);
    origin = after(origin, START_LEAD);
    CHECK(snd_sample_clip_at(&clip, 0, &origin, &handle) == OK && start(&origin));
    CHECK(wait_until(after(origin, FIRST_EVENT + 8000u)));
    CHECK(*CONS32_CHANNEL_VOLUME(0) == 201u);

    /* Fault injection: an out-of-range staged segment rejects the next grouped
     * retrigger. The stationary sample keeps that invalid pending set latched. */
    uint32_t address = *CONS32_CHANNEL_START(0);
    *CONS32_CHANNEL_START(0) = SND_SAMPLE_BYTES - 1u;
    *CONS32_CHANNEL_VOLUME(0) = 143u;

    /* Waiting for another sound deadline must still observe this clip's earlier fault. */
    SndEdge other = after(origin, second + 8000000u);
    CHECK(snd_effect_sample_at(&effect, 0, &other, &pending) == OK);
    CHECK(snd_next_deadline(&deadline) == OK && deadline.low == other.low && deadline.high == other.high);
    CHECK(snd_wait(&deadline) == CONS32_DEVICE_PENDING && snd_time(&woke) == OK);
    CHECK(woke.low - after(origin, second).low < 320000u);
    CHECK(*CONS32_CHANNEL_PAN(0) == 128u && *CONS32_CHANNEL_POSITION(0) == 0);
    *CONS32_CHANNEL_START(0) = address;

    /* A caller that keeps waiting without service consumes this notification only once. */
    deadline = after(woke, 32000u);
    CHECK(snd_wait(&deadline) == OK && snd_time(&woke) == OK);
    CHECK((int32_t)(woke.low - deadline.low) >= 0);
    CHECK(snd_effect_cancel(pending) == OK);
    CHECK(snd_update() == OK && *CONS32_CHANNEL_PAN(0) == 231u);
    CHECK(*CONS32_CHANNEL_VOLUME(0) == 143u);
    CHECK(wait_until(after(origin, rate + 20000u)) && snd_update() == OK);
    CHECK(*CONS32_CHANNEL_RATE(0) == 0x10000u);
    CHECK(wait_until(after(origin, stop + 20000u)) && snd_update() == OK);
    CHECK(!playing(0) && snd_sample_clip_cancel(handle) == CONS32_DEVICE_INVALID);
    return true;
}

static bool shutdown_playing(uint32_t sample)
{
    const SndSampleEvent events[] = {{FIRST_EVENT, SND_SAMPLE_CLIP_PAN, 230},
                                    {FIRST_EVENT + 500000u, SND_SAMPLE_CLIP_STOP, 0}};
    SndSampleClip clip = {segment(sample, sizeof pcm), events, 2, 2};
    SndEdge origin;
    uint32_t handle;
    CHECK(snd_time(&origin) == OK);
    origin = after(origin, START_LEAD);
    CHECK(snd_sample_clip_at(&clip, 0, &origin, &handle) == OK && start(&origin));
    CHECK(playing(0) && snd_shutdown() == OK && !playing(0));
    CHECK(snd_init() == OK && wait_until(after(origin, FIRST_EVENT + 520000u)));
    CHECK(!playing(0) && *CONS32_CHANNEL_PAN(0) == 128u);
    CHECK(snd_next_deadline(&origin) == CONS32_DEVICE_PENDING);
    CHECK(snd_sample_clip_cancel(handle) == CONS32_DEVICE_INVALID);
    CHECK(snd_sample_free(sample) == CONS32_DEVICE_INVALID);
    return true;
}

int main(int argc, char **argv)
{
    uint32_t irq = *CONS32_IRQ_ENABLE;
    bool force_cpu = argc > 1 && strcmp(argv[1], "cpu") == 0;
    if (force_cpu) {
        *CONS32_IRQ_ENABLE = irq & ~(1u << 8);
    }
    bool delegated = !force_cpu && (irq & (1u << 8)) != 0;
    uint32_t sample;
    bool ok = snd_init() == OK && snd_sample_upload(pcm, sizeof pcm, SND_SAMPLE_S8, &sample) == OK &&
              reject_invalid(sample) && cancel_pending() && replay_one_shot(sample, delegated) &&
              steal_after_prefix(sample) &&
              (!delegated || (refuse_list(sample) && recover_after_prefix(sample))) &&
              shutdown_playing(sample) && snd_shutdown() == OK;
    *CONS32_IRQ_ENABLE = irq;
    if (ok) {
        Print("snd-sample-clip lifecycle passed\n");
    }
    return ok ? 85 : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
