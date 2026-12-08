/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "railball.h"
#include "arena-sound.h"

#include <cons32.h>
#include <cons32_snd.h>

enum { IMPACT_LENGTH = 768, EDGES_PER_MS = 16000 };
static uint32_t impact;
static uint32_t master_gain;
static uint8_t pcm[IMPACT_LENGTH];
static bool was_muted;
static int crowd_cooldown;

bool audio_open(void)
{
    if (snd_init() != CONS32_DEVICE_OK) {
        return false;
    }
    master_gain = *CONS32_SOUND_MASTER_VOLUME;
    uint32_t noise = 0xb74248f1u;
    for (int i = 0; i < IMPACT_LENGTH; i++) {
        noise = noise * 1664525u + 1013904223u;
        int value = (int)(noise >> 24) - 128;
        pcm[i] = (uint8_t)(value * (IMPACT_LENGTH - i) / IMPACT_LENGTH);
    }
    if (snd_sample_upload(pcm, sizeof(pcm), SND_SAMPLE_S8, &impact) != CONS32_DEVICE_OK ||
        !arena_sound_load()) {
        snd_shutdown();
        return false;
    }
    return true;
}

static void play_impact(enum MatchSound sound)
{
    uint32_t channel;
    uint32_t rate = sound == RAIL_HIT ? 0x18000u : sound == THROW ? 0x10000u : 0x8000u;
    if (sound == BODY_CHECK) {
        rate = 0x4800u;
    } else if (sound == BOARD_HIT) {
        rate = 0x3400u;
    }
    SndSamplePlay play = {impact, 0, IMPACT_LENGTH, 0, 0, rate, 108, 128, 0};

    snd_sample_play(&play, 1, &channel);
}

static void play_horn(enum MatchSound sound)
{
    uint32_t start, finish, effect;
    snd_voice_freq_hz(sound == BUZZER ? 155 : sound == GOAL ? 392 : 698, &start);
    snd_voice_freq_hz(sound == BUZZER ? 123 : sound == GOAL ? 784 : 523, &finish);
    uint32_t wave = sound == BUZZER ? SND_VOICE_PULSE : SND_VOICE_TRIANGLE;
    const SndVoiceSpec voice = {start, 1024, wave, 0x04, 0x92, 152, 128, 0};
    const SndEffectStep steps[] = {
        {0, start, 152, 1}, {70 * EDGES_PER_MS, finish, 128, 1},
        {(sound == BUZZER ? 640u : 190u) * EDGES_PER_MS, finish, 128, 0}
    };

    snd_effect_synth(&voice, steps, sizeof(steps) / sizeof(steps[0]), 2, &effect);
}

static void reactions(const Match *match)
{
    if (match->grunt >= 0) {
        const Runner *runner = &match->runners[match->grunt];
        uint32_t pan = 48 + runner->x * 160 / ARENA_W;
        uint32_t rate = 0x3800 + (match->grunt * 3 + match->tick % 5) * 160;
        arena_clip(runner->stagger ? OOF : EFFORT, runner->stagger ? 195 : 134, pan, rate);
    }
    bool big_hit = match->grunt >= 0 && match->runners[match->grunt].knocked_down;
    if (match->sound == GOAL || (big_hit && crowd_cooldown == 0)) {
        bool goal = match->sound == GOAL;
        arena_clip(CHEER, goal ? 215 : 108, goal ? 120 : 148, goal ? 0x4000 : 0x4900);
        crowd_cooldown = 110;
    }
    if (match->sound == GOAL) {
        arena_clip(PA_GOAL, 235, 128, 0x4000);
    } else if (match->sound == WHISTLE && match->mode == PLAYING) {
        arena_clip(PA_GO, 224, 128, 0x4000);
    } else if (match->count_call > 0) {
        arena_clip(ONE + match->count_call - 1, 224, 128, 0x4000);
    }
}

void audio_update(const Match *match, bool muted)
{
    enum MatchSound sound = match->sound;
    if (crowd_cooldown > 0) {
        crowd_cooldown--;
    }
    arena_music_gain(match->faceoff || match->ticks_left <= 180 ? 52 :
                     match->restart || match->mode == FINAL ? 64 : 95);
    if (muted != was_muted) {
        uint32_t gain = muted ? 0 : master_gain;
        snd_set_master(gain & 255, gain >> 8 & 255);
        was_muted = muted;
    }
    if (!muted) {
        reactions(match);
    }
    if (!muted && sound != QUIET) {
        if (sound == GOAL || sound == WHISTLE || sound == BUZZER) {
            play_horn(sound);
        } else {
            play_impact(sound);
        }
    }
    snd_update();
}

void audio_close(void)
{
    if (was_muted) {
        snd_set_master(master_gain & 255, master_gain >> 8 & 255);
    }
    snd_shutdown();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
