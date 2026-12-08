/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#if __CONS32_PROFILE__
#include <cons32.h>
#include <kernel.h>
#endif

bool snd_channel_settings(uint32_t rate, uint32_t volume, uint32_t pan)
{
    return rate <= SND_RATE_MAX && volume <= 255 && pan <= 255;
}

void snd_clear_pins(uint32_t channel)
{
    snd_session.sample_pins[channel][0] = 0;
    snd_session.sample_pins[channel][1] = 0;
}

void snd_pin_sample(uint32_t channel, uint32_t slot)
{
    snd_session.sample_pins[channel][slot / 32u] |= 1u << (slot & 31u);
}

bool snd_sample_pinned(uint32_t slot)
{
    uint32_t mask = 1u << (slot & 31u);

    for (uint32_t channel = 0; channel < SND_CHANNELS; channel++) {
        if ((snd_session.sample_pins[channel][slot / 32u] & mask) != 0) {
            return true;
        }
    }
    return false;
}

void snd_reap_channels(void)
{
    for (uint32_t channel = 0; channel < SND_CHANNELS; channel++) {
        SndLane *lane = &snd_session.channels[channel];

        /* A clip can retrigger a finished one-shot before its final STOP. */
        if (lane->role == SND_LANE_CLIP) {
            continue;
        }
#if SND_SEQ_RESIDENT_TRIAL
        if (lane->role == SND_LANE_FREE ||
            (snd_session.pcm_lane == channel + 1 ? snd_pcm_playing() :
             snd_backend_channel_playing(channel))) {
            continue;
        }
        snd_clear_pins(channel);
        if (lane->role == SND_LANE_EFFECT) {
            snd_lane_retire(snd_session.channels, channel);
        }
#else
        if (lane->role != SND_LANE_FREE && !snd_backend_channel_playing(channel)) {
            snd_clear_pins(channel);
            if (lane->role == SND_LANE_EFFECT) {
                snd_lane_retire(snd_session.channels, channel);
            }
        }
#endif
    }
}

void snd_start_channel(uint32_t channel, const SndSamplePlay *play, const SndChannelSetup *setup)
{
    if (snd_session.channels[channel].role == SND_LANE_CLIP) {
        snd_sample_clip_reassign();
    }
#if SND_SEQ_RESIDENT_TRIAL
    if (snd_session.pcm_lane == channel + 1) {
        snd_pcm_stop();
    }
#endif
    snd_backend_channel_stop(channel);
#if __CONS32_PROFILE__
    *CONS32_SOUND_STATUS = 1u << channel;
#endif
    snd_clear_pins(channel);
    snd_pin_sample(channel, setup->sample_slot);
    snd_backend_channel_segment(channel, play, setup->address);
    snd_backend_channel_tune(channel, play->rate, play->volume, play->pan);
    snd_backend_channel_start(channel, setup->control);
}

static int32_t find_channel(uint32_t handle)
{
    int32_t channel;

    snd_reap_channels();
    channel = snd_lane_find(snd_session.channels, SND_HANDLE_CHANNEL, handle);
    if (channel >= 0 && snd_session.channels[channel].role == SND_LANE_EFFECT) {
        return channel;
    }
    return -1;
}

Cons32DeviceStatus snd_sample_play(const SndSamplePlay *play, uint32_t priority, uint32_t *out)
{
    Cons32DeviceStatus status = snd_owner();
    SndChannelSetup setup;
    int32_t index;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!snd_buffer(out, sizeof(*out), 4)) {
        return CONS32_DEVICE_INVALID;
    }
    status = snd_prepare_channel(play, &setup);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }

    snd_reap_channels();
    index = snd_lane_choose(snd_session.channels, priority);
    if (index < 0) {
        return CONS32_DEVICE_BUSY;
    }
    snd_start_channel((uint32_t)index, play, &setup);
    snd_lane_claim(snd_session.channels, (uint32_t)index, SND_LANE_EFFECT, priority);
    *out = snd_handle(SND_HANDLE_CHANNEL, (uint32_t)index, snd_session.channels[index].generation);
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_sample_stop(uint32_t handle)
{
    Cons32DeviceStatus status = snd_owner();
    int32_t channel;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    channel = find_channel(handle);
    if (channel < 0) {
        return CONS32_DEVICE_INVALID;
    }
#if SND_SEQ_RESIDENT_TRIAL
    if (snd_session.pcm_lane == (uint32_t)channel + 1) {
        snd_pcm_stop();
    } else {
        snd_backend_channel_stop((uint32_t)channel);
    }
#else
    snd_backend_channel_stop((uint32_t)channel);
#endif
    snd_clear_pins((uint32_t)channel);
    snd_lane_retire(snd_session.channels, (uint32_t)channel);
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_sample_position(uint32_t handle, uint32_t *out)
{
    Cons32DeviceStatus status = snd_owner();
    int32_t channel;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!snd_buffer(out, sizeof(*out), 4)) {
        return CONS32_DEVICE_INVALID;
    }
    channel = find_channel(handle);
    if (channel < 0) {
        return CONS32_DEVICE_INVALID;
    }
    *out = snd_backend_channel_position((uint32_t)channel);
    return CONS32_DEVICE_OK;
}

#if __CONS32_PROFILE__
Cons32DeviceStatus snd_sample_wait(uint32_t handle)
{
    Cons32DeviceStatus status = snd_owner();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    /* A channel may already have raised its end IRQ. Reaping first would discard
     * the owner's handle before the wait had a chance to consume that event. */
    int32_t channel = snd_lane_find(snd_session.channels, SND_HANDLE_CHANNEL, handle);
    if (channel < 0 || snd_session.channels[channel].role != SND_LANE_EFFECT) {
        return CONS32_DEVICE_INVALID;
    }
    int32_t event = SoundWait(1u << (uint32_t)channel);
    if (event < 0) {
        return event;
    }
    snd_reap_channels();
    return CONS32_DEVICE_OK;
}
#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
