/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

bool snd_valid_voice(const SndVoiceSpec *spec)
{
    uint32_t wave;

    if (!snd_buffer(spec, sizeof(*spec), 4) || spec->frequency > 0xffffffu ||
        spec->pulse_width > 0xfffu || (spec->control & ~0xfeu) != 0 ||
        spec->attack_decay > 255 || spec->sustain_release > 255 ||
        spec->volume > 255 || spec->pan > 255 || spec->route > 1) {
        return false;
    }
    wave = spec->control & 0xf0u;
    return (wave & (wave - 1u)) == 0;
}

static void reap_voices(void)
{
    for (uint32_t index = 0; index < SND_CHANNELS; index++) {
        SndLane *lane = &snd_session.voices[index];
        uint32_t handle = snd_handle(SND_HANDLE_VOICE, index, lane->generation);

        if (lane->role == SND_LANE_EFFECT && snd_session.voice_holds[index] != handle &&
            !snd_backend_voice_active(index)) {
            snd_lane_retire(snd_session.voices, index);
        }
    }
}

static int32_t find_voice(uint32_t handle)
{
    reap_voices();
    return snd_lane_find(snd_session.voices, SND_HANDLE_VOICE, handle);
}

static void take_voice(uint32_t index, uint32_t role, uint32_t priority, uint32_t *out)
{
    snd_backend_voice_stop(index);
    snd_lane_claim(snd_session.voices, index, role, priority);
    *out = snd_handle(SND_HANDLE_VOICE, index, snd_session.voices[index].generation);
}

Cons32DeviceStatus snd_voice_reserve(uint32_t index, uint32_t *out)
{
    Cons32DeviceStatus status = snd_owner();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (index >= SND_CHANNELS || !snd_buffer(out, sizeof(*out), 4)) {
        return CONS32_DEVICE_INVALID;
    }
    reap_voices();
    if (snd_session.voices[index].role != SND_LANE_FREE ||
        snd_session.voices[index].generation == SND_GEN_MAX) {
        return CONS32_DEVICE_BUSY;
    }
    take_voice(index, SND_LANE_RESERVED, 0, out);
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_voice_start(const SndVoiceSpec *spec, uint32_t priority, uint32_t *out)
{
    Cons32DeviceStatus status = snd_owner();
    int32_t index;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!snd_valid_voice(spec) || !snd_buffer(out, sizeof(*out), 4)) {
        return CONS32_DEVICE_INVALID;
    }
    reap_voices();
    index = snd_lane_choose(snd_session.voices, priority);
    if (index < 0) {
        return CONS32_DEVICE_BUSY;
    }
    snd_clip_voice_reassign((uint32_t)index);
    snd_effect_voice_reassign((uint32_t)index);
    snd_backend_voice_stop((uint32_t)index);
    snd_backend_voice_configure((uint32_t)index, spec);
    snd_backend_voice_gate((uint32_t)index, 1);
    snd_lane_claim(snd_session.voices, (uint32_t)index, SND_LANE_EFFECT, priority);
    *out = snd_handle(SND_HANDLE_VOICE, (uint32_t)index, snd_session.voices[index].generation);
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_voice_configure(uint32_t handle, const SndVoiceSpec *spec)
{
    Cons32DeviceStatus status = snd_owner();
    int32_t index;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!snd_valid_voice(spec)) {
        return CONS32_DEVICE_INVALID;
    }
    index = find_voice(handle);
    if (index < 0) {
        return CONS32_DEVICE_INVALID;
    }
    snd_backend_voice_configure((uint32_t)index, spec);
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_voice_gate(uint32_t handle, uint32_t enabled)
{
    Cons32DeviceStatus status = snd_owner();
    int32_t index;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (enabled > 1) {
        return CONS32_DEVICE_INVALID;
    }
    index = find_voice(handle);
    if (index < 0) {
        return CONS32_DEVICE_INVALID;
    }
    snd_backend_voice_gate((uint32_t)index, enabled);
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_voice_stop(uint32_t handle)
{
    Cons32DeviceStatus status = snd_owner();
    int32_t index;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    index = find_voice(handle);
    if (index < 0) {
        return CONS32_DEVICE_INVALID;
    }
    snd_backend_voice_stop((uint32_t)index);
    snd_lane_retire(snd_session.voices, (uint32_t)index);
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_voice_inspect(uint32_t handle, SndVoiceState *out)
{
    Cons32DeviceStatus status = snd_owner();
    int32_t index;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!snd_buffer(out, sizeof(*out), 4)) {
        return CONS32_DEVICE_INVALID;
    }
    index = find_voice(handle);
    if (index < 0) {
        return CONS32_DEVICE_INVALID;
    }
    snd_backend_voice_inspect((uint32_t)index, out);
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
