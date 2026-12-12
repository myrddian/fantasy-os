/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_internal.h"

#include "video_blit.h"

#define VIDEO_MAX_RENDER_EDGES                                                                     \
    (VIDEO_RENDER_EDGE_COUNT(2 * CONS32_SCENE_STRIDE * CONS32_SCREEN_HEIGHT,                       \
                             CONS32_SPRITE_BUDGET) +                                               \
     VIDEO_COPPER_MAX_SCENE_EDGES)

_Static_assert(VIDEO_MAX_RENDER_EDGES < VIDEO_CLOCK_HZ / VIDEO_REFRESH_HZ,
               "The longest render must fit inside the shortest vertical blank interval");

static bool scene_size_valid(uint32_t value)
{
    uint32_t width = value & 0xffff;
    uint32_t height = value >> 16;
    return width >= 1 && width <= CONS32_SCENE_STRIDE && height >= 1 &&
           height <= CONS32_SCREEN_HEIGHT;
}

static bool background_control_valid(uint32_t value, bool bg1)
{
    const uint32_t affine = UINT32_C(1) << 12;
    const uint32_t wrap = UINT32_C(1) << 13;
    uint32_t allowed = UINT32_C(0x7f7);
    if (bg1) {
        allowed |= affine | wrap;
    }
    return (value & ~allowed) == 0 && (value & 0x30) != 0x30 && (value & 0xc0) != 0xc0 &&
           ((value & wrap) == 0 || (value & affine) != 0);
}

static bool sprite_result_valid(uint32_t value)
{
    uint32_t drawn = value & 0xff;
    uint32_t dropped = (value >> 16) & 0xff;
    return (value & UINT32_C(0xff00ff00)) == 0 && drawn + dropped <= 128;
}

bool video_word_valid(enum video_word word, uint32_t value)
{
    if (word >= VIDEO_BLIT_QUEUE_BUFFER &&
        word < VIDEO_BLIT_QUEUE_BUFFER + VIDEO_BLIT_QUEUE_BUFFER_WORDS) {
        return true; /* Descriptor halves, checked against the fetch progress. */
    }
    switch (word) {
    case VIDEO_RASTER:
    case VIDEO_FRONT:
    case VIDEO_DROPPED:
        return value <= 1;
    case VIDEO_SCENE_SIZE:
    case VIDEO_BACK_SIZE:
    case VIDEO_FRONT_SIZE:
        return scene_size_valid(value);
    case VIDEO_BACKDROP:
    case VIDEO_PRESENT_KEY:
    case VIDEO_DISPLAY_KEY:
        return value <= 255;
    case VIDEO_BG0_CONTROL:
    case VIDEO_BG1_CONTROL:
        return background_control_valid(value, word == VIDEO_BG1_CONTROL);
    case VIDEO_PRESENT_CONTROL:
    case VIDEO_DISPLAY_CONTROL:
        return value <= 3;
    case VIDEO_STATE:
        return value <= VIDEO_READY;
    case VIDEO_ACCUMULATOR:
        return value < VIDEO_CLOCK_HZ;
    case VIDEO_REMAINING:
        return value <= VIDEO_MAX_RENDER_EDGES;
    case VIDEO_RENDER_EDGES:
        return value == 0 || (value >= VIDEO_RENDER_SETUP_EDGES && value <= VIDEO_MAX_RENDER_EDGES);
    case VIDEO_SPRITE_RESULT:
        return sprite_result_valid(value);
    case VIDEO_SPRITE_SAMPLES:
        return value <= CONS32_SPRITE_BUDGET;
    case VIDEO_GLYPH_CONTROL:
    case VIDEO_DISPLAY_GLYPH_CONTROL:
        return video_glyph_control_valid(value);
    case VIDEO_BLIT_MODE:
        return (value & ~VIDEO_BLIT_MODE_MASK) == 0;
    case VIDEO_GLYPH_FONT:
    case VIDEO_DISPLAY_GLYPH_FONT:
        return value <= 0xfff;
    case VIDEO_BLIT_QUEUE:
    case VIDEO_BLIT_QUEUE_NEXT:
        return value == 0 || video_blit_queue_address_valid(value);
    case VIDEO_BLIT_QUEUE_CONTROL:
        return value <= 1;
    case VIDEO_BLIT_QUEUE_FETCH:
        return value < VIDEO_BLIT_DESCRIPTOR_EDGES;
    case VIDEO_BLIT_QUEUE_STATUS:
        return video_blit_queue_status_valid(value);
    case VIDEO_BG0_SCROLL:
    case VIDEO_BG1_SCROLL:
    case VIDEO_BG1_PA:
    case VIDEO_BG1_PB:
    case VIDEO_BG1_PC:
    case VIDEO_BG1_PD:
    case VIDEO_BG1_REF_X:
    case VIDEO_BG1_REF_Y:
    case VIDEO_PRESENT_ORIGIN:
    case VIDEO_CLIP_ORIGIN:
    case VIDEO_CLIP_SIZE:
    case VIDEO_DISPLAY_ORIGIN:
    case VIDEO_DISPLAY_CLIP_ORIGIN:
    case VIDEO_DISPLAY_CLIP_SIZE:
    case VIDEO_FRAME:
    case VIDEO_PUBLISHED:
    case VIDEO_GLYPH_ORIGIN:
    case VIDEO_DISPLAY_GLYPH_ORIGIN:
    case VIDEO_BLIT_END_XY:
    case VIDEO_BLIT_QUEUE_BUFFER:
        return true;
    }
    return value == 0;
}

bool video_copper_state_valid(const uint8_t *state, bool display, bool check_bank)
{
    uint32_t select = video_extension_read(state, display ? VIDEO_DISPLAY_COPPER_EFFECTIVE
                                                          : VIDEO_SCENE_COPPER_EFFECTIVE);
    uint32_t error = video_extension_read(state, display ? VIDEO_DISPLAY_COPPER_ERROR
                                                         : VIDEO_SCENE_COPPER_ERROR);
    if (select == 0) {
        const uint32_t bad_list = UINT32_C(1) << 8;
        const uint32_t index_mask = UINT32_C(0x3ff) << 16;
        return error == 0 || ((error & bad_list) && (error & ~(index_mask | bad_list)) == 0);
    }
    return (select == 1 || select == 3) && error == 0 &&
           (!check_bank || video_copper_scan(state, display, select).valid);
}

static bool private_surface_is_draw_page(enum video_surface surface, uint32_t front)
{
    switch (surface) {
    case VIDEO_SURFACE_640_PAGE0:
    case VIDEO_SURFACE_640_PAGE1:
        return surface == VIDEO_SURFACE_640_PAGE1 - (front & 1);
    case VIDEO_SURFACE_1024_PAGE0:
    case VIDEO_SURFACE_1024_PAGE1:
        return surface == VIDEO_SURFACE_1024_PAGE1 - (front >> 1);
    default:
        return true;
    }
}

/* An active line keeps its end points in the source offset and stride words, and its size is its
 * extent: the whole draw page, or a raw rectangle that fits its region. */
static bool active_line_valid(const VideoBlit *blit, uint32_t front)
{
    uint32_t width = video_blit_raster_width(blit->destination.surface);
    if (blit->source.surface != VIDEO_SURFACE_NONE) {
        return false;
    }
    if (width == 0) {
        return video_blit_operand_fits(blit->destination, blit->width, blit->height);
    }
    return private_surface_is_draw_page(blit->destination.surface, front) &&
           blit->destination.offset == 0 && blit->destination.stride == width &&
           blit->width == width &&
           blit->height == video_surface_region(blit->destination.surface).bytes / width;
}

static bool active_blit_valid(const uint8_t *state, uint32_t edges, uint32_t front)
{
    uint32_t source = video_extension_read(state, VIDEO_BLIT_ACTIVE_SRC);
    uint32_t destination = video_extension_read(state, VIDEO_BLIT_ACTIVE_DST);
    uint32_t command = video_extension_read(state, VIDEO_BLIT_ACTIVE_COMMAND);
    uint32_t operation = command & 7;
    if (source > VIDEO_SURFACE_SCRATCH || destination > VIDEO_SURFACE_SCRATCH ||
        destination == VIDEO_SURFACE_NONE || destination == VIDEO_SURFACE_640_DIRECT ||
        destination == VIDEO_SURFACE_1024_DIRECT || operation == 0 ||
        operation > VIDEO_BLIT_LINE || (command & ~UINT32_C(0x7ff37))) {
        return false;
    }

    if (operation != VIDEO_BLIT_EXPAND && (command >> 16) != 0) {
        return false;
    }

    uint32_t size = video_extension_read(state, VIDEO_BLIT_ACTIVE_SIZE);
    VideoBlit blit = {
        .source = {(enum video_surface)source,
                   video_extension_read(state, VIDEO_BLIT_ACTIVE_SRC_OFFSET),
                   video_extension_read(state, VIDEO_BLIT_ACTIVE_SRC_STRIDE)},
        .destination = {(enum video_surface)destination,
                        video_extension_read(state, VIDEO_BLIT_ACTIVE_DST_OFFSET),
                        video_extension_read(state, VIDEO_BLIT_ACTIVE_DST_STRIDE)},
        .width = size & 0xffff,
        .height = size >> 16,
        .operation = (enum video_blit_operation)operation,
        .mode = (command >> 4) & 3,
        .source_shift = (command >> 16) & 7,
    };
    if (operation == VIDEO_BLIT_LINE) {
        blit.line_start = blit.source.offset;
        blit.line_end = blit.source.stride;
        return active_line_valid(&blit, front) && video_blit_cost(&blit) == edges;
    }
    if (!private_surface_is_draw_page(blit.source.surface, front) ||
        !private_surface_is_draw_page(blit.destination.surface, front) ||
        !video_blit_operand_fits(blit.destination, blit.width, blit.height)) {
        return false;
    }
    if (operation == VIDEO_BLIT_FILL) {
        if (source != VIDEO_SURFACE_NONE || blit.source.offset != 0 || blit.source.stride != 0) {
            return false;
        }
    } else if (!video_blit_operand_fits(blit.source, video_blit_source_width(&blit), blit.height) ||
               video_blit_overlap_refused(&blit)) {
        return false;
    }
    return video_blit_cost(&blit) == edges;
}

static bool active_words_zero(const uint8_t *state)
{
    for (uint32_t word = VIDEO_BLIT_ACTIVE_SRC; word <= VIDEO_BLIT_ACTIVE_COMMAND; word++) {
        if (video_extension_read(state, (enum video_extension_word)word) != 0) {
            return false;
        }
    }
    return true;
}

/* A queue entry's BLIT_EDGES includes its descriptor fetch, which is over before the operation
 * counts down, and an empty entry retires on its admission edge (peripherals v11). */
static bool blit_state_valid(const uint8_t *state, bool render_busy, uint32_t front)
{
    const uint32_t fetch = VIDEO_BLIT_DESCRIPTOR_EDGES;
    uint32_t edges = video_extension_read(state, VIDEO_BLIT_EDGES);
    uint32_t remaining = video_extension_read(state, VIDEO_BLIT_REMAINING);
    bool queued = (video_read(state, VIDEO_BLIT_QUEUE_STATUS) & 1) != 0;
    if (video_extension_read(state, VIDEO_BLIT_RESULT) > VIDEO_BLIT_DESTINATION_SEALED ||
        (edges != 0 && (edges < VIDEO_BLIT_MIN_EDGES || edges > VIDEO_BLIT_MAX_EDGES + fetch))) {
        return false;
    }
    if (remaining == 0) {
        return active_words_zero(state);
    }
    if (render_busy || remaining > edges) {
        return false;
    }
    if (!queued) {
        return active_blit_valid(state, edges, front);
    }
    return edges > fetch && remaining <= edges - fetch &&
           active_blit_valid(state, edges - fetch, front);
}

static bool extension_valid(const uint8_t *state, bool render_busy)
{
    uint32_t scene = video_extension_read(state, VIDEO_SCENE_COPPER_SELECT);
    uint32_t display = video_extension_read(state, VIDEO_DISPLAY_COPPER_SELECT);
    uint32_t requested = video_extension_read(state, VIDEO_BUFFER_REQUESTED);
    uint32_t active = video_extension_read(state, VIDEO_BUFFER_ACTIVE);
    uint32_t front = video_extension_read(state, VIDEO_BUFFER_FRONT);
    uint32_t pending = video_extension_read(state, VIDEO_BUFFER_PENDING);
    return (scene | display | requested | active | front | pending) <= 3 &&
           (pending & ~active) == 0 && video_extension_read(state, VIDEO_BLIT_COLOR) <= 0xff &&
           video_extension_read(state, VIDEO_EXTENSION_RESERVED) == 0 &&
           video_copper_state_valid(state, false, render_busy) &&
           video_copper_state_valid(state, true, true) &&
           blit_state_valid(state, render_busy, front);
}

uint32_t video_valid(const uint8_t *state)
{
    for (uint32_t index = 0; index < CONS32_VIDEO_WORDS; index++) {
        enum video_word word = (enum video_word)index;
        if (!video_word_valid(word, video_read(state, word))) {
            return 0;
        }
    }
    uint32_t remaining = video_read(state, VIDEO_REMAINING);
    bool busy = video_read(state, VIDEO_STATE) == VIDEO_BUSY;
    bool countdown_valid =
        busy ? remaining != 0 && remaining <= video_read(state, VIDEO_RENDER_EDGES)
             : remaining == 0;
    return countdown_valid && extension_valid(state, busy) && video_blit_queue_valid(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
