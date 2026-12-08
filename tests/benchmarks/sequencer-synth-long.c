/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_snd.h>
#include <kernel.h>
#include <string.h>

#include "../../kernel/seq_abi.h"

#define RESULT ((volatile uint32_t *)0x1100u)
#define CHECK(ok) do { if (!(ok)) { RESULT[3] = __LINE__; return false; } } while (0)

enum { READY = 1, RUNNING, DONE, FAILED };
enum { INTERVAL = 1600000, BUSY_MARGIN = 32000, MOTIFS = 8 };
enum { STEPS = 16, COUNT = MOTIFS * STEPS };
enum { WAIT_EDGE = 0x20000005, MOVE = 0x10000000 };
typedef int32_t (*OpenFn)(const SeqConfig *);
typedef int32_t (*StatusFn)(uint32_t, SeqStatusInfo *);
typedef int32_t (*CloseFn)(uint32_t);

static const SndVoiceSpec voice = {99538, 0, SND_VOICE_SAW, 0, 0xf0, 132, 128, 0};
static const SndEffectStep motif[STEPS] = {
    {0,             99538, 132, 1}, {INTERVAL,      125398, 132, 1},
    {2 * INTERVAL, 149130, 132, 1}, {3 * INTERVAL,  149130,  72, 1},
    {4 * INTERVAL, 149130,  72, 0}, {5 * INTERVAL,  199074,  72, 0},
    {6 * INTERVAL, 199074,  72, 1}, {7 * INTERVAL,  199074,  72, 0},
    {8 * INTERVAL, 167392,  72, 0}, {9 * INTERVAL,  167392,  72, 1},
    {10 * INTERVAL, 133034, 72, 1}, {11 * INTERVAL, 133034,  72, 0},
    {12 * INTERVAL,  99538, 72, 0}, {13 * INTERVAL,  99538, 132, 0},
    {14 * INTERVAL,  99538, 132, 1}, {15 * INTERVAL, 99538, 132, 0},
};

static bool record_targets(uint32_t origin)
{
    for (uint32_t i = 1; i < COUNT; i++) {
        const SndEffectStep *previous = motif + (i - 1) % STEPS;
        const SndEffectStep *next = motif + i % STEPS;
        uint32_t changes = (previous->frequency != next->frequency) +
                           (previous->volume != next->volume) + (previous->gate != next->gate);
        uint32_t address = (uint32_t)CONS32_VOICE_CONTROL(0);
        uint32_t value = voice.control | next->gate;

        CHECK(changes == 1);
        if (previous->frequency != next->frequency) {
            address = (uint32_t)CONS32_VOICE_FREQ(0);
            value = next->frequency;
        } else if (previous->volume != next->volume) {
            address = (uint32_t)CONS32_VOICE_VOLUME(0);
            value = next->volume;
        }
        uint32_t word = 8 + (i - 1) * 3;
        RESULT[word] = origin + i * INTERVAL;
        RESULT[word + 1] = address;
        RESULT[word + 2] = value;
    }
    RESULT[6] = origin + COUNT * INTERVAL;
    RESULT[1] = origin;
    return true;
}

static bool run_list(uint32_t origin, uint32_t *job)
{
    static uint32_t list[(COUNT - 1) * 4 + 2];
    SndEdge initial = {origin, 0};
    uint32_t lane;

    CHECK(snd_wait(&initial) == 0);
    uint32_t begin = TimeEdges();
    OpenFn open = (OpenFn)SymLookup("SeqOpen");
    CHECK(open != NULL && snd_voice_start(&voice, 0, &lane) == 0);
    CHECK((lane & 63u) == 0);
    for (uint32_t i = 0; i < COUNT - 1; i++) {
        list[4 * i] = WAIT_EDGE;
        list[4 * i + 1] = RESULT[8 + 3 * i];
        list[4 * i + 2] = MOVE | (RESULT[9 + 3 * i] & 0x0fffffffu);
        list[4 * i + 3] = RESULT[10 + 3 * i];
    }
    list[(COUNT - 1) * 4] = 0;
    list[(COUNT - 1) * 4 + 1] = 0;
    SeqConfig config = {list, (COUNT - 1) * 2 + 1, NULL, 0, 0, SEQ_AUTH_SOUND | (1u << 8), 0, 0};
    int32_t handle = open(&config);
    RESULT[2] += TimeEdges() - begin;
    CHECK(handle > 0);
    *job = (uint32_t)handle;
    return true;
}

static bool verify_effect_limit(uint32_t origin)
{
    SndEffectStep oversized[STEPS + 1];
    SndEdge first = {origin, 0};
    uint32_t rejected;

    for (uint32_t i = 0; i < STEPS; i++) {
        oversized[i] = motif[i];
    }
    oversized[STEPS] = motif[STEPS - 1];
    oversized[STEPS].offset += INTERVAL;
    CHECK(snd_effect_synth_at(&voice, oversized, STEPS + 1, 0, &first, &rejected) ==
          CONS32_DEVICE_INVALID);
    return true;
}

static bool schedule_motif(uint32_t origin, uint32_t metric)
{
    SndEdge first = {origin, 0};
    uint32_t effect;
    uint32_t begin = TimeEdges();

    CHECK(snd_effect_synth_at(&voice, motif, STEPS, 0, &first, &effect) == 0);
    RESULT[metric] += TimeEdges() - begin;
    return true;
}

static bool run_library(uint32_t origin)
{
    SndEdge first = {origin, 0};
    CHECK(schedule_motif(origin, 2) && snd_wait(&first) == 0);
    uint32_t begin = TimeEdges();
    CHECK(snd_update() == 0);
    RESULT[2] += TimeEdges() - begin;
    return true;
}

static bool service_notes(uint32_t origin, bool busy, bool list)
{
    for (uint32_t i = 1; i < COUNT; i++) {
        SndEdge deadline = {origin + i * INTERVAL - (busy ? BUSY_MARGIN : 0), 0};
        CHECK(snd_wait(&deadline) == 0);
        if (busy) {
            uint32_t stop = deadline.low + 2 * BUSY_MARGIN;
            while (TimeEdges() < stop) {
                RESULT[5]++;
            }
        }
        if (!list) {
            uint32_t begin = TimeEdges();
            CHECK(snd_update() == 0);
            RESULT[4] += TimeEdges() - begin;
            if ((i + 1) % STEPS == 0 && i + 1 < COUNT) {
                CHECK(schedule_motif(origin + (i + 1) * INTERVAL, 4));
            }
        }
    }
    return true;
}

static bool close_list(uint32_t job)
{
    StatusFn status = (StatusFn)SymLookup("SeqStatus");
    CloseFn close_job = (CloseFn)SymLookup("SeqClose");
    SeqStatusInfo info;

    CHECK(status != NULL && close_job != NULL && status(job, &info) == 0);
    CHECK(info.error == 0 && (info.events & SEQ_EVENT_DONE) != 0);
    CHECK(close_job(job) == 0);
    return true;
}

static bool play_phrase(uint32_t origin, bool busy, bool list)
{
    uint32_t job = 0;

    CHECK(TimeEdges() < origin && verify_effect_limit(origin) && record_targets(origin));
    CHECK(list ? run_list(origin, &job) : run_library(origin));
    CHECK((list && !busy) || service_notes(origin, busy, list));
    SndEdge end = {origin + COUNT * INTERVAL, 0};
    CHECK(snd_wait(&end) == 0);
    CHECK(job == 0 || close_list(job));
    return true;
}

int main(int argc, char **argv)
{
    bool list = argc > 1 && strcmp(argv[1], "list") == 0;
    bool cpu = argc > 1 && strcmp(argv[1], "cpu") == 0;
    bool busy = argc > 2 && strcmp(argv[2], "busy") == 0;
    uint32_t mask = *CONS32_IRQ_ENABLE;

    for (uint32_t i = 0; i < 8 + (COUNT - 1) * 3; i++) {
        RESULT[i] = 0;
    }
    if (cpu) {
        *CONS32_IRQ_ENABLE = mask & ~(1u << 8);
    }
    if (snd_init() != 0 || snd_set_master(190, 190) != 0) {
        *CONS32_IRQ_ENABLE = mask;
        RESULT[0] = FAILED;
        return 1;
    }
    RESULT[0] = READY;
    while ((*CONS32_MAILBOX_STATUS & 1u) == 0) {
    }
    uint32_t origin = *CONS32_MAILBOX_RECEIVE;
    RESULT[0] = RUNNING;
    bool passed = play_phrase(origin, busy, list) && snd_shutdown() == 0;
    *CONS32_IRQ_ENABLE = mask;
    RESULT[0] = passed ? DONE : FAILED;
    return passed ? 0 : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
