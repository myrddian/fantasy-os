/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_timeline.h"

#include "gfx2_pp.h"
#include "gfx2_transfer.h"

#include <stddef.h>

/* Level 2 of the frame timeline (rulings F10-F15): the detail of one event, in quarter edges, one
 * PP cycle each. This file restates the draw, band-store and transfer cost formulas term by term;
 * the timeline tests pin every event's spans to the walker's own charge. Each event shape is
 * reduced once to a few parameters, from which any span is computed by its index alone. */

#define QUARTERS UINT32_C(4) /* Quarter edges per edge: PP_CYCLES_PER_EDGE. */
#define DRAW_BASE UINT32_C(4)
#define DRAW_ROW_EDGES UINT32_C(2)
#define GROUP_PIXELS 4
#define BAND_STORE_BASE UINT32_C(32)
#define BAND_ROW_EDGES UINT32_C(8)
#define TRANSFER_DECODE UINT32_C(1)
#define BLIT_SETUP UINT32_C(32)
#define BLIT_ROW_EDGES UINT32_C(8)
#define TERMS 4

enum shape { SHAPE_NONE, SHAPE_DRAW, SHAPE_STORE, SHAPE_TERMS };

/* An event's detail. A draw: SETUP, then per row a ROW span and G GROUP spans, then PAD. A band
 * store: SETUP, then a ROW span per row. A transfer: its terms in order. Durations are in
 * quarter edges; top and left are the first target row and pixel group. */
typedef struct {
    enum shape shape;
    uint32_t base, count;
    uint32_t setup, rows, groups, row, group, pad, top, left;
    uint32_t kind[TERMS], term[TERMS];
} Detail;

/* SETUP only for an empty or disabled draw, else 2 + R x (1 + G) spans (ruling F11). The group
 * cycles round up to whole edges once per draw, and the pad is that round-up. R is at most
 * 1,024 and G at most 256, so the cycle product fits 64 bits and every span count 32 bits. */
static void draw_detail(const Gfx2Cp *cp, const Gfx2Rect *rect, Detail *detail)
{
    detail->shape = SHAPE_DRAW;
    detail->setup = QUARTERS * DRAW_BASE;
    detail->count = 1;
    if (rect->x0 >= rect->x1 || rect->y0 >= rect->y1) {
        return;
    }
    detail->rows = (uint32_t)(rect->y1 - rect->y0);
    detail->left = (uint32_t)rect->x0 / GROUP_PIXELS;
    detail->groups = (uint32_t)(rect->x1 - 1) / GROUP_PIXELS - detail->left + 1;
    detail->top = (uint32_t)rect->y0;
    detail->row = QUARTERS * (DRAW_ROW_EDGES + (cp->rowtab.enabled ? 1u : 0u));
    detail->group = cp->program.count * cp->program.charge;
    uint64_t cycles = (uint64_t)detail->group * detail->groups * detail->rows;
    detail->pad = (uint32_t)((QUARTERS - cycles % QUARTERS) % QUARTERS);
    detail->count = 2 + detail->rows * (1 + detail->groups);
}

/* DRAW and DRAWD clip on a copy of the state before the event, as their handlers did. The set
 * validated, so neither can refuse; a refusal leaves no detail. */
static void dispatch_detail(const Gfx2TimelineEvent *event, Detail *detail)
{
    Gfx2Cp cp = event->before;
    Gfx2Rect rect;
    uint32_t code;
    if (GFX2_OPCODE(event->header) == GFX2_OP_DRAW) {
        uint32_t args[2] = {gfx2_list_word(cp.set, event->index + 1),
                            gfx2_list_word(cp.set, event->index + 2)};
        code = gfx2_draw_rect(&cp, args, &rect);
    } else {
        bool enabled;
        code = gfx2_draw_sprite(&cp, GFX2_IMM(event->header), &rect, &enabled);
    }
    if (code == GFX2_VALID) {
        draw_detail(&cp, &rect, detail);
    }
}

/* SETUP and one ROW span per stored row of the band open before ENDB (ruling F12). */
static void store_detail(const Gfx2Cp *cp, Detail *detail)
{
    detail->shape = SHAPE_STORE;
    detail->setup = QUARTERS * BAND_STORE_BASE;
    detail->rows = gfx2_band_rows(cp);
    detail->top = gfx2_band_top(cp);
    detail->row = QUARTERS * BAND_ROW_EDGES;
    detail->count = 1 + detail->rows;
}

/* DECODE, then the Blitter's terms when its cost is not 0: SETUP, the middle term and MOVE, the
 * transfers, which is what V1's cost leaves after the other two (ruling F13). */
static void terms_detail(uint32_t cost, uint32_t kind, uint32_t middle, Detail *detail)
{
    detail->shape = SHAPE_TERMS;
    detail->kind[0] = GFX2_TL_DECODE;
    detail->term[0] = QUARTERS * TRANSFER_DECODE;
    detail->count = 1;
    if (cost == 0) {
        return;
    }
    detail->kind[1] = GFX2_TL_SETUP;
    detail->term[1] = QUARTERS * BLIT_SETUP;
    detail->kind[2] = kind;
    detail->term[2] = QUARTERS * middle;
    detail->kind[3] = GFX2_TL_MOVE;
    detail->term[3] = QUARTERS * (cost - BLIT_SETUP - middle);
    detail->count = TERMS;
}

/* A rectangle's middle term is 8 edges a row. */
static void rectangle_detail(const VideoBlit *blit, Detail *detail)
{
    terms_detail(video_blit_cost(blit), GFX2_TL_ROWS, BLIT_ROW_EDGES * blit->height, detail);
}

/* A line's middle term is one edge per undrawn step. */
static void line_detail(const VideoBlit *blit, Detail *detail)
{
    VideoLineCount count = video_blit_line_walk(blit, NULL);
    terms_detail(video_blit_cost(blit), GFX2_TL_STEPS, count.undrawn, detail);
}

static void transfer_detail(const Gfx2TimelineEvent *event, Detail *detail)
{
    Gfx2Transfer transfer;
    uint32_t opcode = GFX2_OPCODE(event->header);
    if (gfx2_transfer_resolve(&event->before, opcode, GFX2_IMM(event->header), &transfer) !=
        GFX2_VALID) {
        return;
    }
    if (opcode == GFX2_OP_LINE) {
        line_detail(&transfer.blit, detail);
    } else {
        rectangle_detail(&transfer.blit, detail);
    }
}

/* Flow, state, BANDS, FENCE, SIGNAL, skipped commands and the frame spans have none (F14). */
static void detail_of(const Gfx2TimelineEvent *event, Detail *detail)
{
    *detail = (Detail){.shape = SHAPE_NONE, .base = QUARTERS * event->start};
    if (event->kind != GFX2_TL_COMMAND) {
        return;
    }
    uint32_t opcode = GFX2_OPCODE(event->header);
    if (opcode == GFX2_OP_DRAW || opcode == GFX2_OP_DRAWD) {
        dispatch_detail(event, detail);
    } else if (opcode == GFX2_OP_ENDB) {
        store_detail(&event->before, detail);
    } else if (opcode >= GFX2_OP_LOAD && opcode <= GFX2_OP_LINE) {
        transfer_detail(event, detail);
    }
}

static void span_put(uint32_t *span, uint32_t start, uint32_t duration, uint32_t kind,
                     uint32_t place)
{
    span[GFX2_TL_SPAN_START] = start;
    span[GFX2_TL_SPAN_DURATION] = duration;
    span[GFX2_TL_SPAN_KIND] = kind;
    span[GFX2_TL_SPAN_PLACE] = place;
}

/* Span index of a draw: row (index - 1) / (1 + G), then its ROW or one of its groups. Every
 * start is below 4 x FRAME_COST_MAX, so 32 bits hold it. */
static void draw_span(const Detail *detail, uint32_t index, uint32_t *span)
{
    uint32_t stride = detail->row + detail->groups * detail->group;
    uint32_t body = detail->base + detail->setup;
    if (index == 0) {
        span_put(span, detail->base, detail->setup, GFX2_TL_SETUP, 0);
        return;
    }
    if (index == detail->count - 1) {
        span_put(span, body + detail->rows * stride, detail->pad, GFX2_TL_PAD, 0);
        return;
    }
    uint32_t row = (index - 1) / (1 + detail->groups);
    uint32_t column = (index - 1) % (1 + detail->groups);
    uint32_t start = body + row * stride;
    uint32_t place = (detail->top + row) << 16;
    if (column == 0) {
        span_put(span, start, detail->row, GFX2_TL_ROW, place);
        return;
    }
    uint32_t group = column - 1;
    span_put(span, start + detail->row + group * detail->group, detail->group, GFX2_TL_GROUP,
             place | (detail->left + group));
}

static void store_span(const Detail *detail, uint32_t index, uint32_t *span)
{
    if (index == 0) {
        span_put(span, detail->base, detail->setup, GFX2_TL_SETUP, 0);
        return;
    }
    uint32_t row = index - 1;
    uint32_t start = detail->base + detail->setup + row * detail->row;
    span_put(span, start, detail->row, GFX2_TL_ROW, (detail->top + row) << 16);
}

static void terms_span(const Detail *detail, uint32_t index, uint32_t *span)
{
    uint32_t start = detail->base;
    for (uint32_t i = 0; i < index; i++) {
        start += detail->term[i];
    }
    span_put(span, start, detail->term[index], detail->kind[index], 0);
}

static void span_at(const Detail *detail, uint32_t index, uint32_t *span)
{
    switch (detail->shape) {
    case SHAPE_DRAW:
        draw_span(detail, index, span);
        break;
    case SHAPE_STORE:
        store_span(detail, index, span);
        break;
    default:
        terms_span(detail, index, span);
        break;
    }
}

uint32_t gfx2_timeline_span_count(const Gfx2TimelineEvent *event)
{
    Detail detail;
    detail_of(event, &detail);
    return detail.count;
}

uint32_t gfx2_timeline_spans(const Gfx2TimelineEvent *event, uint32_t first, uint32_t *words,
                             uint32_t capacity)
{
    Detail detail;
    detail_of(event, &detail);
    if (first >= detail.count) {
        return detail.count;
    }
    uint32_t written = detail.count - first < capacity ? detail.count - first : capacity;
    for (uint32_t i = 0; i < written; i++) {
        span_at(&detail, first + i, words + CONS32_GFX_TIMELINE_SPAN_WORDS * i);
    }
    return detail.count;
}

uint32_t cons32_gfx_timeline_detail(const uint8_t *state, uint32_t set, uint32_t event,
                                    uint32_t first, uint32_t *words, uint32_t capacity)
{
    Gfx2TimelineEvent found;
    if (!gfx2_timeline_seek(state, gfx2_timeline_set(state, set), event, &found)) {
        return 0;
    }
    return gfx2_timeline_spans(&found, first, words, words == NULL ? 0 : capacity);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
