/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ui.h"

#include <cons32_snd.h>
#include <kernel.h>
#include "music-score.h"

static struct {
    uint32_t sample, channel, whistle, cue_due;
    bool active, muted, cued;
} sound;

static bool play_score(void)
{
    SndSamplePlay score = {0};
    score.sample = sound.sample;
    score.length = sizeof(soccer_score);
    score.loop_length = score.length;
    score.volume = 191;
    score.pan = 128;
    return snd_sample_rate_hz(SOCCER_SCORE_RATE, &score.rate) == CONS32_DEVICE_OK &&
           snd_sample_play(&score, 0, &sound.channel) == CONS32_DEVICE_OK;
}

void soccer_music_open(void)
{
    if (snd_init() != CONS32_DEVICE_OK) {
        return;
    }
    sound.active = snd_sample_upload(soccer_score, sizeof(soccer_score),
                                     SND_SAMPLE_S8, &sound.sample) == CONS32_DEVICE_OK &&
                   snd_voice_reserve(0, &sound.whistle) == CONS32_DEVICE_OK &&
                   snd_set_master(227, 227) == CONS32_DEVICE_OK && play_score();
    if (!sound.active) {
        snd_shutdown();
    }
}

void soccer_music_close(void)
{
    if (sound.active) {
        snd_shutdown();
    }
    sound.active = false;
    sound.muted = false;
    sound.cued = false;
}

void soccer_music_toggle(void)
{
    if (!sound.active) {
        return;
    }
    if (sound.muted) {
        sound.muted = !play_score();
    } else {
        snd_sample_stop(sound.channel);
        snd_voice_gate(sound.whistle, 0);
        sound.muted = true;
        sound.cued = false;
    }
}

void soccer_music_event(SoccerEvent event)
{
    if (!sound.active || sound.muted || event == SOCCER_PLAY) {
        return;
    }
    static const uint32_t tones[] = {0, 91, 72, 84, 79};
    SndVoiceSpec cue = {0};
    if (snd_voice_freq_note(tones[event], &cue.frequency) != CONS32_DEVICE_OK) {
        return;
    }
    cue.pulse_width = 1280;
    cue.control = SND_VOICE_PULSE;
    cue.attack_decay = 0x14;
    cue.sustain_release = 0x63;
    cue.volume = 138;
    cue.pan = 128;
    snd_voice_gate(sound.whistle, 0);
    if (snd_voice_configure(sound.whistle, &cue) == CONS32_DEVICE_OK &&
        snd_voice_gate(sound.whistle, 1) == CONS32_DEVICE_OK) {
        sound.cue_due = TimeMs() + (event == SOCCER_GOAL ? 240u : 86u);
        sound.cued = true;
    }
}

void soccer_music_service(void)
{
    if (sound.cued && (int32_t)(TimeMs() - sound.cue_due) >= 0) {
        snd_voice_gate(sound.whistle, 0);
        sound.cued = false;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
