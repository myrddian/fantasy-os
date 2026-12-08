/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <cons32_block.h>

/* The pane backend's text (spec/abi/libgfx-v2.md). The result is the hardware paths': an opaque
 * background, then the glyph's set bits in the foreground, both in the session's logic mode. In
 * replace each glyph is one MOVER, or MOVEK when transparent, of its clipped part from a heap
 * atlas (pane_atlas.c). In a logic mode, or without heap for an atlas, each glyph row is spread
 * into word masks and written a word at a time. gfx_text_begin's job holds the call: original is
 * the text box, bounds the clipped box, color the foreground, background the background or
 * CONS32_GFX_TRANSPARENT, atlas the slot and index the next glyph. */

/* Word w with value v written through logic mode `mode` in the byte lanes that m sets. A macro,
 * since a call for every word of a glyph would cost more than the word's work. */
#define COMBINE(mode, w, v, m)                                                                   \
    ((mode) == CONS32_GFX_XOR   ? (w) ^ ((v) & (m))                                              \
     : (mode) == CONS32_GFX_AND ? (w) & ((v) | ~(m))                                             \
     : (mode) == CONS32_GFX_OR  ? (w) | ((v) & (m))                                              \
                                : (w) ^ (((w) ^ (v)) & (m)))

/* A row's two masks as the three words they cover at byte offset o. */
static void spread(const uint32_t *m, uint32_t o, uint32_t out[3])
{
    if (o == 0) {
        out[0] = m[0];
        out[1] = m[1];
        out[2] = 0;
        return;
    }
    uint32_t s = 8u * o;
    out[0] = m[0] << s;
    out[1] = (m[1] << s) | (m[0] >> (32u - s));
    out[2] = m[1] >> (32u - s);
}

/* A glyph from Font RAM rows: the clip's columns as a lane mask, each row spread over the words
 * it meets at any byte offset. Only words with a covered lane are read or written, and each lies
 * in the surface, whose rows are whole words. */
static void glyph_masked(const GfxJob *job, uint32_t font, uint32_t address, uint32_t rows,
                         uint32_t columns)
{
    const uint32_t *table = gfx_pane_row_masks();
    uint32_t mode = gfx_state.logic;
    uint32_t fg = job->color * 0x01010101u;
    bool opaque = job->background != CONS32_GFX_TRANSPARENT;
    uint32_t bg = opaque ? job->background * 0x01010101u : 0u;
    uint32_t o = address & 3u;
    uint32_t cover[3];
    uint32_t set[3];
    spread(table + 2u * columns, o, cover);
    address -= o;
    uint32_t words = o == 0 ? 2u : 3u;
    for (uint32_t r = 0; r < rows; ++r) {
        const uint32_t *masks = table + 2u * (CONS32_FONT_RAM[font + r] & columns);
        if (o != 0) {
            spread(masks, o, set);
            masks = set;
        }
        for (uint32_t k = 0; k < words; ++k) {
            if (cover[k] != 0) {
                uint32_t *word = (uint32_t *)(address + 4u * k);
                uint32_t w = *word;
                if (opaque) {
                    w = COMBINE(mode, w, bg, cover[k]);
                }
                *word = COMBINE(mode, w, fg, masks[k]);
            }
        }
        address += gfx_state.width;
    }
}

/* The clipped part of an atlas glyph, one rectangle operation. The atlas is heap and the
 * destination the surface, both RAM that never meet, so it never refuses: its result is 0. */
static void glyph_copy(const GfxJob *job, uint32_t glyph, int32_t left, int32_t from, int32_t to)
{
    const GfxBox *box = &job->bounds;
    const uint8_t *source = gfx_pane_atlas_glyph(job->atlas, glyph) +
                            (uint32_t)(box->top - job->original.top) * GFX_GLYPH_WIDTH +
                            (uint32_t)(from - left);
    uint32_t stride = gfx_state.width;
    uint32_t target = gfx_state.raster_base + (uint32_t)box->top * stride + (uint32_t)from;
    Cons32Rect rect;
    cons32_rect_set(&rect, (void *)target, source, stride, GFX_GLYPH_WIDTH, (uint32_t)(to - from),
                    (uint32_t)(box->bottom - box->top));
    if (job->background != CONS32_GFX_TRANSPARENT) {
        cons32_copy_rect(&rect);
        return;
    }
    rect.key = gfx_pane_atlas_key(job->color);
    cons32_copy_rect_key(&rect);
}

static void draw_glyph(const GfxJob *job, uint32_t glyph)
{
    const GfxBox *box = &job->bounds;
    int32_t left = job->original.left + (int32_t)(job->index * GFX_GLYPH_WIDTH);
    int32_t right = left + (int32_t)GFX_GLYPH_WIDTH;
    int32_t from = box->left > left ? box->left : left;
    int32_t to = box->right < right ? box->right : right;
    if (from >= to) {
        return;
    }
    if (job->atlas != GFX_PANE_NO_ATLAS) {
        glyph_copy(job, glyph, left, from, to);
        return;
    }
    uint32_t font = glyph * GFX_GLYPH_HEIGHT + (uint32_t)(box->top - job->original.top);
    uint32_t columns = (0xFFu >> (from - left)) & (0xFFu << (right - to)) & 0xFFu;
    /* The pixel of column left, which lies left of the surface when the clip cuts it there. */
    uint32_t address = gfx_pixel_address(left, box->top);
    glyph_masked(job, font, address, (uint32_t)(box->bottom - box->top), columns);
}

/* gfx_text_begin in a pane, after its checks and clipping. The box is marked at once, so a
 * cancelled call reports at most the box it might have drawn. */
Cons32DeviceStatus gfx_pane_text_begin(const GfxBox *text, const GfxBox *clipped, uint32_t length,
                                       uint32_t color, uint32_t background)
{
    gfx_job_begin(GFX_TEXT);
    GfxJob *job = &gfx_state.job;
    job->phase = 1; /* each step takes one glyph, as gfx_progress asks */
    job->color = color;
    job->background = background;
    job->bounds = *clipped;
    job->original = *text;
    job->length = length;
    job->atlas = gfx_state.logic == CONS32_GFX_REPLACE ? gfx_pane_atlas(color, background)
                                                        : GFX_PANE_NO_ATLAS;
    gfx_pane_mark(clipped);
    return CONS32_DEVICE_PENDING;
}

Cons32DeviceStatus gfx_pane_text_step(const uint8_t *slice)
{
    GfxJob *job = &gfx_state.job;
    draw_glyph(job, slice[0]);
    ++job->index;
    return job->index == job->length ? CONS32_DEVICE_OK : CONS32_DEVICE_PENDING;
}

/* gfx_text: every glyph at once, then the job ends. */
Cons32DeviceStatus gfx_pane_text_finish(const uint8_t *glyphs)
{
    GfxJob *job = &gfx_state.job;
    for (; job->index < job->length; ++job->index) {
        draw_glyph(job, glyphs[job->index]);
    }
    job->kind = GFX_NONE;
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
