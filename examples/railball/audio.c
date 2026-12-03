#include "railball.h"

#include <cons32.h>
#include <cons32_snd.h>

enum { IMPACT_LENGTH = 768, EDGES_PER_MS = 16000 };
static uint32_t impact;
static uint32_t master_gain;
static uint8_t pcm[IMPACT_LENGTH];
static bool was_muted;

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
    if (snd_sample_upload(pcm, sizeof(pcm), SND_SAMPLE_S8, &impact) != CONS32_DEVICE_OK) {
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
    snd_voice_freq_hz(sound == GOAL ? 392 : 698, &start);
    snd_voice_freq_hz(sound == GOAL ? 784 : 523, &finish);
    const SndVoiceSpec voice = {start, 1024, SND_VOICE_TRIANGLE, 0x04, 0x92, 152, 128, 0};
    const SndEffectStep steps[] = {
        {0, start, 152, 1}, {70 * EDGES_PER_MS, finish, 128, 1},
        {190 * EDGES_PER_MS, finish, 128, 0}
    };

    snd_effect_synth(&voice, steps, sizeof(steps) / sizeof(steps[0]), 2, &effect);
}

void audio_update(enum MatchSound sound, bool muted)
{
    if (muted != was_muted) {
        uint32_t gain = muted ? 0 : master_gain;
        snd_set_master(gain & 255, gain >> 8 & 255);
        was_muted = muted;
    }
    if (!muted && sound != QUIET) {
        if (sound == GOAL || sound == WHISTLE) {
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
