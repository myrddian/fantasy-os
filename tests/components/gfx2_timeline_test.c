/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_timeline_test.h"

/* The level-1 frame timeline: the events of a set, their order, and that they sum to C. */

#define FRAME_WORD_COST 9

static uint32_t words[EVENTS_MAX * EVENT_WORDS];
static DrawSet set;

static const uint32_t *event(uint32_t ordinal)
{
    return words + EVENT_WORDS * ordinal;
}

static void assert_event(uint32_t ordinal, uint32_t start, uint32_t duration, uint32_t kind,
                         uint32_t index, uint32_t band, uint32_t bytes)
{
    const uint32_t *e = event(ordinal);
    assert(e[EV_START] == start && e[EV_DURATION] == duration && e[EV_KIND] == kind);
    assert(e[EV_INDEX] == index && e[EV_BAND] == band && e[EV_BYTES] == bytes);
    assert(e[EV_SPANS] == 0);
}

static void assert_summary(const uint32_t *summary, const uint32_t *expected)
{
    for (uint32_t i = 0; i < CONS32_GFX_TIMELINE_SUMMARY_WORDS; i++) {
        assert(summary[i] == expected[i]);
    }
}

static void timeline_zero_set(void)
{
    uint8_t *state = gfx2_machine();
    uint32_t summary[8];
    assert(timeline_all(state, SET_ACTIVE, words, summary) == 4);
    const uint32_t expected[8] = {0, 0, 4161, 1, 0, 4096, 1, 4};
    assert_summary(summary, expected);
    assert_event(0, 0, 64, K_FRAME_BASE, 0, NO_BAND, 0);
    assert_event(1, 64, 1, K_COMMAND, 0, NO_BAND, 0);
    assert(event(1)[EV_HEADER] == 0);
    assert_event(2, 65, 4096, K_MEM_LATENCY, 0, NO_BAND, 0);
    assert_event(3, 4161, 0, K_MEM_TRANSFER, 0, NO_BAND, 0);
    gfx2_free(state);
}

static void timeline_spec_example(void)
{
    timeline_list_e(&set, false);
    uint8_t *state = timeline_machine(&set);
    uint32_t summary[8];
    assert(timeline_all(state, SET_WORKING, words, summary) == 26);

    uint32_t cost = 0;
    uint32_t index = 0;
    assert(gfx2_validate(draw_set_bytes(&set), state, &cost, &index) == 0 && cost == 86132);
    /* Word 1 of a valid set is the index of its END, one below the index the walk stops at. */
    const uint32_t expected[8] = {0, 7, 86132, 43572, 307200, 42496, 23, 26};
    assert_summary(summary, expected);
    assert(index == 8 && event(23)[EV_INDEX] == 7 && event(23)[EV_HEADER] == 0);

    assert_event(1, 64, 1, K_COMMAND, 0, NO_BAND, 0);
    assert(event(1)[EV_HEADER] == PROG_BACKDROP);
    assert_event(2, 65, 10, K_COMMAND, 1, NO_BAND, 0);
    assert(event(2)[EV_HEADER] == BANDS1);
    for (uint32_t k = 0; k < 10; k++) {
        assert_event(3 + 2 * k, 75 + 4356 * k, 3940, K_COMMAND, 3, k, 0);
        assert(event(3 + 2 * k)[EV_HEADER] == DRAW);
        assert_event(4 + 2 * k, 4015 + 4356 * k, 416, K_COMMAND, 6, k, 30720);
        assert(event(4 + 2 * k)[EV_HEADER] == ENDB);
    }
    assert_event(23, 43635, 1, K_COMMAND, 7, NO_BAND, 0);
    assert_event(24, 43636, 4096, K_MEM_LATENCY, 0, NO_BAND, 0);
    assert_event(25, 47732, 38400, K_MEM_TRANSFER, 0, NO_BAND, 307200);
    timeline_contiguous(words, 26, summary);
    gfx2_free(state);
}

/* FILL, COPY and LINE on two 64 x 64 VRAM surfaces, then END. */
static void transfer_set(DrawSet *draw)
{
    const uint32_t list[] = {FILL << 24 | 33, COPY << 24 | 34, LINE << 24 | 35, 0};
    timeline_plain(draw, list, 4);
    draw_set_surface(draw, 1, TARGET_BASE, SIZE(64, 64), 64, SURFACE_VRAM);
    draw_set_surface(draw, 2, TARGET_BASE + 0x10000, SIZE(64, 64), 64, SURFACE_VRAM);
    const uint32_t fill[16] = {0, 1, 0, 0, 0, 0, SIZE(64, 64), 0x11};
    const uint32_t copy[16] = {1, 2, 0, 0, 0, 0, SIZE(64, 64)};
    const uint32_t line[16] = {0, 2, 0, 0, 0, 0, 0, 9, 0, XY(9, 0)};
    memcpy(draw->slot[33], fill, sizeof fill);
    memcpy(draw->slot[34], copy, sizeof copy);
    memcpy(draw->slot[35], line, sizeof line);
}

/* The working set, then the pending set after COMMIT, then the active set once the frame runs:
 * contiguous each time, ending at COMMIT_COST and then at FRAME_COST. */
static void sums_case(const DrawSet *draw)
{
    uint8_t *state = draw == NULL ? gfx2_machine() : timeline_machine(draw);
    uint32_t summary[8];
    uint32_t count = timeline_all(state, SET_WORKING, words, summary);
    timeline_contiguous(words, count, summary);
    uint32_t working = summary[2];

    assert(gfx2_commit(state) == 0);
    assert(timeline_all(state, SET_PENDING, words, summary) == count);
    timeline_contiguous(words, count, summary);
    assert(summary[2] == gfx2_reg(state, COMMIT_COST) && summary[2] == working);

    gfx2_run_frame(state);
    uint32_t frame[16];
    assert(cons32_gfx_frame(state, frame) == 1 && frame[0] == 1);
    assert(timeline_all(state, SET_ACTIVE, words, summary) == count);
    timeline_contiguous(words, count, summary);
    assert(summary[2] == frame[FRAME_WORD_COST]);
    gfx2_free(state);
}

static void timeline_sums_to_cost(void)
{
    sums_case(NULL);
    timeline_list_e(&set, false);
    sums_case(&set);
    timeline_list_e(&set, true);
    sums_case(&set);
    transfer_set(&set);
    sums_case(&set);
    const uint32_t loop[] = {TL_LOOP3, 0x02000004, TL_ENDL, 0, FENCE, TL_RET};
    timeline_plain(&set, loop, 6);
    sums_case(&set);
}

static void timeline_loop_and_skip(void)
{
    const uint32_t loop[] = {TL_LOOP3, TL_UNI0, 5, TL_ENDL, 0};
    timeline_plain(&set, loop, 5);
    uint8_t *state = timeline_machine(&set);
    uint32_t summary[8];
    assert(timeline_all(state, SET_WORKING, words, summary) == 11 && summary[6] + 3 == 11);
    static const uint32_t indices[] = {0, 0, 1, 3, 1, 3, 1, 3, 4};
    for (uint32_t i = 1; i < 9; i++) {
        assert(event(i)[EV_KIND] == K_COMMAND && event(i)[EV_INDEX] == indices[i]);
    }
    assert(event(2)[EV_HEADER] == TL_UNI0 && event(7)[EV_HEADER] == TL_ENDL);
    gfx2_free(state);

    /* SKIPZ on bit 0 of word 3 of slot 40, a FENCE and END. */
    const uint32_t skip[] = {0x06000028, FENCE, 0};
    timeline_plain(&set, skip, 3);
    state = timeline_machine(&set);
    assert(timeline_all(state, SET_WORKING, words, summary) == 6 && summary[6] + 3 == 6);
    assert_event(1, 64, 2, K_COMMAND, 0, NO_BAND, 0);
    assert_event(2, 66, 0, K_SKIPPED, 1, NO_BAND, 0);
    assert(event(2)[EV_HEADER] == FENCE);
    assert_event(3, 66, 1, K_COMMAND, 2, NO_BAND, 0);
    timeline_contiguous(words, 6, summary);

    gfx2_put_slot(state, 40, 3, 1);
    assert(timeline_all(state, SET_WORKING, words, summary) == 6 && summary[6] + 3 == 6);
    assert_event(2, 66, 1, K_COMMAND, 1, NO_BAND, 0);
    assert(event(2)[EV_HEADER] == FENCE);
    timeline_contiguous(words, 6, summary);
    gfx2_free(state);
}

static void assert_refused(const uint8_t *state, uint32_t code)
{
    uint32_t summary[8];
    memset(summary, 0xaa, sizeof summary);
    for (uint32_t i = 0; i < 16; i++) {
        words[i] = 0x5a5a5a5a;
    }
    assert(timeline_all(state, code, words, summary) == 0);
    const uint32_t zero[8] = {0};
    assert_summary(summary, zero);
    for (uint32_t i = 0; i < 16; i++) {
        assert(words[i] == 0x5a5a5a5a);
    }
}

static void timeline_refused_sets(void)
{
    const uint32_t backward[] = {0x01000002, 0, 0x01000001};
    timeline_plain(&set, backward, 3);
    uint8_t *state = timeline_machine(&set);
    uint32_t summary[8];
    words[0] = 0x5a5a5a5a;
    assert(timeline_all(state, SET_WORKING, words, summary) == 0 && words[0] == 0x5a5a5a5a);
    const uint32_t expected[8] = {2, 2, 0, 0, 0, 0, 0, 0};
    assert_summary(summary, expected);

    assert(gfx2_commit_state(state) == 0);
    assert_refused(state, SET_PENDING);
    assert_refused(state, 9);
    assert_refused(state, 14);
    assert_refused(state, 0);
    gfx2_free(state);

    uint8_t *v1 = calloc(CONS32_DEVICE_BYTES, 1);
    assert(v1 != NULL);
    cons32_devices_reset(v1, CONS32_RAM_BYTES);
    assert_refused(v1, SET_WORKING);
    assert_refused(v1, SET_PENDING);
    assert_refused(v1, SET_ACTIVE);
    free(v1);
}

static void timeline_window(void)
{
    static uint32_t all[EVENTS_MAX * EVENT_WORDS];
    timeline_list_e(&set, false);
    uint8_t *state = timeline_machine(&set);
    uint32_t summary[8];
    assert(timeline_all(state, SET_WORKING, all, summary) == 26);

    uint32_t window[2 * EVENT_WORDS + 1];
    memset(window, 0x5a, sizeof window);
    assert(cons32_gfx_timeline(state, SET_WORKING, 3, window, 2, summary) == 26);
    assert(memcmp(window, all + 3 * EVENT_WORDS, 2 * EVENT_WORDS * 4) == 0);
    assert(window[2 * EVENT_WORDS] == 0x5a5a5a5a);

    memset(window, 0x5a, sizeof window);
    assert(cons32_gfx_timeline(state, SET_WORKING, 25, window, 2, summary) == 26);
    assert(memcmp(window, all + 25 * EVENT_WORDS, EVENT_WORDS * 4) == 0);
    assert(window[EVENT_WORDS] == 0x5a5a5a5a);

    memset(window, 0x5a, sizeof window);
    assert(cons32_gfx_timeline(state, SET_WORKING, 26, window, 2, summary) == 26);
    assert(cons32_gfx_timeline(state, SET_WORKING, 0xffffffff, window, 2, summary) == 26);
    assert(window[0] == 0x5a5a5a5a);
    assert(cons32_gfx_timeline(state, SET_WORKING, 0, NULL, 0, summary) == 26);
    assert(summary[7] == 26 && summary[2] == 86132);
    gfx2_free(state);
}

void test_gfx2_timeline(void)
{
    timeline_zero_set();
    timeline_spec_example();
    timeline_sums_to_cost();
    timeline_loop_and_skip();
    timeline_refused_sets();
    timeline_window();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
