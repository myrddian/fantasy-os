/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_snd.h>
#include <kernel.h>
#include <string.h>

#define CHECK(ok) do { if (!(ok)) { Print("snd-seq line %d\n", __LINE__); return false; } } while (0)
#define OK CONS32_DEVICE_OK

static bool have_seq(void)
{
    return (*CONS32_IRQ_ENABLE & (1u << 8)) != 0;
}

static void after(const SndEdge *origin, uint32_t delta, SndEdge *out)
{
    out->low = origin->low + delta;
    out->high = origin->high + (out->low < origin->low);
}

static bool timetabled_synth(void)
{
    SndVoiceSpec note = {12000, 0, SND_VOICE_SAW, 0, 0xe1, 120, 100, 0};
    SndEffectStep steps[3] = {{0, 12000, 120, 1}, {200000, 35000, 120, 1},
                             {450000, 35000, 120, 0}};
    uint32_t effect;
    uint32_t replacements[8];
    SndEdge origin;
    SndEdge deadline;

    CHECK(snd_time(&origin) == OK);
    CHECK(snd_effect_synth_at(&note, steps, 3, 0, &origin, &effect) == OK);
    CHECK(snd_update() == OK && *CONS32_VOICE_FREQ(0) == 12000);
    after(&origin, steps[1].offset + 1000, &deadline);
    CHECK(snd_wait(&deadline) == OK);
    CHECK(*CONS32_VOICE_FREQ(0) == (have_seq() ? 35000u : 12000u));
    CHECK(snd_update() == OK && *CONS32_VOICE_FREQ(0) == 35000);

    /* Make the scheduled voice the only lane a higher-priority start can steal. */
    for (uint32_t i = 1; i < 8; i++) {
        CHECK(snd_voice_reserve(i, &replacements[i]) == OK);
    }
    CHECK(snd_voice_start(&note, 1, &replacements[0]) == OK && (replacements[0] & 63u) == 0);
    CHECK(snd_effect_cancel(effect) == CONS32_DEVICE_INVALID);
    after(&origin, steps[2].offset + 1000, &deadline);
    CHECK(snd_wait(&deadline) == OK && *CONS32_VOICE_CONTROL(0) == (SND_VOICE_SAW | 1u));
    CHECK(*CONS32_VOICE_FREQ(0) == 12000);
    for (uint32_t i = 0; i < 8; i++) {
        CHECK(snd_voice_stop(replacements[i]) == OK);
    }
    return true;
}

static bool cpu_synth_fallback(void)
{
    SndVoiceSpec note = {12000, 0, SND_VOICE_SAW, 0, 0xe1, 120, 100, 0};
    SndEffectStep steps[2] = {{0, 12000, 120, 1}, {200000, 35000, 80, 0}};
    uint32_t effect;
    SndEdge origin;
    SndEdge deadline;

    CHECK(snd_time(&origin) == OK);
    CHECK(snd_effect_synth_at(&note, steps, 2, 0, &origin, &effect) == OK);
    CHECK(snd_update() == OK && *CONS32_VOICE_FREQ(0) == 12000);
    after(&origin, steps[1].offset + 1000, &deadline);
    CHECK(snd_wait(&deadline) == OK && *CONS32_VOICE_FREQ(0) == 12000);
    CHECK(snd_update() == OK && *CONS32_VOICE_FREQ(0) == 35000);
    CHECK(*CONS32_VOICE_VOLUME(0) == 80u && *CONS32_VOICE_CONTROL(0) == SND_VOICE_SAW);
    return true;
}

static bool resident_clip(bool trial)
{
    static uint8_t sample[1024];
    SndSamplePlay play = {0, 1, 511, 0, 0, 65536, 133, 80, 0};
    uint32_t effect;
    SndEdge origin;
    SndEdge check;
    uint32_t before;

    for (uint32_t i = 0; i < sizeof sample; i++) {
        sample[i] = (uint8_t)(57u + (i & 127u));
    }
    CHECK(snd_sample_upload(sample, sizeof sample, SND_SAMPLE_S16, &play.sample) == OK);
    before = *CONS32_SOUND_SRAM_ADDR;
    CHECK(snd_time(&origin) == OK);
    after(&origin, 500000, &origin);
    CHECK(snd_effect_sample_at(&play, 0, &origin, &effect) == OK);
    CHECK(*CONS32_SOUND_SRAM_ADDR == before && snd_sample_free(play.sample) == CONS32_DEVICE_BUSY);
    CHECK(snd_wait(&origin) == OK && snd_update() == OK);
    after(&origin, 12000, &check);
    CHECK(snd_wait(&check) == OK);
    if (trial) {
        CHECK(*CONS32_CHANNEL_CONTROL(0) == 0 && *(volatile uint32_t *)0xf005e00cu != 0);
        CHECK(*(volatile uint32_t *)0xf005e014u == 0);
    } else {
        CHECK((*CONS32_CHANNEL_CONTROL(0) & CONS32_CHANNEL_PLAY) != 0);
    }
    after(&origin, 250000, &check);
    CHECK(snd_wait(&check) == OK && snd_sample_free(play.sample) == OK);
    return true;
}

int main(int argc, char **argv)
{
    bool trial = argc > 1 && strcmp(argv[1], "trial") == 0;

    if (snd_init() != OK || !timetabled_synth() || !cpu_synth_fallback() ||
        snd_shutdown() != OK || snd_init() != OK || !resident_clip(trial) || snd_shutdown() != OK) {
        return 1;
    }
    Print(have_seq() ? "snd-seq timed backend\n" : "snd-seq older backend\n");
    return 83;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
