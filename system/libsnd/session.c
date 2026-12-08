/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "mod_sequence.h"

#include <kernel.h>

SndSession snd_session;

Cons32DeviceStatus snd_owner(void)
{
    if (snd_session.owner == 0) {
        return CONS32_DEVICE_INVALID;
    }
    return snd_session.owner == TaskId() ? CONS32_DEVICE_OK : CONS32_DEVICE_BUSY;
}

Cons32DeviceStatus snd_init(void)
{
    int32_t argc;
    int32_t result;

    if (snd_session.owner != 0) {
        return snd_owner();
    }
    /*
     * The loader supplies argv only to the entry task. It unmaps that program and retires its
     * threads on exit, so the static session cannot outlive a reused entry-task slot.
     */
    TaskArgv(&argc);
    if (argc == 0) {
        return CONS32_DEVICE_INVALID;
    }
    result = SoundAcquire();
    if (result != 0) {
        return result;
    }

    snd_backend_quiet();
    snd_session.owner = TaskId();
    snd_clock_reset();
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_shutdown(void)
{
    Cons32DeviceStatus status = snd_owner();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }

    snd_mod_reset_load();
    snd_effect_reset();
    snd_clip_reset();
    snd_sample_clip_reset();
#if SND_SEQ_RESIDENT_TRIAL
    snd_pcm_stop();
#endif
#if SND_SEQ_MOD
    snd_mod_seq_reset();
#endif
    snd_backend_quiet();
    snd_mod_clear();
    for (uint32_t index = 0; index < SND_SAMPLE_SLOTS; index++) {
        snd_session.samples[index].state = SND_SLOT_FREE;
    }
    for (uint32_t index = 0; index < SND_CHANNELS; index++) {
        snd_lane_retire(snd_session.channels, index);
        snd_lane_retire(snd_session.voices, index);
        snd_clear_pins(index);
    }
    snd_session.music_count = 0;
    snd_session.owner = 0;
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_set_master(uint32_t left, uint32_t right)
{
    Cons32DeviceStatus status = snd_owner();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (left > 255 || right > 255) {
        return CONS32_DEVICE_INVALID;
    }
    snd_backend_master(left, right);
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_set_filter(uint32_t cutoff, uint32_t resonance, uint32_t mode)
{
    Cons32DeviceStatus status = snd_owner();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (cutoff > 2047 || resonance > 15 || mode > 7) {
        return CONS32_DEVICE_INVALID;
    }
    snd_backend_filter(cutoff, resonance, mode);
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
