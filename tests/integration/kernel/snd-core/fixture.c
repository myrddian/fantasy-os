/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fixture.h"

#include <string.h>

#define OK CONS32_DEVICE_OK
#define BAD CONS32_DEVICE_INVALID
#define BUSY CONS32_DEVICE_BUSY
#define PROGRAM "/SND/CSOUND"

static void cold_thread(void)
{
    int32_t argc;

    TaskArgv(&argc);
    TaskExit(argc == 0 && snd_init() == BAD ? 0 : 1);
}

static void sibling(void)
{
    TaskExit(snd_init() == BUSY && snd_set_master(1, 1) == BUSY ? 0 : 1);
}

static bool expect_child(void (*fn)(void))
{
    int32_t id = TaskSpawnFn(fn, "snd-sibling", TASK_BACKGROUND, 1);

    return id > 0 && TaskWait(id) == 0;
}

static bool check_core(void)
{
    uint32_t handle;
    uint32_t invalid = 12;

    CHECK(snd_set_master(255, 255) == BAD);
    CHECK(expect_child(cold_thread));
    CHECK(snd_init() == OK && snd_init() == OK);
    CHECK(expect_child(sibling));
    CHECK(snd_set_master(200, 201) == OK && *CONS32_SOUND_MASTER_VOLUME == 0xc9c8u);
    CHECK(snd_set_master(256, 0) == BAD && *CONS32_SOUND_MASTER_VOLUME == 0xc9c8u);
    CHECK(snd_set_filter(1023, 7, SND_FILTER_LOW | SND_FILTER_HIGH) == OK);
    CHECK(snd_set_filter(2, 16, 0) == BAD);
    CHECK(*CONS32_SOUND_FILTER_CUTOFF == 1023 && *CONS32_SOUND_FILTER_RESONANCE == 7);
    CHECK(*CONS32_SOUND_FILTER_MODE == 5);
    CHECK(check_samples() && check_voices());

    CHECK(snd_sample_begin(64, SND_SAMPLE_S8, &handle) == OK);
    CHECK(snd_shutdown() == OK && snd_set_master(1, 1) == BAD);
    CHECK(*CONS32_SOUND_FILTER_MODE == 0);
    CHECK(snd_init() == OK && snd_sample_free(handle) == BAD);
    CHECK(snd_sample_begin(64, SND_SAMPLE_S8, &invalid) == OK && invalid != handle);
    CHECK(snd_shutdown() == OK);
    return true;
}

static bool sounding(uint32_t *resident)
{
    static const uint8_t data[8] = {127, 127, 127, 127, 129, 129, 129, 129};
    SndSamplePlay play = {0, 0, 8, 0, 8, 65536u, 193, 0, 0};
    SndVoiceSpec voice = {167392u, 0x800u, SND_VOICE_PULSE, 0, 0xf0u, 149, 255, 0};
    uint32_t handle;

    CHECK(snd_init() == OK && snd_set_master(255, 255) == OK);
    CHECK(snd_set_filter(500, 3, SND_FILTER_LOW) == OK);
    CHECK(snd_sample_upload(data, sizeof data, SND_SAMPLE_S8, &play.sample) == OK);
    CHECK(snd_sample_play(&play, 0, &handle) == OK);
    CHECK(snd_voice_start(&voice, 0, &handle) == OK);
    *resident = play.sample;
    return true;
}

static bool quiet(void)
{
    return *CONS32_CHANNEL_CONTROL(0) == 0 && *CONS32_VOICE_CONTROL(0) == 0 &&
           *CONS32_SOUND_FILTER_MODE == 0;
}

static bool check_lifetime(void)
{
    int32_t id = TaskRunWith(PROGRAM, "end", TASK_BACKGROUND, 1);
    int32_t old_sample;
    uint32_t fresh;

    CHECK(id > 0);
    old_sample = TaskWait(id);
    CHECK(old_sample > 0 && quiet());
    id = TaskRunWith(PROGRAM, "trap", TASK_BACKGROUND, 1);
    CHECK(id > 0 && TaskWait(id) == -1 && quiet());
    id = TaskRunWith(PROGRAM, "hold", TASK_BACKGROUND, 1);
    CHECK(id > 0);
    TaskSleep(20);
    CHECK(*CONS32_CHANNEL_CONTROL(0) == 1 && snd_init() == BUSY);
    CHECK(TaskKill(id) == 0 && quiet());
    CHECK(snd_init() == OK && snd_sample_free((uint32_t)old_sample) == BAD);
    CHECK(snd_sample_begin(SND_SAMPLE_BYTES, SND_SAMPLE_S8, &fresh) == OK);
    CHECK(snd_sample_free(fresh) == OK && snd_shutdown() == OK);
    return true;
}

int main(int argc, char **argv)
{
    uint32_t sample;

    if (argc == 1) {
        return check_core() ? 77 : 1;
    }
    if (strcmp(argv[1], "lifecycle") == 0) {
        return check_lifetime() ? 78 : 1;
    }
    if (!sounding(&sample)) {
        return 2;
    }
    if (strcmp(argv[1], "end") == 0) {
        return (int32_t)sample;
    }
    if (strcmp(argv[1], "trap") == 0) {
        *(volatile uint32_t *)0xf0060000u = 1;
        return 3;
    }
    for (;;) {
        TaskSleep(1000);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
