/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fixture.h"

#include <string.h>

static bool position_is(const SndModPosition *expected)
{
    SndModPosition actual;

    return snd_mod_position(&actual) == OK && memcmp(&actual, expected, sizeof(actual)) == 0;
}

static bool stage_first_chunk(void)
{
    char path[] = LARGE;
    uint32_t omitted = 0x12345678u;

    CHECK(snd_mod_load_begin(path) == OK);
    path[7] = 'X';
    CHECK(snd_mod_load_begin(path) == BUSY && snd_mod_play() == BUSY && snd_mod_unload() == BUSY);
    for (uint32_t step = 0; step < 4; step++) {
        CHECK(snd_mod_load_step(&omitted) == PENDING && omitted == 0x12345678u);
    }
    return true;
}

static bool check_malformed(void)
{
    uint32_t omitted = 0x42424242u;
    uint32_t port = *CONS32_SOUND_SRAM_ADDR;

    CHECK(snd_mod_load_begin("/README.TXT") == OK);
    CHECK(snd_mod_load_step(&omitted) == SND_MOD_CORRUPT);
    CHECK(omitted == 0x42424242u && port == *CONS32_SOUND_SRAM_ADDR);
    return true;
}

static bool check_rollback(const SndModPosition *old)
{
    KFileStat before;
    KFileStat after;
    uint32_t omitted = 0x12345678u;
    uint32_t port = *CONS32_SOUND_SRAM_ADDR;
    uint32_t staged;

    CHECK(FileStat(LARGE, &before) == 0 && stage_first_chunk() && position_is(old));
    staged = *CONS32_SOUND_SRAM_ADDR;
    CHECK(staged != port && snd_mod_load_cancel() == OK && position_is(old));
    CHECK(stage_first_chunk() && *CONS32_SOUND_SRAM_ADDR == staged);
    CHECK(FileRename(LARGE, "/MUSIC/OLD.MOD") == 0 && FileRename("/MUSIC/NEW.MOD", LARGE) == 0 &&
          FileStat(LARGE, &after) == 0);
    CHECK(before.size == after.size && before.stamp != after.stamp);
    CHECK(snd_mod_load_step(&omitted) == SND_MOD_SOURCE_CHANGED);
    CHECK(omitted == 0x12345678u && *CONS32_SOUND_SRAM_ADDR == staged && position_is(old));
    return true;
}

static bool check_omission(void)
{
    uint32_t guard;
    uint32_t omitted = 0;
    uint32_t port = *CONS32_SOUND_SRAM_ADDR;

    CHECK(snd_sample_begin(SND_SAMPLE_BYTES - 65536u, SND_SAMPLE_S8, &guard) == OK);
    CHECK(snd_mod_load_begin(LARGE) == OK);
    for (uint32_t step = 0; step < 16; step++) {
        Cons32DeviceStatus status = snd_mod_load_step(&omitted);

        if (status == OK) {
            CHECK(omitted == 1 && *CONS32_SOUND_SRAM_ADDR == port);
            CHECK(snd_mod_unload() == OK && snd_sample_free(guard) == OK);
            return true;
        }
        CHECK(status == PENDING && omitted == 0);
    }
    return false;
}

static bool check_eight_channels(SndSamplePlay *play)
{
    const SndVoiceSpec voice = {100000, 0, SND_VOICE_SAW, 0, 255, 100, 255, 0};
    const SndEffectStep steps[] = {{0, 100000, 100, 1}, {1600000, 100000, 100, 0}};
    SndModPosition current;
    uint32_t effect;
    uint32_t synth;
    uint32_t channel;

    CHECK(load_score(LARGE) && snd_mod_position(&current) == OK && current.channels == 8);
    CHECK(snd_mod_play() == OK && snd_sample_play(play, 0, &channel) == BUSY);
    CHECK(snd_effect_sample(play, 0, 0, &effect) == OK);
    CHECK(snd_effect_synth(&voice, steps, 2, 0, &synth) == OK && snd_update() == BUSY);
    CHECK(snd_effect_cancel(effect) == CONS32_DEVICE_INVALID && *CONS32_CHANNEL_CONTROL(7) == 1);
    CHECK(*CONS32_VOICE_CONTROL(0) == (SND_VOICE_SAW | 1));
    CHECK(snd_mod_stop() == OK && *CONS32_VOICE_CONTROL(0) == (SND_VOICE_SAW | 1));
    CHECK(snd_effect_cancel(synth) == OK && snd_mod_unload() == OK);
    CHECK(snd_mod_position(&current) == CONS32_DEVICE_INVALID);
    return true;
}

bool check_load(void)
{
    uint8_t pcm[8] = {96, 96, 96, 96, 160, 160, 160, 160};
    SndSamplePlay play = {0, 0, 8, 0, 8, 65536, 120, 255, 0};
    SndModPosition old;
    uint32_t channel;

    CHECK(snd_sample_upload(pcm, sizeof(pcm), SND_SAMPLE_S8, &play.sample) == OK);
    CHECK(load_score(SCORE) && snd_mod_position(&old) == OK && old.channels == 4);
    CHECK(check_malformed() && position_is(&old));
    CHECK(check_rollback(&old));

    CHECK(snd_mod_play() == OK && snd_update() == OK && *CONS32_CHANNEL_CONTROL(0) == 1);
    CHECK(snd_sample_play(&play, 0, &channel) == OK && (channel & 63u) == 4);
    CHECK(snd_mod_stop() == OK && *CONS32_CHANNEL_CONTROL(4) == 1);
    CHECK(snd_sample_stop(channel) == OK);

    CHECK(check_omission() && check_eight_channels(&play));
    CHECK(snd_sample_free(play.sample) == OK);
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
