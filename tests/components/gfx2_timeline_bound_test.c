/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_timeline_detail_test.h"

#include "../../hardware/devices/gfx2_timeline.h"
#include "../../hardware/devices/gfx2_transfer.h"

/* The detail of transfers by term (ruling F13), the tiling of every event by its spans, and the
 * window contract (ruling F15). */

#define TRANSFER_OUTPUT UINT32_C(0x40000) /* The largest band buffer: 256 KiB. */

static uint32_t spans[SPANS_MAX * SPAN_WORDS];
static uint32_t other[SPANS_MAX * SPAN_WORDS];
static uint32_t events[EVENTS_MAX * EVENT_WORDS];
static DrawSet set;

static const uint32_t *event_words(uint32_t ordinal)
{
    return events + EVENT_WORDS * ordinal;
}

/* FILL, LINE and LINE of slots 33-35 over one 64 x 64 VRAM surface, then END. */
static uint8_t *transfer_machine(const uint32_t *fill, const uint32_t *line, const uint32_t *miss)
{
    const uint32_t list[] = {FILL << 24 | 33, LINE << 24 | 34, LINE << 24 | 35, 0};
    timeline_plain(&set, list, 4);
    draw_set_surface(&set, 1, TARGET_BASE, SIZE(64, 64), 64, SURFACE_VRAM);
    memcpy(set.slot[33], fill, 4 * GFX2_SLOT_WORDS);
    memcpy(set.slot[34], line, 4 * GFX2_SLOT_WORDS);
    memcpy(set.slot[35], miss, 4 * GFX2_SLOT_WORDS);
    uint8_t *state = timeline_machine(&set);
    uint32_t summary[8];
    assert(timeline_all(state, SET_WORKING, events, summary) == 7);
    return state;
}

static void detail_transfers(void)
{
    const uint32_t fill[16] = {0, 1, 0, 0, 0, 0, SIZE(8, 4), 0x11};
    const uint32_t line[16] = {0, 1, 0, XY(60, 0), 0, 0, 0, 9, 0, XY(70, 0)};
    const uint32_t miss[16] = {0, 1, 0, XY(100, 100), 0, 0, 0, 9, 0, XY(110, 100)};
    uint8_t *state = transfer_machine(fill, line, miss);
    assert(event_words(1)[EV_DURATION] == 97 && event_words(1)[EV_START] == 64);
    assert(detail_all(state, SET_WORKING, 1, spans) == 4);
    assert_span(spans, 0, 256, 4, S_DECODE, 0);
    assert_span(spans, 1, 260, 128, S_SETUP, 0);
    assert_span(spans, 2, 388, 128, S_ROWS, 0);
    assert_span(spans, 3, 516, 128, S_MOVE, 0);

    Gfx2Cp cp;
    gfx2_cp_reset(&cp, gfx2_timeline_set(state, SET_WORKING));
    Gfx2Transfer transfer;
    assert(gfx2_transfer_resolve(&cp, LINE, 34, &transfer) == 0);
    VideoLineCount count = video_blit_line_walk(&transfer.blit, NULL);
    assert(count.drawn == 4 && count.undrawn == 7);
    uint32_t start = 4 * event_words(2)[EV_START];
    assert(detail_all(state, SET_WORKING, 2, spans) == 4);
    assert_span(spans, 0, start, 4, S_DECODE, 0);
    assert_span(spans, 1, start + 4, 4 * 32, S_SETUP, 0);
    assert_span(spans, 2, start + 132, 4 * count.undrawn, S_STEPS, 0);
    assert_span(spans, 3, start + 132 + 4 * count.undrawn, 4 * 2 * count.drawn, S_MOVE, 0);
    assert_tiles(spans, 4, event_words(2));

    assert(event_words(3)[EV_DURATION] == 1);
    assert(detail_all(state, SET_WORKING, 3, spans) == 1);
    assert_span(spans, 0, 4 * event_words(3)[EV_START], 4, S_DECODE, 0);
    gfx2_free(state);

    const uint32_t outside[16] = {0, 1, 0, XY(100, 100), 0, 0, SIZE(8, 4), 0x11};
    state = transfer_machine(outside, line, miss);
    assert(event_words(1)[EV_DURATION] == 1);
    assert(detail_all(state, SET_WORKING, 1, spans) == 1);
    assert_span(spans, 0, 256, 4, S_DECODE, 0);
    gfx2_free(state);
}

/* Every event of the set: word 7 is the detail call's count, and the spans tile the event. */
static void tiles_case(const DrawSet *draw)
{
    uint8_t *state = draw == NULL ? gfx2_machine() : timeline_machine(draw);
    uint32_t summary[8];
    uint32_t count = timeline_all(state, SET_WORKING, events, summary);
    assert(count >= 4);
    uint32_t detailed = 0;
    for (uint32_t e = 0; e < count; e++) {
        uint32_t total = detail_all(state, SET_WORKING, e, spans);
        assert(total == event_words(e)[EV_SPANS]);
        if (total > 0) {
            assert_tiles(spans, total, event_words(e));
            detailed++;
        }
    }
    assert(draw != NULL || detailed == 0);
    gfx2_free(state);
}

static void detail_tiles_its_event(void)
{
    tiles_case(NULL);
    timeline_list_e(&set, false);
    tiles_case(&set);
    timeline_list_e(&set, true);
    tiles_case(&set);
    timeline_transfer_set(&set);
    tiles_case(&set);
    const uint32_t loop[] = {TL_LOOP3, 0x02000004, TL_ENDL, 0, FENCE, TL_RET};
    timeline_plain(&set, loop, 6);
    tiles_case(&set);
}

/* A window of two spans at first, out of a capacity of 8, matches the full read and leaves the
 * guard words after them alone. */
static void assert_window(uint32_t total, uint32_t first, const uint32_t *full,
                          uint32_t written)
{
    assert(written == total);
    assert(memcmp(other, full + SPAN_WORDS * first, 2 * SPAN_WORDS * 4) == 0);
    for (uint32_t i = 2 * SPAN_WORDS; i < 8 * SPAN_WORDS + 4; i++) {
        assert(other[i] == 0x5a5a5a5a);
    }
}

/* A 1,024 x 1,024 draw is the bound of ruling F15. No machine's band buffer holds a band of
 * 1,024 rows that wide, so the event is built by hand: an open band of 1,024 rows over a
 * 1,024 x 1,024 target and the backdrop program. */
static void bound_by_hand(void)
{
    draw_set_reset(&set);
    draw_set_surface(&set, 1, TARGET_BASE, SIZE(1024, 1024), 1024, SURFACE_VRAM);
    const uint32_t list[] = {DRAW, 0, SIZE(1024, 1024), 0};
    draw_set_list(&set, list, 4);
    Gfx2TimelineEvent event = {.ordinal = 3, .start = 75, .kind = GFX2_TL_COMMAND, .header = DRAW};
    gfx2_cp_reset(&event.before, draw_set_bytes(&set));
    event.before.program = (Gfx2Program){32, 2, 1};
    event.before.band = (Gfx2Band){.target = 1, .height = 1024, .count = 1, .open = true};
    assert(gfx2_timeline_span_count(&event) == SPANS_MAX);
    assert(gfx2_timeline_spans(&event, 0, spans, SPANS_MAX) == SPANS_MAX);
    memset(other, 0x5a, 9 * SPAN_WORDS * 4);
    uint32_t written = gfx2_timeline_spans(&event, SPANS_MAX - 2, other, 8);
    assert_window(SPANS_MAX, SPANS_MAX - 2, spans, written);
    assert_span(spans, SPANS_MAX - 1, 4 * (75 + 4 + 1024 * 2 + 2 * 256 * 1024 / 4), 0, S_PAD, 0);
}

/* The largest draw a machine runs: 256 x 1,024 rows in one band of the 256 KiB buffer. */
static void bound_on_machine(void)
{
    draw_set_reset(&set);
    draw_set_surface(&set, 1, TARGET_BASE, SIZE(256, 1024), 256, SURFACE_VRAM);
    const uint32_t list[] = {PROG_BACKDROP, BANDS1, 1024, DRAW, 0, SIZE(256, 1024), ENDB, 0};
    draw_set_list(&set, list, 8);
    uint8_t *state = gfx2_machine_sized(GFX2_MIN_INPUT, GFX2_MIN_MAP, TRANSFER_OUTPUT,
                                        GFX2_MIN_VRAM);
    draw_set_put(&set, state);
    uint32_t bytes = cons32_devices_bytes(CONS32_GRAPHICS_V2, GFX2_MIN_INPUT, GFX2_MIN_MAP,
                                          TRANSFER_OUTPUT, GFX2_MIN_VRAM);
    uint8_t *copy = malloc(bytes);
    assert(copy != NULL);
    memcpy(copy, state, bytes);

    uint32_t total = 2 + 1024 * (1 + 64);
    assert(detail_all(state, SET_WORKING, 3, spans) == total);
    memset(other, 0x5a, 9 * SPAN_WORDS * 4);
    uint32_t written = cons32_gfx_timeline_detail(state, SET_WORKING, 3, total - 2, other, 8);
    assert_window(total, total - 2, spans, written);
    memset(other, 0x5a, 9 * SPAN_WORDS * 4);
    assert(cons32_gfx_timeline_detail(state, SET_WORKING, 3, total, other, 8) == total);
    assert(cons32_gfx_timeline_detail(state, SET_WORKING, 3, 0xffffffff, other, 8) == total);
    assert(cons32_gfx_timeline_detail(state, SET_WORKING, 3, 0, NULL, 0) == total);
    assert(other[0] == 0x5a5a5a5a);
    assert(memcmp(state, copy, bytes) == 0);
    free(copy);
    gfx2_free(state);
}

static void detail_window_is_bounded(void)
{
    bound_by_hand();
    bound_on_machine();
}

void test_gfx2_timeline_bound(void)
{
    detail_transfers();
    detail_tiles_its_event();
    detail_window_is_bounded();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
