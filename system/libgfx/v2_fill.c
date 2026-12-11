/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* Filled drawing under the V2 driver (spec/abi/libgfx-v3.md#the-calls-under-the-v2-driver):
 * every fill, pixel, line of a row or a column, rectangle outline and band span is a FILL
 * transfer in the session's logic mode. The shared code has clipped each box to the session
 * clip already, so the boxes go to the raster surface itself, slot 1, and the device draws V1's
 * pixels. gfx2_window serves the calls whose clipping the device must do: lines and expands. */

#define OUTLINE_BOXES 4u

static Gfx2Transfer fill_transfer(const GfxBox *box, uint32_t color)
{
    Gfx2Transfer fill = {GFX2_OP_FILL, 0, GFX2_SLOT_RASTER, 0, CONS32_PACK_XY(box->left, box->top),
                         CONS32_PACK_XY(box->right - box->left, box->bottom - box->top), color,
                         gfx_state.logic, 0};
    return fill;
}

/* Records the boxes together or not at all, so that a batch that fills up between them cannot
 * leave part of a call in one frame and draw it again, under XOR, in the next. */
static Cons32DeviceStatus fill_boxes(const GfxBox *boxes, uint32_t count, uint32_t color,
                                     bool sleeps)
{
    Gfx2Transfer fills[OUTLINE_BOXES];
    uint32_t cost = 0;

    for (uint32_t i = 0; i < count; i++) {
        fills[i] = fill_transfer(&boxes[i], color);
        cost += gfx2_charge(&fills[i]);
    }
    Cons32DeviceStatus status = gfx2_reserve(count, cost, sleeps);
    for (uint32_t i = 0; status == CONS32_DEVICE_OK && i < count; i++) {
        gfx2_append(&fills[i]);
    }
    return status;
}

/* The outline as V1 draws it, each perimeter pixel once: the top and the bottom row, then the
 * left and the right column between them. A rectangle one row high has no second row and one a
 * column wide no second column. Each piece is kept where the clip keeps it. */
static uint32_t outline(const GfxBox *o, const GfxBox *clip, GfxBox *kept)
{
    GfxBox pieces[OUTLINE_BOXES] = {
        {o->left, o->top, o->right, o->top + 1},
        {o->left, o->bottom - 1, o->right, o->bottom},
        {o->left, o->top + 1, o->left + 1, o->bottom - 1},
        {o->right - 1, o->top + 1, o->right, o->bottom - 1},
    };
    uint32_t count = 0;

    for (uint32_t i = 0; i < OUTLINE_BOXES; i++) {
        bool repeated = (i == 1u && o->bottom - 1 == o->top) ||
                        (i == 3u && o->right - 1 == o->left);
        GfxBox piece = gfx_intersect(&pieces[i], clip);
        if (!repeated && !gfx_empty(&piece)) {
            kept[count++] = piece;
        }
    }
    return count;
}

static Cons32DeviceStatus draw(uint32_t kind, const GfxBox *original, const GfxBox *clipped,
                               uint32_t color, bool sleeps)
{
    GfxBox boxes[OUTLINE_BOXES];
    uint32_t count = 1;

    boxes[0] = *clipped;
    if (kind == GFX_RECT) {
        count = outline(original, clipped, boxes);
    }
    return count == 0 ? CONS32_DEVICE_OK : fill_boxes(boxes, count, color, sleeps);
}

Cons32DeviceStatus gfx2_fill(const GfxBox *clipped, uint32_t color)
{
    return fill_boxes(clipped, 1, color, true);
}

/* gfx_fill_begin and gfx_rect_begin never sleep. The call is recorded at once when the batch has
 * room. Otherwise it is an operation whose steps try again (v2_step.c). */
Cons32DeviceStatus gfx2_rectangle_begin(uint32_t kind, const GfxBox *original,
                                        const GfxBox *clipped, uint32_t color)
{
    gfx_job_begin(GFX_DRAW2);
    gfx_state.job.phase = kind;
    gfx_state.job.bounds = *clipped;
    gfx_state.job.original = *original;
    gfx_state.job.color = color;
    return gfx2_draw_start();
}

Cons32DeviceStatus gfx2_raster_step(void)
{
    const GfxJob *job = &gfx_state.job;

    return draw(job->phase, &job->original, &job->bounds, job->color, false);
}

/* What a walk of the bands does with each span: counts it and its cost, appends it to a batch
 * that has room for the whole call, or records it, which may wait. */
typedef struct {
    bool append;
    uint32_t count, cost;
} BandWalk;

static Cons32DeviceStatus span_draw(const GfxBox *span, uint32_t color, BandWalk *walk)
{
    Gfx2Transfer fill = fill_transfer(span, color);

    if (walk == NULL) {
        return gfx2_record(&fill);
    }
    if (walk->append) {
        gfx2_append(&fill);
    }
    walk->count++;
    walk->cost += gfx2_charge(&fill);
    return CONS32_DEVICE_OK;
}

/* One band's row spans, by V1's arithmetic (spans.c): edges in 24.8 fixed point, rounded at the
 * half, and each span kept inside the session clip. */
static Cons32DeviceStatus band_spans(const Cons32GfxBand *band, BandWalk *walk)
{
    const GfxBox *clip = &gfx_state.clip;
    int32_t y = band->y > clip->top ? band->y : clip->top;
    int32_t end = band->y + (int32_t)band->height;
    end = end > clip->bottom ? clip->bottom : end;
    if (y >= end) {
        return CONS32_DEVICE_OK;
    }

    int32_t left = band->left + (y - band->y) * band->left_step + 127;
    int32_t right = band->right + (y - band->y) * band->right_step + 127;
    for (; y < end; y++) {
        GfxBox span = {left >> 8, y, right >> 8, y + 1};
        span.left = span.left < clip->left ? clip->left : span.left;
        span.right = span.right > clip->right ? clip->right : span.right;
        if (span.left < span.right) {
            Cons32DeviceStatus status = span_draw(&span, band->color, walk);
            if (status != CONS32_DEVICE_OK) {
                return status;
            }
        }
        left += band->left_step;
        right += band->right_step;
    }
    return CONS32_DEVICE_OK;
}

static Cons32DeviceStatus bands_walk(const Cons32GfxBand *bands, uint32_t count, BandWalk *walk)
{
    Cons32DeviceStatus status = CONS32_DEVICE_OK;

    for (uint32_t i = 0; i < count && status == CONS32_DEVICE_OK; i++) {
        status = band_spans(bands + i, walk);
    }
    return status;
}

/* A caller that can sleep records span by span, and a full batch becomes a frame on the way.
 * With interrupts off the call cannot wait, so all its spans are reserved first: it records
 * every span or, busy, none of them (ruling G13). */
Cons32DeviceStatus gfx2_bands(const Cons32GfxBand *bands, uint32_t count)
{
    BandWalk walk = {false, 0, 0};

    if (__builtin_rdctx(7) != 0) {
        return bands_walk(bands, count, NULL);
    }
    (void)bands_walk(bands, count, &walk);
    if (walk.count == 0) {
        return CONS32_DEVICE_OK;
    }
    Cons32DeviceStatus status = gfx2_reserve(walk.count, walk.cost, false);
    if (status == CONS32_DEVICE_OK) {
        walk.append = true;
        status = bands_walk(bands, count, &walk);
    }
    return status;
}

/* The clip as a surface of the raster back page: BASE its first byte in the page, and the
 * clip's width and height (libgfx-v3-frames.md#building-the-owner-part). Coordinates relative to
 * it are clipped by the device as V1 clips them. */
GfxSurface gfx2_window_surface(const GfxBox *clip)
{
    GfxSurface window = {
        (uint32_t)clip->top * gfx_state.width + (uint32_t)clip->left, gfx_state.width,
        (uint32_t)(clip->right - clip->left), (uint32_t)(clip->bottom - clip->top), true};

    return window;
}

/* The window's slot in the open batch, slot 1 for the whole page, or 0 when the batch has no
 * surface slot left. */
uint32_t gfx2_window(const GfxBox *clip)
{
    GfxSurface window = gfx2_window_surface(clip);

    return gfx2_surface(&window, GFX2_FORMAT_8BPP);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
