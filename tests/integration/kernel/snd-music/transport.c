/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fixture.h"

#include <string.h>

static bool edge_is(const SndEdge *base, uint32_t delta)
{
    SndEdge actual;
    uint32_t low = base->low + delta;
    uint32_t high = base->high + (low < base->low);

    return snd_next_deadline(&actual) == OK && actual.low == low && actual.high == high;
}

static bool check_backlog(SndEdge *origin)
{
    SndVoiceSpec voice = {0, 0, SND_VOICE_SAW, 0, 0xff, 0, 10, 0};
    SndEffectStep steps[16];
    uint32_t canceled = 999;
    const SndEdge last_edge = {0xffffffffu, 0xffffffffu};
    uint32_t first;
    uint32_t second;

    for (uint32_t index = 0; index < 16; index++) {
        steps[index].offset = 0;
        steps[index].frequency = 100000 + index;
        steps[index].volume = 105;
        steps[index].gate = index != 15;
    }
    steps[15].offset = 1;
    CHECK(snd_effect_synth_at(&voice, steps, 16, 0, &last_edge, &canceled) ==
              CONS32_DEVICE_INVALID &&
          canceled == 999);
    steps[15].offset = 0;
    TaskSleep(10);
    CHECK(snd_mod_play() == OK && snd_next_deadline(origin) == OK);
    CHECK(snd_effect_synth_at(&voice, steps, 16, 0, origin, &canceled) == OK);
    CHECK(snd_effect_synth_at(&voice, steps, 16, 0, origin, &first) == OK &&
          snd_effect_cancel(canceled) == OK);
    voice.pan = 220;
    CHECK(snd_effect_synth_at(&voice, steps, 16, 0, origin, &second) == OK &&
          (first & 63u) > (second & 63u));

    CHECK(snd_update() == PENDING && edge_is(origin, 0));
    CHECK(*CONS32_CHANNEL_CONTROL(0) == 1 && *CONS32_VOICE_CONTROL(0) == SND_VOICE_SAW &&
          *CONS32_VOICE_PAN(0) == 10 && *CONS32_VOICE_FREQ(0) == 100015);
    CHECK(*CONS32_VOICE_CONTROL(1) == (SND_VOICE_SAW | 1) && *CONS32_VOICE_PAN(1) == 220 &&
          *CONS32_VOICE_FREQ(1) == 100014);
    CHECK(snd_update() == OK && edge_is(origin, 320000u));
    CHECK(*CONS32_VOICE_CONTROL(1) == SND_VOICE_SAW && *CONS32_VOICE_FREQ(1) == 100015);
    return true;
}

static bool check_pause(const SndEdge *origin, SndSamplePlay *play)
{
    SndModPosition before;
    SndModPosition paused;
    SndModPosition resumed;
    uint32_t effect;
    SndEdge after;

    CHECK(snd_mod_position(&before) == OK && before.order == 0 && before.row == 0 &&
          before.tick == 1 && before.speed == 6 && before.bpm == 125);
    CHECK(snd_effect_sample(play, 0, 0, &effect) == OK && snd_sample_free(play->sample) == BUSY);
    CHECK(snd_mod_pause() == OK && *CONS32_CHANNEL_CONTROL(0) == 0);
    CHECK(snd_update() == OK && *CONS32_CHANNEL_CONTROL(4) == 1 && *CONS32_CHANNEL_PAN(4) == 240);
    CHECK(snd_mod_position(&paused) == OK && paused.state == SND_MOD_PAUSED);
    before.state = SND_MOD_PAUSED;
    CHECK(memcmp(&before, &paused, sizeof(before)) == 0);
    CHECK(snd_next_deadline(&after) == PENDING);
    TaskSleep(30);
    CHECK(snd_mod_resume() == OK && *CONS32_CHANNEL_CONTROL(0) == 1);
    CHECK(snd_next_deadline(&after) == OK && after.low - origin->low >= 640000u);
    CHECK(snd_mod_position(&resumed) == OK && resumed.state == SND_MOD_PLAYING);
    before.state = SND_MOD_PLAYING;
    CHECK(memcmp(&before, &resumed, sizeof(before)) == 0);
    CHECK(snd_mod_jump(1) == OK && *CONS32_CHANNEL_CONTROL(0) == 0 &&
          *CONS32_CHANNEL_CONTROL(4) == 1);
    CHECK(snd_wait(&after) == OK && snd_update() == OK);
    CHECK(snd_mod_position(&resumed) == OK && resumed.order == 1);
    CHECK(snd_mod_stop() == OK && *CONS32_CHANNEL_CONTROL(4) == 1);
    CHECK(snd_effect_cancel(effect) == OK && *CONS32_CHANNEL_CONTROL(4) == 0);
    CHECK(snd_effect_cancel(effect) == CONS32_DEVICE_INVALID);
    return true;
}

static bool timed_available(void)
{
    const volatile uint32_t *features = (const volatile uint32_t *)0xf005e018u;

    return (*CONS32_IRQ_ENABLE & (1u << 8)) != 0 && (*features & 4u) != 0;
}

static bool cancel_timed_job(void)
{
    for (uint32_t channel = 0; channel < 4; channel++) {
        volatile uint32_t *bank = (volatile uint32_t *)(0xf005e100u + channel * 0x80u);
        uint32_t state = bank[0x28 / 4] & 0xffu;

        if ((bank[0x18 / 4] & 0xff0000u) != 0 && state > 0 && state < 9) {
            bank[0x24 / 4] = 2;
            return true;
        }
    }
    return false;
}

static bool check_timed_fallback(void)
{
    SndEdge origin;
    SndEdge service;
    SndModPosition at;

    CHECK(snd_mod_play() == OK && snd_next_deadline(&origin) == OK);
    CHECK(snd_update() == OK && snd_next_deadline(&service) == OK);
    CHECK(SleepUntil(origin.low + 2u * 320000u + 4096u) == 0);
    CHECK(snd_mod_position(&at) == OK && at.tick == 3 && cancel_timed_job());
    CHECK(snd_wait(&service) == OK && TimeEdges() - origin.low < 3u * 320000u);
    CHECK(snd_update() == OK && edge_is(&origin, 3u * 320000u));
    CHECK(snd_mod_position(&at) == OK && at.tick == 3 && *CONS32_CHANNEL_RATE(0) == 5270959u / 285u);
    CHECK(snd_next_deadline(&service) == OK && snd_wait(&service) == OK && snd_update() == OK);
    CHECK(snd_mod_position(&at) == OK && at.tick == 4 && *CONS32_CHANNEL_RATE(0) == 5270959u / 428u);
    return snd_mod_stop() == OK;
}

static bool check_late_service(void)
{
    SndEdge origin;
    SndEdge service;
    SndModPosition at;

    CHECK(snd_mod_play() == OK && snd_next_deadline(&origin) == OK);
    /* The first two possible submissions have already missed their first edge. */
    CHECK(SleepUntil(origin.low + 2u * 320000u + 4096u) == 0);
    CHECK(snd_update() == OK && snd_next_deadline(&service) == OK);
    CHECK(service.low - origin.low > 4u * 320000u);
    CHECK(SleepUntil(origin.low + 4u * 320000u + 4096u) == 0);
    CHECK(snd_mod_position(&at) == OK && at.row == 0 && at.tick == 5);
    return snd_mod_stop() == OK;
}

static bool check_timed_transport(void)
{
    SndEdge origin;
    SndEdge service;
    SndModPosition at;
    SndModPosition paused;

    if (!timed_available()) {
        return true;
    }
    CHECK(load_score(SCORE) && snd_mod_play() == OK && snd_next_deadline(&origin) == OK);
    CHECK(snd_update() == OK && snd_next_deadline(&service) == OK &&
          service.low - origin.low > 2u * 320000u);

    /* Two effects run at their tracker deadlines without an intervening guest service. */
    CHECK(SleepUntil(origin.low + 2u * 320000u + 4096u) == 0);
    CHECK(snd_mod_position(&at) == OK && at.state == SND_MOD_PLAYING && at.row == 0 && at.tick == 3);
    CHECK(*CONS32_CHANNEL_RATE(0) == 5270959u / 285u);
    CHECK(snd_mod_pause() == OK && *CONS32_CHANNEL_CONTROL(0) == 0);
    CHECK(snd_mod_position(&paused) == OK && paused.state == SND_MOD_PAUSED && paused.tick == at.tick);
    TaskSleep(80);
    CHECK(*CONS32_CHANNEL_CONTROL(0) == 0 && snd_next_deadline(&service) == PENDING);

    CHECK(snd_mod_resume() == OK && *CONS32_CHANNEL_CONTROL(0) == 1);
    CHECK(snd_next_deadline(&service) == OK && snd_wait(&service) == OK && snd_update() == OK);
    CHECK(snd_mod_jump(1) == OK && *CONS32_CHANNEL_CONTROL(0) == 0);
    CHECK(snd_mod_position(&at) == OK && at.order == 1 && at.row == 0 && at.tick == 0);
    CHECK(snd_next_deadline(&service) == OK && snd_wait(&service) == OK && snd_update() == OK);
    CHECK(snd_mod_position(&at) == OK && at.order == 1 && at.row == 0 && at.tick == 1);
    CHECK(snd_mod_stop() == OK);
    TaskSleep(80);
    CHECK(*CONS32_CHANNEL_CONTROL(0) == 0 && snd_next_deadline(&service) == PENDING);
    return check_timed_fallback() && check_late_service() && snd_mod_unload() == OK;
}

bool check_transport(void)
{
    const uint8_t pcm[8] = {100, 100, 100, 100, 156, 156, 156, 156};
    SndSamplePlay play = {0, 0, 8, 0, 8, 65536, 100, 240, 0};
    SndEdge origin = {123, 456};

    CHECK(snd_next_deadline(&origin) == PENDING && origin.low == 123 && origin.high == 456);
    CHECK(snd_sample_upload(pcm, sizeof(pcm), SND_SAMPLE_S8, &play.sample) == OK);
    CHECK(load_score(SCORE));
    CHECK(check_backlog(&origin) && check_pause(&origin, &play));
    CHECK(snd_mod_unload() == OK && snd_sample_free(play.sample) == OK);
    return check_timed_transport();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
