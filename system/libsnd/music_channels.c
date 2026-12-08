/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "mod_sequence.h"

static Cons32DeviceStatus music_channel(uint32_t channel)
{
    Cons32DeviceStatus status = snd_owner();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    return channel < snd_session.music_count ? CONS32_DEVICE_OK : CONS32_DEVICE_INVALID;
}

Cons32DeviceStatus snd_music_reserve(uint32_t count)
{
    Cons32DeviceStatus status = snd_owner();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (count != 4 && count != 8) {
        return CONS32_DEVICE_INVALID;
    }
    if (snd_session.music_count != 0) {
        return snd_session.music_count == count ? CONS32_DEVICE_OK : CONS32_DEVICE_BUSY;
    }
    snd_reap_channels();
    for (uint32_t index = 0; index < count; index++) {
        if (snd_session.channels[index].role != SND_LANE_FREE ||
            snd_session.channels[index].generation == SND_GEN_MAX) {
            return CONS32_DEVICE_BUSY;
        }
    }
    for (uint32_t index = 0; index < count; index++) {
        snd_lane_claim(snd_session.channels, index, SND_LANE_RESERVED, 0);
    }
    snd_session.music_count = count;
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_music_release(void)
{
    Cons32DeviceStatus status = snd_owner();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
#if SND_SEQ_MOD
    snd_mod_quiesce();
#endif
    for (uint32_t index = 0; index < snd_session.music_count; index++) {
        snd_backend_channel_stop(index);
        snd_clear_pins(index);
        snd_lane_retire(snd_session.channels, index);
    }
    snd_session.music_count = 0;
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_music_start(uint32_t channel, const SndSamplePlay *play)
{
    Cons32DeviceStatus status = music_channel(channel);
    SndChannelSetup setup;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    status = snd_prepare_channel(play, &setup);
    if (status == CONS32_DEVICE_OK) {
        snd_start_channel(channel, play, &setup);
    }
    return status;
}

Cons32DeviceStatus snd_music_stage(uint32_t channel, const SndSamplePlay *play)
{
    Cons32DeviceStatus status = music_channel(channel);
    SndChannelSetup setup;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    status = snd_prepare_channel(play, &setup);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (snd_backend_channel_playing(channel) &&
        !snd_backend_channel_format(channel, setup.control)) {
        return CONS32_DEVICE_CONFLICT;
    }
    snd_pin_sample(channel, setup.sample_slot);
    snd_backend_channel_stage(channel, play, setup.address);
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_music_stage_empty(uint32_t channel)
{
    Cons32DeviceStatus status = music_channel(channel);
    SndSamplePlay silent = {0};

    if (status == CONS32_DEVICE_OK) {
        snd_backend_channel_stage(channel, &silent, 0);
    }
    return status;
}

Cons32DeviceStatus snd_music_tune(uint32_t channel, uint32_t rate, uint32_t volume, uint32_t pan)
{
    Cons32DeviceStatus status = music_channel(channel);

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!snd_channel_settings(rate, volume, pan)) {
        return CONS32_DEVICE_INVALID;
    }
    snd_backend_channel_tune(channel, rate, volume, pan);
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_music_stop(uint32_t channel)
{
    Cons32DeviceStatus status = music_channel(channel);

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    snd_backend_channel_stop(channel);
    snd_clear_pins(channel);
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
