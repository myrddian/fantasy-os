/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "effect_queue.h"
#include "seq_backend.h"

Cons32DeviceStatus snd_effect_stop_playback(SndEffect *effect)
{
    if (effect->kind == EFFECT_SAMPLE) {
        return snd_sample_stop(effect->lane);
    }
    snd_seq_close(effect->seq_job);
    effect->seq_job = 0;
    return snd_voice_stop(effect->lane);
}

static Cons32DeviceStatus synth_step(SndEffect *effect, uint32_t priority)
{
    const SndEffectStep *step = &effect->steps[effect->cursor];
    int32_t index;

    if (effect->cursor == 0) {
        Cons32DeviceStatus status;

        effect->voice.frequency = step->frequency;
        effect->voice.volume = step->volume;
        status = snd_voice_start(&effect->voice, priority, &effect->lane);
        if (status == CONS32_DEVICE_OK) {
            uint32_t voice = effect->lane & 63u;

            snd_session.voice_holds[voice] = effect->lane;
            snd_timed_voice_next(effect, voice);
        }
        return status;
    }

    index = snd_lane_find(snd_session.voices, SND_HANDLE_VOICE, effect->lane);
    if (index < 0) {
        return CONS32_DEVICE_INVALID;
    }
    if (!snd_timed_voice_complete(effect)) {
        snd_backend_voice_modulate(index, step);
    }
    snd_timed_voice_next(effect, (uint32_t)index);
    if (effect->cursor + 1 == effect->count) {
        snd_session.voice_holds[index] = 0;
    }
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_effect_service(uint32_t index)
{
    SndEffect *effect = &snd_effects[index];
    uint32_t priority = snd_effect_slots[index].priority;
    Cons32DeviceStatus status;

    if (effect->kind == EFFECT_SAMPLE) {
#if SND_SEQ_RESIDENT_TRIAL
        status = snd_pcm_start(effect, priority) ? CONS32_DEVICE_OK :
                 snd_sample_play(&effect->sample, priority, &effect->lane);
#else
        status = snd_sample_play(&effect->sample, priority, &effect->lane);
#endif
        if (status == CONS32_DEVICE_OK) {
            snd_session.pending_sample_refs[effect->sample.sample & 63u]--;
        }
    } else {
        status = synth_step(effect, priority);
        if (status == CONS32_DEVICE_INVALID && effect->cursor != 0) {
            /* A higher-priority effect already reused the lane. */
            snd_effect_retire(index);
            return CONS32_DEVICE_OK;
        }
    }
    if (status != CONS32_DEVICE_OK) {
        if (effect->lane != 0) {
            snd_effect_stop_playback(effect);
        }
        snd_effect_retire(index);
    } else {
        effect->cursor++;
    }
    return status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
