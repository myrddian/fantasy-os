/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "effect_queue.h"
#include "seq_backend.h"

#include <stddef.h>
#include <string.h>

SndLane snd_effect_slots[EFFECT_SLOTS];
SndEffect snd_effects[EFFECT_SLOTS];

void snd_effect_retire(uint32_t index)
{
    SndEffect *effect = &snd_effects[index];

#if SND_SEQ_RESIDENT_TRIAL
    if (effect->kind == EFFECT_SAMPLE) {
        snd_pcm_cancel_pending(effect);
    } else {
        snd_seq_close(effect->seq_job);
    }
#else
    snd_seq_close(effect->seq_job);
#endif
    effect->seq_job = 0;
    if (effect->kind == EFFECT_SAMPLE && effect->cursor == 0) {
        snd_session.pending_sample_refs[effect->sample.sample & 63u]--;
    }
    if (effect->kind == EFFECT_SYNTH && effect->lane != 0 &&
        snd_session.voice_holds[effect->lane & 63u] == effect->lane) {
        snd_session.voice_holds[effect->lane & 63u] = 0;
    }
    snd_lane_retire(snd_effect_slots, index);
}

void snd_effect_voice_reassign(uint32_t voice)
{
    uint32_t handle = snd_session.voice_holds[voice];

    if (handle != 0) {
        for (uint32_t index = 0; index < EFFECT_SLOTS; index++) {
            if (snd_effect_slots[index].role != SND_LANE_FREE &&
                snd_effects[index].kind == EFFECT_SYNTH && snd_effects[index].lane == handle) {
                snd_effect_retire(index);
                return;
            }
        }
    }
}

static bool effect_live(const SndEffect *effect)
{
    if (effect->lane == 0) {
        return false;
    }
    if (effect->kind == EFFECT_SAMPLE) {
        uint32_t position;

        return snd_sample_position(effect->lane, &position) == CONS32_DEVICE_OK;
    }
    {
        SndVoiceState voice;

        return snd_voice_inspect(effect->lane, &voice) == CONS32_DEVICE_OK;
    }
}

static void effect_reap(void)
{
    for (uint32_t index = 0; index < EFFECT_SLOTS; index++) {
        SndEffect *effect = &snd_effects[index];

        if (snd_effect_slots[index].role != SND_LANE_FREE && effect->cursor != 0 &&
            !effect_live(effect)) {
            snd_effect_retire(index);
        }
    }
}

static int32_t allocate_effect(uint32_t priority, uint32_t kind, const SndEdge *origin,
                               uint32_t *out)
{
    effect_reap();
    for (uint32_t index = 0; index < EFFECT_SLOTS; index++) {
        if (snd_effect_slots[index].role == SND_LANE_FREE &&
            snd_effect_slots[index].generation < SND_GEN_MAX) {
            SndEffect *effect = &snd_effects[index];

            snd_lane_claim(snd_effect_slots, index, SND_LANE_EFFECT, priority);
            effect->cursor = 0;
            effect->lane = 0;
            effect->seq_job = 0;
            effect->kind = kind;
            if (origin == NULL) {
                snd_clock_sample(&effect->origin);
            } else {
                effect->origin = *origin;
            }
            *out = snd_handle(SND_HANDLE_EFFECT, index, snd_effect_slots[index].generation);
            return (int32_t)index;
        }
    }
    return -1;
}

static Cons32DeviceStatus schedule_sample(const SndSamplePlay *play, uint32_t priority,
                                          uint32_t delay, bool absolute, const SndEdge *deadline,
                                          uint32_t *out)
{
    Cons32DeviceStatus status = snd_owner();
    SndChannelSetup setup;
    uint32_t handle;
    int32_t index;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!snd_buffer(out, sizeof(*out), 4) ||
        (absolute && !snd_buffer(deadline, sizeof(*deadline), 4))) {
        return CONS32_DEVICE_INVALID;
    }
    status = snd_prepare_channel(play, &setup);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    index = allocate_effect(priority, EFFECT_SAMPLE, deadline, &handle);
    if (index < 0) {
        return CONS32_DEVICE_BUSY;
    }
    snd_effects[index].sample = *play;
    snd_effects[index].offset = delay;
    snd_effects[index].count = 1;
    snd_session.pending_sample_refs[setup.sample_slot]++;
#if SND_SEQ_RESIDENT_TRIAL
    if (absolute || delay != 0) {
        snd_pcm_prepare(&snd_effects[index], &setup);
    }
#endif
    *out = handle;
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_effect_sample(const SndSamplePlay *play, uint32_t priority, uint32_t delay,
                                     uint32_t *out)
{
    return schedule_sample(play, priority, delay, false, NULL, out);
}

Cons32DeviceStatus snd_effect_sample_at(const SndSamplePlay *play, uint32_t priority,
                                        const SndEdge *deadline, uint32_t *out)
{
    return schedule_sample(play, priority, 0, true, deadline, out);
}

static bool valid_steps(const SndEffectStep *steps, uint32_t count)
{
    uint32_t offset = 0;

    if (count < 2 || count > SND_EFFECT_MAX_STEPS ||
        !snd_buffer(steps, count * sizeof(*steps), 4) || steps[0].gate != 1 ||
        steps[count - 1].gate != 0) {
        return false;
    }
    for (uint32_t index = 0; index < count; index++) {
        const SndEffectStep *step = &steps[index];

        if (step->offset < offset || step->frequency > 0xffffffu || step->volume > 255 ||
            step->gate > 1) {
            return false;
        }
        offset = step->offset;
    }
    return true;
}

static Cons32DeviceStatus schedule_synth(const SndVoiceSpec *voice, const SndEffectStep *steps,
                                         uint32_t count, uint32_t priority, bool absolute,
                                         const SndEdge *origin, uint32_t *out)
{
    Cons32DeviceStatus status = snd_owner();
    uint32_t handle;
    int32_t index;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!snd_buffer(out, sizeof(*out), 4) || !snd_valid_voice(voice) ||
        !valid_steps(steps, count) || (absolute && !snd_buffer(origin, sizeof(*origin), 4))) {
        return CONS32_DEVICE_INVALID;
    }
    if (absolute && origin->high == UINT32_MAX &&
        steps[count - 1].offset > UINT32_MAX - origin->low) {
        return CONS32_DEVICE_INVALID;
    }
    index = allocate_effect(priority, EFFECT_SYNTH, origin, &handle);
    if (index < 0) {
        return CONS32_DEVICE_BUSY;
    }
    snd_effects[index].voice = *voice;
    snd_effects[index].count = count;
    memcpy(snd_effects[index].steps, steps, count * sizeof(*steps));
    *out = handle;
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_effect_synth(const SndVoiceSpec *voice, const SndEffectStep *steps,
                                    uint32_t count, uint32_t priority, uint32_t *out)
{
    return schedule_synth(voice, steps, count, priority, false, NULL, out);
}

Cons32DeviceStatus snd_effect_synth_at(const SndVoiceSpec *voice, const SndEffectStep *steps,
                                       uint32_t count, uint32_t priority, const SndEdge *origin,
                                       uint32_t *out)
{
    return schedule_synth(voice, steps, count, priority, true, origin, out);
}

Cons32DeviceStatus snd_effect_cancel(uint32_t handle)
{
    Cons32DeviceStatus status = snd_owner();
    int32_t index;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    index = snd_lane_find(snd_effect_slots, SND_HANDLE_EFFECT, handle);
    if (index < 0) {
        return CONS32_DEVICE_INVALID;
    }
    if (snd_effects[index].cursor != 0) {
        status = snd_effect_stop_playback(&snd_effects[index]);
    }
    snd_effect_retire((uint32_t)index);
    return status;
}

int32_t snd_effect_due(SndEdge *out)
{
    int32_t best = -1;

    for (uint32_t index = 0; index < EFFECT_SLOTS; index++) {
        const SndEffect *effect = &snd_effects[index];
        SndEdge candidate;
        int32_t order;

        if (snd_effect_slots[index].role == SND_LANE_FREE || effect->cursor >= effect->count) {
            continue;
        }
        candidate = effect->origin;
        snd_edge_add_word(&candidate, effect->kind == EFFECT_SAMPLE
                                          ? effect->offset
                                          : effect->steps[effect->cursor].offset);
        order = best < 0 ? -1 : snd_edge_compare(&candidate, out);
        if (order < 0 || (order == 0 && snd_effect_slots[index].age < snd_effect_slots[best].age)) {
            best = (int32_t)index;
            *out = candidate;
        }
    }
    return best;
}

void snd_effect_reset(void)
{
    for (uint32_t index = 0; index < EFFECT_SLOTS; index++) {
        if (snd_effect_slots[index].role != SND_LANE_FREE) {
            snd_effect_retire(index);
        }
        snd_session.voice_holds[index] = 0;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
