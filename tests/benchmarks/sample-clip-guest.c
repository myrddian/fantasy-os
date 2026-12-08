/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_snd.h>
#include <kernel.h>
#include <string.h>

#define RESULT ((volatile uint32_t *)0x1100u)
#define CHECK(ok) do { if (!(ok)) { RESULT[ERROR] = __LINE__; return false; } } while (0)

#define CAPTURE_EDGES 96000000u
#define START_DELAY 1600000u
#define FIRST_EVENT 1280000u
#define STEP_EDGES 320000u
#define MAX_STEPS 64u
#define SAMPLE_POINTS 2048u

enum { READY = 1, RUNNING, DONE, FAILED };
enum { PHASE, ERROR, LOAD_EDGES, READY_EDGE, UPDATE, DEADLINE_LO, DEADLINE_HI, END_EDGE, WORDS };

static uint8_t points[SAMPLE_POINTS];
static SndSampleEvent events[SND_SAMPLE_CLIP_MAX_EVENTS];
static const uint32_t pitch[] = {0x10000, 0x12000, 0x14000, 0x18000, 0x14000, 0x12000, 0xc000, 0x10000};
static const uint32_t volume[] = {224, 208, 188, 164, 144, 128, 104, 80};
static const uint32_t pan[] = {24, 56, 100, 170, 230, 190, 110, 48};

static void prepare_events(SndSampleClip *clip, uint32_t steps)
{
    uint32_t count = 0;
    for (uint32_t step = 0; step < steps; step++) {
        uint32_t offset = FIRST_EVENT + step * STEP_EDGES;
        uint32_t index = step & 7u;
        events[count++] = (SndSampleEvent){offset, SND_SAMPLE_CLIP_RATE, pitch[index]};
        events[count++] = (SndSampleEvent){offset, SND_SAMPLE_CLIP_VOLUME, volume[index]};
        events[count++] = (SndSampleEvent){offset, SND_SAMPLE_CLIP_PAN, pan[index]};
        if (step % 4u == 0) {
            events[count++] = (SndSampleEvent){offset, SND_SAMPLE_CLIP_RETRIGGER, 0};
        }
    }
    events[count++] = (SndSampleEvent){FIRST_EVENT + steps * STEP_EDGES, SND_SAMPLE_CLIP_STOP, 0};
    clip->count = count;
}

static bool prepare(SndSampleClip *clip, uint32_t steps)
{
    CHECK(snd_init() == 0 && snd_set_master(160, 160) == 0);
    uint32_t start = TimeEdges();
    for (uint32_t i = 0; i < SAMPLE_POINTS; i++) {
        uint32_t phase = i % 128u;
        uint32_t height = phase < 64u ? phase : 128u - phase;
        uint32_t level = 4u - i / 512u;
        points[i] = (uint8_t)(height * level / 2u - level * 16u);
    }
    CHECK(snd_sample_upload(points, SAMPLE_POINTS, SND_SAMPLE_S8, &clip->play.sample) == 0);
    prepare_events(clip, steps);
    RESULT[LOAD_EDGES] = TimeEdges() - start;
    return true;
}

static bool drive(const SndSampleClip *clip, uint32_t capture_end)
{
    SndEdge origin = {capture_end - CAPTURE_EDGES + START_DELAY, 0};
    uint32_t handle;
    CHECK(snd_sample_clip_at(clip, 0, &origin, &handle) == 0 && handle != 0);
    for (;;) {
        SndEdge deadline;
        Cons32DeviceStatus status = snd_next_deadline(&deadline);
        if (status == CONS32_DEVICE_PENDING) {
            break;
        }
        CHECK(status == CONS32_DEVICE_OK);
        status = snd_wait(&deadline);
        CHECK(status == CONS32_DEVICE_OK || status == CONS32_DEVICE_PENDING);
        RESULT[DEADLINE_LO] = deadline.low;
        RESULT[DEADLINE_HI] = deadline.high;
        RESULT[UPDATE]++;
        status = snd_update();
        CHECK(status == CONS32_DEVICE_OK);
    }
    CHECK(snd_sample_free(clip->play.sample) == 0);
    RESULT[END_EDGE] = TimeEdges();
    RESULT[PHASE] = DONE;
    return true;
}

int main(void)
{
    for (uint32_t i = 0; i < WORDS; i++) {
        RESULT[i] = 0;
    }
    int32_t argc;
    char **argv = TaskArgv(&argc);
    uint32_t steps = argc == 2 && strcmp(argv[1], "short") == 0 ? 1u : MAX_STEPS;
    SndSampleClip clip = {{0, 0, SAMPLE_POINTS, 256, SAMPLE_POINTS - 256, 0x0e000, 180, 128, 0},
                          events, SND_SAMPLE_CLIP_MAX_EVENTS, 0};
    if (prepare(&clip, steps)) {
        RESULT[READY_EDGE] = TimeEdges();
        RESULT[PHASE] = READY;
        while ((*CONS32_MAILBOX_STATUS & 1u) == 0) {
        }
        uint32_t end = *CONS32_MAILBOX_RECEIVE;
        RESULT[PHASE] = RUNNING;
        if (drive(&clip, end)) {
            SndEdge deadline = {end + 160000u, 0};
            snd_wait(&deadline);
            return snd_shutdown() != 0;
        }
    }
    RESULT[PHASE] = FAILED;
    return 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
