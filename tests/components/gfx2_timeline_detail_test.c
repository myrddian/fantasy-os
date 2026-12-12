/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_timeline_detail_test.h"

#include "../../hardware/devices/gfx2_pp.h"

/* The detail of draws and band stores (rulings F10-F12), and the events without detail (F14). */

#define PROG3 UINT32_C(0x11000220)    /* Three words from slot 32. */
#define PROG36 UINT32_C(0x11000124)   /* Two words from slot 36. */
#define DRAWD40 UINT32_C(0x21000028)  /* DRAWD of the sprite in slot 40. */
#define TEX_AFF GFX2_FETCH(GFX2_FOP_TEX, 0, GFX2_CM_AFF, 0, 0, 0, 0)
#define OUT_R0 GFX2_ALU(GFX2_AOP_OUT, 0, 0, 0)

static uint32_t spans[SPANS_MAX * SPAN_WORDS];
static uint32_t events[EVENTS_MAX * EVENT_WORDS];
static DrawSet set;

static const uint32_t *event_words(uint32_t ordinal)
{
    return events + EVENT_WORDS * ordinal;
}

/* The event list of the working set, which must validate. */
static uint32_t working_events(const uint8_t *state)
{
    uint32_t summary[8];
    uint32_t count = timeline_all(state, SET_WORKING, events, summary);
    assert(count > 0);
    return count;
}

static void detail_spec_draw(void)
{
    timeline_list_e(&set, false);
    uint8_t *state = timeline_machine(&set);
    assert(working_events(state) == 26 && event_words(3)[EV_START] == 75);
    assert(detail_all(state, SET_WORKING, 3, spans) == 7730);
    assert_span(spans, 0, 300, 16, S_SETUP, 0);
    assert_span(spans, 1, 316, 8, S_ROW, PLACE(0, 0));
    assert_span(spans, 2, 324, 2, S_GROUP, PLACE(0, 0));
    assert_span(spans, 161, 642, 2, S_GROUP, PLACE(0, 159));
    assert_span(spans, 162, 644, 8, S_ROW, PLACE(1, 0));
    assert_span(spans, 7729, 16060, 0, S_PAD, 0);
    assert_tiles(spans, 7730, event_words(3));

    assert(detail_all(state, SET_WORKING, 5, spans) == 7730);
    assert(spans[SPAN_WORDS * 1 + SP_PLACE] == PLACE(48, 0));
    assert(spans[SPAN_WORDS * 162 + SP_PLACE] == PLACE(49, 0));
    assert(spans[SPAN_WORDS * 163 + SP_PLACE] == PLACE(49, 0));
    assert(spans[SPAN_WORDS * 164 + SP_PLACE] == PLACE(49, 1));
    gfx2_free(state);
}

/* NOP / NOP, LDI R0, 7 and OUT R0 at slot 32, drawn over 4 x 1 pixels. */
static void detail_pad(void)
{
    static const uint32_t program[6] = {0, 0, 0x00000000, 0x4C080007, 0x00000000, 0x5C000000};
    draw_set_reset(&set);
    draw_set_program(&set, 32, program, 3);
    const uint32_t list[] = {PROG3, BANDS1, 8, DRAW, 0, SIZE(4, 1), ENDB, 0};
    draw_set_list(&set, list, 8);
    uint8_t *state = timeline_machine(&set);
    assert(working_events(state) == 8);
    const uint32_t *draw = event_words(3);
    assert(draw[EV_DURATION] == 4 + 2 + 1);
    uint32_t start = 4 * draw[EV_START];
    assert(detail_all(state, SET_WORKING, 3, spans) == 4);
    assert_span(spans, 0, start, 16, S_SETUP, 0);
    assert_span(spans, 1, start + 16, 8, S_ROW, PLACE(0, 0));
    assert_span(spans, 2, start + 24, 3, S_GROUP, PLACE(0, 0));
    assert_span(spans, 3, start + 27, 1, S_PAD, 0);
    assert(start + 28 == 4 * (draw[EV_START] + 7));
    gfx2_free(state);
}

/* Every span of kind kind in every DRAW event of the working set lasts duration. */
static void assert_draw_spans(const uint8_t *state, uint32_t kind, uint32_t duration)
{
    uint32_t count = working_events(state);
    uint32_t draws = 0;
    for (uint32_t e = 0; e < count; e++) {
        if (event_words(e)[EV_HEADER] != DRAW) {
            continue;
        }
        uint32_t total = detail_all(state, SET_WORKING, e, spans);
        uint32_t seen = 0;
        for (uint32_t i = 0; i < total; i++) {
            if (spans[SPAN_WORDS * i + SP_KIND] == kind) {
                assert(spans[SPAN_WORDS * i + SP_DURATION] == duration);
                seen++;
            }
        }
        assert(seen > 0);
        assert_tiles(spans, total, event_words(e));
        draws++;
    }
    assert(draws > 0);
}

static void detail_row_table_and_affine(void)
{
    timeline_list_e(&set, true);
    uint8_t *state = timeline_machine(&set);
    assert_draw_spans(state, S_ROW, 12);
    gfx2_free(state);

    /* TEX R0, S0 in AFF / NOP, then NOP / OUT R0, with S0 an 8 x 8 8 bpp input surface. */
    const uint32_t program[4] = {TEX_AFF, 0, 0, OUT_R0};
    draw_set_reset(&set);
    draw_set_surface(&set, 2, 0, SIZE(8, 8), 8, SURFACE_INPUT);
    draw_set_program(&set, 36, program, 2);
    const uint32_t list[] = {SURF(0, 2), PROG36, BANDS1, 8, DRAW, 0, SIZE(16, 8), ENDB, 0};
    draw_set_list(&set, list, 9);
    state = timeline_machine(&set);
    assert_draw_spans(state, S_GROUP, 4);
    gfx2_free(state);
}

static void detail_band_store(void)
{
    timeline_list_e(&set, false);
    uint8_t *state = timeline_machine(&set);
    assert(working_events(state) == 26);
    assert(detail_all(state, SET_WORKING, 4, spans) == 49);
    assert_span(spans, 0, 16060, 128, S_SETUP, 0);
    for (uint32_t r = 0; r < 48; r++) {
        assert_span(spans, 1 + r, 16188 + 32 * r, 32, S_ROW, PLACE(r, 0));
    }
    assert(16188 + 32 * 48 == 17724 && 17724 == 4 * 4431);
    assert_tiles(spans, 49, event_words(4));
    gfx2_free(state);

    /* 640 x 100 in bands of 48: the last band stores rows 96 to 99. */
    draw_set_reset(&set);
    draw_set_surface(&set, 1, TARGET_BASE, SIZE(640, 100), 640, SURFACE_VRAM);
    const uint32_t list[] = {PROG_BACKDROP, BANDS1, 48, DRAW, 0, SIZE(640, 100), ENDB, 0};
    draw_set_list(&set, list, 8);
    state = timeline_machine(&set);
    assert(working_events(state) == 12 && event_words(8)[EV_HEADER] == ENDB);
    assert(detail_all(state, SET_WORKING, 8, spans) == 5);
    uint32_t start = 4 * event_words(8)[EV_START];
    assert_span(spans, 0, start, 128, S_SETUP, 0);
    for (uint32_t r = 0; r < 4; r++) {
        assert_span(spans, 1 + r, start + 128 + 32 * r, 32, S_ROW, PLACE(96 + r, 0));
    }
    assert_tiles(spans, 5, event_words(8));
    gfx2_free(state);
}

/* The draw event 3 has the SETUP span only: 16 quarter edges, the whole of its 4 edges. */
static void assert_setup_only(const DrawSet *draw)
{
    uint8_t *state = timeline_machine(draw);
    assert(working_events(state) == 8 && event_words(3)[EV_DURATION] == 4);
    memset(spans, 0x5a, 3 * SPAN_WORDS * 4);
    assert(detail_all(state, SET_WORKING, 3, spans) == 1);
    assert_span(spans, 0, 4 * event_words(3)[EV_START], 16, S_SETUP, 0);
    assert(spans[SPAN_WORDS] == 0x5a5a5a5a);
    assert(event_words(3)[EV_SPANS] == 1);
    gfx2_free(state);
}

static void assert_no_detail(const uint8_t *state, uint32_t set_code, uint32_t event)
{
    spans[0] = 0x5a5a5a5a;
    assert(detail_all(state, set_code, event, spans) == 0);
    assert(spans[0] == 0x5a5a5a5a);
}

static void detail_empty_cases(void)
{
    draw_set_reset(&set);
    const uint32_t disabled[] = {PROG_BACKDROP, BANDS1, 8, DRAWD40, ENDB, 0};
    draw_set_list(&set, disabled, 6);
    assert_setup_only(&set);
    const uint32_t clipped[] = {PROG_BACKDROP, BANDS1, 8, DRAW, XY(100, 0), SIZE(4, 4), ENDB, 0};
    draw_set_list(&set, clipped, 8);
    assert_setup_only(&set);

    timeline_list_e(&set, false);
    uint8_t *state = timeline_machine(&set);
    static const uint32_t none[] = {0, 1, 2, 23, 24, 25, 26, 27, 0xffffffff};
    for (uint32_t i = 0; i < sizeof none / sizeof none[0]; i++) {
        assert_no_detail(state, SET_WORKING, none[i]);
    }
    assert_no_detail(state, SET_PENDING, 3);
    assert_no_detail(state, 9, 3);
    gfx2_free(state);

    const uint32_t uni[] = {TL_UNI0, 5, 0};
    timeline_plain(&set, uni, 3);
    state = timeline_machine(&set);
    assert(working_events(state) == 5);
    assert_no_detail(state, SET_WORKING, 1);
    assert_no_detail(state, SET_WORKING, 2);
    gfx2_free(state);

    const uint32_t skip[] = {0x06000028, FENCE, 0};
    timeline_plain(&set, skip, 3);
    state = timeline_machine(&set);
    assert(working_events(state) == 6 && event_words(2)[EV_KIND] == K_SKIPPED);
    for (uint32_t e = 0; e < 6; e++) {
        assert_no_detail(state, SET_WORKING, e);
    }
    gfx2_free(state);

    const uint32_t backward[] = {0x01000002, 0, 0x01000001};
    timeline_plain(&set, backward, 3);
    state = timeline_machine(&set);
    assert_no_detail(state, SET_WORKING, 1);
    gfx2_free(state);

    uint8_t *v1 = calloc(CONS32_DEVICE_BYTES, 1);
    assert(v1 != NULL);
    cons32_devices_reset(v1, CONS32_RAM_BYTES);
    assert_no_detail(v1, SET_WORKING, 1);
    assert_no_detail(v1, SET_ACTIVE, 1);
    free(v1);
}

void test_gfx2_timeline_detail(void)
{
    detail_spec_draw();
    detail_pad();
    detail_row_table_and_affine();
    detail_band_store();
    detail_empty_cases();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
