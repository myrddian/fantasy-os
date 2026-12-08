/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fixture.h"

#define OK CONS32_DEVICE_OK
#define BAD CONS32_DEVICE_INVALID
#define BUSY CONS32_DEVICE_BUSY
#define FULL CONS32_DEVICE_NO_SPACE

static uint8_t upload_data[SND_UPLOAD_LIMIT + 5u];

static uint32_t sample_word(uint32_t offset)
{
    *CONS32_SOUND_SRAM_ADDR = offset;
    return *CONS32_SOUND_SRAM_DATA;
}

static bool check_arena(void)
{
    static const uint8_t data[6] = {0, 0x12, 0x34, 0x56, 0x78, 0};
    uint32_t head;
    uint32_t tail;
    uint32_t unused = 91;
    uint32_t slots[64];

    CHECK(snd_sample_begin(SND_SAMPLE_BYTES - 4u, SND_SAMPLE_S8, &head) == OK);
    CHECK(snd_sample_begin(4, SND_SAMPLE_S16, &tail) == OK);
    CHECK(snd_sample_begin(1, SND_SAMPLE_S8, &unused) == FULL && unused == 91);
    CHECK(snd_sample_commit(tail) == BAD);
    CHECK(snd_sample_write(tail, 0, data + 1, 4) == OK);
    CHECK(sample_word(SND_SAMPLE_BYTES - 4u) == 0x78563412u);
    CHECK(*CONS32_SOUND_SRAM_ADDR == 0);
    CHECK(snd_sample_commit(tail) == OK);
    CHECK(snd_sample_free(tail) == OK && snd_sample_free(head) == OK);
    CHECK(snd_sample_begin(SND_SAMPLE_BYTES, SND_SAMPLE_S8, &head) == OK);
    CHECK(snd_sample_free(head) == OK);

    for (uint32_t index = 0; index < 64; index++) {
        CHECK(snd_sample_begin(1, SND_SAMPLE_S8, &slots[index]) == OK);
    }
    CHECK(snd_sample_begin(1, SND_SAMPLE_S8, &unused) == FULL && unused == 91);
    CHECK(snd_sample_free(slots[0]) == OK && snd_sample_free(slots[1]) == OK);
    CHECK(snd_sample_upload(data + 1, 5, SND_SAMPLE_S8, &head) == OK);
    CHECK(head != slots[0] && head != slots[1] && snd_sample_free(slots[0]) == BAD);
    CHECK(sample_word(0) == 0x78563412u && sample_word(4) == 0);
    CHECK(snd_sample_free(head) == OK);
    for (uint32_t index = 2; index < 64; index++) {
        CHECK(snd_sample_free(slots[index]) == OK);
    }
    return true;
}

static bool check_upload(void)
{
    uint32_t sample = 38;
    uint32_t head;

    upload_data[1] = 0x33;
    upload_data[SND_UPLOAD_LIMIT] = 0x44;
    upload_data[SND_UPLOAD_LIMIT + 1] = 0x55;
    CHECK(snd_sample_begin(7, SND_SAMPLE_S16, &sample) == BAD && sample == 38);
    CHECK(snd_sample_upload((const uint8_t *)0xf005b004u, 4, SND_SAMPLE_S8, &sample) == BAD);
    CHECK(sample == 38);
    CHECK(snd_sample_begin(10, SND_SAMPLE_S8, &head) == OK);
    CHECK(snd_sample_write(head, 4, upload_data, 4) == BAD);
    CHECK(snd_sample_write(head, 0, upload_data, 3) == BAD);
    CHECK(snd_sample_write(head, 0, upload_data + 1, 4) == OK);
    CHECK(snd_sample_commit(head) == BAD);
    CHECK(snd_sample_write(head, 4, upload_data, SND_UPLOAD_LIMIT + 1u) == BAD);
    CHECK(snd_sample_free(head) == OK);
    CHECK(snd_sample_upload(upload_data + 1, SND_UPLOAD_LIMIT + 1u, SND_SAMPLE_S8, &sample) == OK);
    CHECK(sample_word(0) == 0x33u);
    CHECK(sample_word(SND_UPLOAD_LIMIT - 4u) == 0x44000000u);
    CHECK(sample_word(SND_UPLOAD_LIMIT) == 0x55u);
    CHECK(snd_sample_free(sample) == OK);
    return true;
}

static bool check_sample_steal(uint32_t sample)
{
    SndSamplePlay play = {0, 1, 8, 0, 8, 65536u, 130, 64, 0};
    uint32_t voices[8];
    uint32_t winner = 39;
    uint32_t position = 79;

    play.sample = sample;
    for (uint32_t index = 0; index < 8; index++) {
        CHECK(snd_sample_play(&play, index == 0 ? 2 : 1, &voices[index]) == OK);
    }
    CHECK(snd_sample_play(&play, 1, &winner) == BUSY && winner == 39);
    CHECK(snd_music_reserve(4) == BUSY);
    play.volume = 192;
    CHECK(snd_sample_play(&play, 3, &winner) == OK);
    CHECK(*CONS32_CHANNEL_VOLUME(0) == 130 && *CONS32_CHANNEL_VOLUME(1) == 192);
    CHECK(snd_sample_position(voices[1], &position) == BAD && position == 79);
    CHECK(snd_sample_position(winner, &position) == OK && position < 8);
    CHECK(snd_sample_free(sample) == BUSY);
    CHECK(snd_sample_stop(winner) == OK);
    for (uint32_t index = 0; index < 8; index++) {
        if (index != 1) {
            CHECK(snd_sample_stop(voices[index]) == OK);
        }
    }
    return true;
}

static bool check_music(uint32_t first, uint32_t second, uint32_t future)
{
    SndSamplePlay play = {0, 0, 9, 1, 8, 0, 96, 32, 0};
    uint32_t effects[4];
    uint32_t marker = 91;

    CHECK(snd_music_reserve(4) == OK && snd_music_reserve(4) == OK);
    CHECK(snd_music_reserve(8) == BUSY);
    CHECK(snd_sample_begin(1, SND_SAMPLE_S8, &marker) == BUSY && marker == 91);
    play.sample = first;
    CHECK(snd_music_start(0, &play) == OK);
    CHECK(snd_music_tune(0, 0, 97, 32) == OK);
    CHECK(*CONS32_CHANNEL_VOLUME(0) == 97);
    CHECK(snd_music_tune(0, 0x80001u, 31, 32) == BAD);
    CHECK(*CONS32_CHANNEL_RATE(0) == 0 && *CONS32_CHANNEL_VOLUME(0) == 97);
    play.sample = second;
    play.length = 8;
    play.loop_start = 0;
    CHECK(snd_music_stage(0, &play) == OK && snd_sample_free(second) == BUSY);
    play.sample = future;
    CHECK(snd_music_stage(0, &play) == OK);
    CHECK(snd_sample_free(first) == BUSY && snd_sample_free(second) == BUSY);
    CHECK(snd_sample_free(future) == BUSY);

    for (uint32_t index = 0; index < 4; index++) {
        CHECK(snd_sample_play(&play, 1, &effects[index]) == OK);
    }
    CHECK(snd_sample_play(&play, 1, &marker) == BUSY && marker == 91);
    CHECK(*CONS32_CHANNEL_VOLUME(0) == 97);
    CHECK(snd_music_stop(0) == OK && snd_music_release() == OK);
    CHECK(*CONS32_CHANNEL_CONTROL(0) == 0 && *CONS32_CHANNEL_CONTROL(4) == 1);
    for (uint32_t index = 0; index < 4; index++) {
        CHECK(snd_sample_stop(effects[index]) == OK);
    }
    return true;
}

static bool check_one_shot(void)
{
    static const uint8_t data[10] = {127, 127, 127, 127, 127, 127, 127, 127, 127, 127};
    SndSamplePlay play = {0, 0, 5, 0, 0, SND_RATE_MAX, 128, 128, SND_SAMPLE_IRQ};
    uint32_t handle;

    CHECK(snd_sample_upload(data, sizeof data, SND_SAMPLE_S16, &play.sample) == OK);
    play.loop_length = 7;
    CHECK(snd_sample_play(&play, 0, &handle) == BAD && *CONS32_CHANNEL_CONTROL(0) == 0);
    play.loop_length = 0;
    CHECK(snd_sample_play(&play, 0, &handle) == OK);
    TaskSleep(10);
    CHECK(*CONS32_CHANNEL_POSITION(0) == 5);
    CHECK((*CONS32_SOUND_STATUS & 1u) != 0);
    CHECK(snd_sample_free(play.sample) == OK);
    CHECK(snd_sample_stop(handle) == BAD);
    CHECK((*CONS32_SOUND_STATUS & 1u) != 0);
    return true;
}

bool check_samples(void)
{
    static const uint8_t data[12] = {127, 126, 125, 124, 123, 122, 121, 120, 119, 118, 117, 116};
    uint32_t first;
    uint32_t second;
    uint32_t future;

    CHECK(check_arena() && check_upload());
    CHECK(snd_sample_upload(data, sizeof data, SND_SAMPLE_S8, &first) == OK);
    CHECK(check_sample_steal(first));
    CHECK(snd_sample_upload(data, sizeof data, SND_SAMPLE_S8, &second) == OK);
    CHECK(snd_sample_upload(data, sizeof data, SND_SAMPLE_S8, &future) == OK);
    CHECK(check_music(first, second, future));
    CHECK(snd_sample_free(first) == OK && snd_sample_free(second) == OK);
    CHECK(snd_sample_free(future) == OK && check_one_shot());
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
