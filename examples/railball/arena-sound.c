/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "arena-sound.h"

#include <cons32_snd.h>
#include <kernel.h>
#include <stdlib.h>
#include <string.h>

#define BANK_PATH "/MUSIC/RAIL.SND"
enum { PCM_RATE = 0x4000 };
enum MixerLane { MUSIC_LANE, PLAYER_LANE, CROWD_LANE, PA_LANE };
static uint32_t bank, offsets[ARENA_CLIPS + 1], last_gain;

static bool upload_bank(void)
{
    int32_t size = FileSize(BANK_PATH);
    if (size <= (int32_t)sizeof(offsets) || (uint32_t)size > SND_SAMPLE_BYTES) {
        return false;
    }
    uint8_t *data = malloc(size);
    if (data == NULL) {
        return false;
    }
    bool ok = FileRead(BANK_PATH, data, size) == size;
    if (ok) {
        memcpy(offsets, data, sizeof(offsets));
        ok = offsets[0] == 0 && offsets[ARENA_CLIPS] == (uint32_t)size - sizeof(offsets);
        for (int i = 0; i < ARENA_CLIPS; i++) {
            ok = ok && offsets[i] < offsets[i + 1];
        }
    }
    if (ok) {
        ok = snd_sample_upload(data + sizeof(offsets), offsets[ARENA_CLIPS], SND_SAMPLE_S8,
                               &bank) == CONS32_DEVICE_OK;
    }
    free(data);
    return ok;
}

bool arena_sound_load(void)
{
    if (!upload_bank() || snd_music_reserve(4) != CONS32_DEVICE_OK) {
        return false;
    }
    uint32_t length = offsets[SCORE + 1];
    last_gain = 95;
    SndSamplePlay loop = {bank, 0, length, 0, length, PCM_RATE, last_gain, 128, 0};
    return snd_music_start(MUSIC_LANE, &loop) == CONS32_DEVICE_OK;
}

void arena_music_gain(uint32_t volume)
{
    if (volume != last_gain && snd_music_tune(MUSIC_LANE, PCM_RATE, volume, 128) == CONS32_DEVICE_OK) {
        last_gain = volume;
    }
}

void arena_clip(enum ArenaClip clip, uint32_t volume, uint32_t pan, uint32_t rate)
{
    enum MixerLane lane = clip >= ONE ? PA_LANE : clip == CHEER ? CROWD_LANE : PLAYER_LANE;
    SndSamplePlay play = {bank, offsets[clip], offsets[clip + 1] - offsets[clip], 0, 0,
                          rate, volume, pan, 0};
    snd_music_start(lane, &play);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
