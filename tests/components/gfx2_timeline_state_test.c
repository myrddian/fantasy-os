/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_timeline_test.h"

#include "../../hardware/devices/gfx2_timeline.h"
#include "../../hardware/devices/tick_window.h"

/* The timeline has no guest-visible effect: it changes no byte of the device array, gives the
 * same words however the machine reached its state, and the seek finds each command event. */

static uint32_t words[EVENTS_MAX * EVENT_WORDS];
static uint32_t other[EVENTS_MAX * EVENT_WORDS];
static DrawSet set;

/* List E in the working banks, committed and run, then committed again: a frame RUNNING and a
 * commit in its copy window. */
static uint8_t *busy_machine(void)
{
    timeline_list_e(&set, false);
    uint8_t *state = timeline_machine(&set);
    assert(gfx2_commit(state) == 0);
    gfx2_run_frame(state);
    assert(gfx2_frame_state(state) == 1);
    assert(gfx2_write(state, GFX2_PAGE + 0x30c, 1) == CONS32_BUS_READY);
    gfx2_ticks(state, 1);
    assert(gfx2_commit_state(state) == 1);
    return state;
}

static void every_call(const uint8_t *state)
{
    uint32_t summary[8];
    static const uint32_t codes[] = {0, 8, 9, 10, 11, 12, 13, 14, 0xffffffff};
    for (uint32_t i = 0; i < sizeof codes / sizeof codes[0]; i++) {
        (void)timeline_all(state, codes[i], words, summary);
        (void)cons32_gfx_timeline(state, codes[i], 3, words, 2, summary);
        (void)cons32_gfx_timeline(state, codes[i], 0, NULL, 0, summary);
    }
    Gfx2TimelineEvent found;
    for (uint32_t ordinal = 0; ordinal < 30; ordinal++) {
        (void)gfx2_timeline_seek(state, gfx2_timeline_set(state, SET_ACTIVE), ordinal, &found);
    }
}

static void timeline_changes_nothing(void)
{
    uint8_t *state = busy_machine();
    uint8_t *copy = malloc(GFX2_MIN_BYTES);
    assert(copy != NULL);
    memcpy(copy, state, GFX2_MIN_BYTES);
    every_call(state);
    uint32_t summary[8];
    assert(timeline_all(state, SET_PENDING, words, summary) == 26);
    assert(timeline_all(state, SET_ACTIVE, words, summary) == 26);
    assert(memcmp(state, copy, GFX2_MIN_BYTES) == 0);
    free(copy);
    gfx2_free(state);
}

/* The batched run takes the quiet-edge skip a machine loop takes; the stepwise run ticks. */
static void run_batched(uint8_t *state, uint32_t edges)
{
    while (edges > 0) {
        uint32_t quiet = device_quiet_edges(state);
        quiet = quiet < edges - 1 ? quiet : edges - 1;
        device_advance_quiet(state, quiet);
        cons32_devices_tick(state);
        edges -= quiet + 1;
    }
}

static void same_timelines(const uint8_t *a, const uint8_t *b)
{
    static const uint32_t codes[] = {SET_WORKING, SET_PENDING, SET_ACTIVE};
    for (uint32_t i = 0; i < 3; i++) {
        uint32_t summary_a[8];
        uint32_t summary_b[8];
        uint32_t count = timeline_all(a, codes[i], words, summary_a);
        assert(timeline_all(b, codes[i], other, summary_b) == count);
        assert(memcmp(summary_a, summary_b, sizeof summary_a) == 0);
        assert(memcmp(words, other, 4 * EVENT_WORDS * count) == 0);
    }
}

static void timeline_batched_equals_stepwise(void)
{
    timeline_list_e(&set, false);
    uint8_t *stepped = timeline_machine(&set);
    assert(gfx2_write(stepped, GFX2_PAGE + 0x30c, 1) == CONS32_BUS_READY);
    assert(gfx2_write(stepped, GFX2_PAGE + 0x304, 2) == CONS32_BUS_READY);
    uint8_t *batched = malloc(GFX2_MIN_BYTES);
    assert(batched != NULL);
    memcpy(batched, stepped, GFX2_MIN_BYTES);

    uint32_t vblank = gfx2_edges_to_vblank(stepped);
    const uint32_t points[] = {1, 5121, vblank - 1, vblank, vblank + 1000, vblank + 86200};
    uint32_t done = 0;
    for (uint32_t i = 0; i < sizeof points / sizeof points[0]; i++) {
        gfx2_ticks(stepped, points[i] - done);
        run_batched(batched, points[i] - done);
        done = points[i];
        assert(memcmp(stepped, batched, GFX2_MIN_BYTES) == 0);
        same_timelines(stepped, batched);
    }
    assert(gfx2_frame_state(stepped) == 2);
    free(batched);
    gfx2_free(stepped);
}

/* The seek gives each command event with the CP state before it ran. */
static void timeline_seek(void)
{
    timeline_list_e(&set, false);
    uint8_t *state = timeline_machine(&set);
    const uint8_t *bank = gfx2_timeline_set(state, SET_WORKING);
    assert(bank != NULL && gfx2_timeline_set(state, SET_PENDING) == NULL);
    assert(gfx2_timeline_set(state, 9) == NULL);
    uint32_t summary[8];
    assert(timeline_all(state, SET_WORKING, words, summary) == 26);

    Gfx2TimelineEvent found;
    for (uint32_t ordinal = 0; ordinal < 24; ordinal++) {
        assert(gfx2_timeline_seek(state, bank, ordinal, &found));
        const uint32_t *e = words + EVENT_WORDS * ordinal;
        assert(found.ordinal == ordinal && found.start == e[EV_START]);
        assert(found.duration == e[EV_DURATION] && found.kind == e[EV_KIND]);
        assert(found.index == e[EV_INDEX] && found.header == e[EV_HEADER]);
        assert(found.bytes == e[EV_BYTES]);
        if (ordinal > 0) {
            assert(found.before.index == e[EV_INDEX]);
        }
    }
    assert(gfx2_timeline_seek(state, bank, 7, &found));
    assert(found.before.band.open && found.before.band.index == 2);
    assert(!gfx2_timeline_seek(state, bank, 24, &found));
    assert(!gfx2_timeline_seek(state, bank, 25, &found));
    assert(!gfx2_timeline_seek(state, bank, 0xffffffff, &found));
    gfx2_free(state);
}

void test_gfx2_timeline_state(void)
{
    timeline_changes_nothing();
    timeline_batched_equals_stepwise();
    timeline_seek();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
