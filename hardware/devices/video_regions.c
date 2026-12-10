/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "graphics_layout.h"
#include "video_regions.h"

#include <string.h>

/* Raster regions, peripherals v11. The CPU writes the working table at F005C200-F005C2FF, and
 * vertical blank copies it to the display table that composition reads. Every word value is
 * accepted: whether a region shows is decided from its words on each row (ruling B-R4). */

bool video_region_register(uint32_t offset)
{
    return offset >= VIDEO_REGION_BASE && offset < VIDEO_REGION_END && (offset & 3) == 0;
}

uint32_t video_region_peek(const uint8_t *state, uint32_t offset)
{
    return le_read(state + graphics_layout(state)->region + (offset - VIDEO_REGION_BASE));
}

uint64_t video_region_write(uint8_t *state, uint32_t offset, uint32_t value)
{
    le_write(state + graphics_layout(state)->region + (offset - VIDEO_REGION_BASE), value);
    return CONS32_BUS_READY;
}

/* Region 0 is the whole 1024 x 768 raster shown in place, and regions 1-15 are disabled. */
void video_region_reset(uint8_t *state)
{
    const uint32_t identity_size = (CONS32_HIRES_HEIGHT << 16) | CONS32_HIRES_WIDTH;
    memset(state + graphics_layout(state)->region, 0, CONS32_REGION_BYTES);
    le_write(state + graphics_layout(state)->region + 4, identity_size);
    le_write(state + graphics_layout(state)->region + 4 * VIDEO_REGION_WORDS + 4, identity_size);
}

void video_region_vblank(uint8_t *state)
{
    uint8_t *working = state + graphics_layout(state)->region;
    memcpy(working + 4 * VIDEO_REGION_WORDS, working, 4 * VIDEO_REGION_WORDS);
}

static VideoRasterRegion region_decode(const uint32_t *words)
{
    return (VideoRasterRegion){
        .x = words[0] & 0xffff,
        .y = words[0] >> 16,
        .width = words[1] & 0xffff,
        .height = words[1] >> 16,
        .source_x = words[2] & 0xffff,
        .source_y = words[2] >> 16,
        .scroll_x = words[3] & 0xffff,
        .scroll_y = words[3] >> 16,
    };
}

/* Fields are 16 bits, so the sums cannot overflow. A zero size disables without being invalid. */
static bool region_shown(const VideoRasterRegion *r, uint32_t width, uint32_t height)
{
    return r->width != 0 && r->height != 0 && r->scroll_x < r->width && r->scroll_y < r->height &&
           r->source_x + r->width <= width && r->source_y + r->height <= height;
}

static bool region_in_place(const VideoRasterRegion *r)
{
    return r->source_x == r->x && r->source_y == r->y && r->scroll_x == 0 && r->scroll_y == 0;
}

void video_region_settle(VideoRegionTable *table)
{
    uint32_t remapped = 0;
    table->enabled = 0;
    for (uint32_t i = 0; i < VIDEO_REGION_COUNT; i++) {
        VideoRasterRegion *r = &table->regions[i];
        *r = region_decode(table->words + 4 * i);
        if (region_shown(r, table->raster_width, table->raster_height)) {
            table->enabled |= UINT32_C(1) << i;
            remapped |= region_in_place(r) ? 0 : UINT32_C(1) << i;
        }
    }
    table->identity = remapped == 0;
    table->moved = false;
}

void video_region_begin(const uint8_t *state, VideoRegionTable *table, uint32_t width,
                        uint32_t height)
{
    for (uint32_t i = 0; i < VIDEO_REGION_WORDS; i++) {
        const uint8_t *display = state + graphics_layout(state)->region + 4 * VIDEO_REGION_WORDS;
        table->words[i] = le_read(display + 4 * i);
    }
    table->raster_width = width;
    table->raster_height = height;
    video_region_settle(table);
}

void video_region_move(VideoRegionTable *table, uint32_t word, uint32_t value)
{
    table->words[word] = value;
    table->moved = true;
}

static bool region_covers_row(const VideoRasterRegion *r, uint32_t y)
{
    return y >= r->y && y < r->y + r->height;
}

/* One region's pixels on row y: u runs from scroll_x and wraps once at the width. */
static void region_paint(const VideoRasterRegion *r, const uint8_t *raster, uint32_t width,
                         uint32_t y, uint8_t *buffer)
{
    if (r->x >= width) {
        return;
    }
    uint32_t v = y - r->y + r->scroll_y;
    v -= v >= r->height ? r->height : 0;
    const uint8_t *source = raster + width * (r->source_y + v) + r->source_x;
    uint32_t end = r->x + r->width < width ? r->x + r->width : width;
    uint32_t span = r->width - r->scroll_x;
    span = span < end - r->x ? span : end - r->x;
    memcpy(buffer + r->x, source + r->scroll_x, span);
    memcpy(buffer + r->x + span, source, end - r->x - span);
}

const uint8_t *video_region_row(const VideoRegionTable *table, const uint8_t *raster, uint32_t y,
                                uint8_t *buffer)
{
    uint32_t width = table->raster_width;
    const uint8_t *row = raster + width * y;
    if (table->identity) {
        return row;
    }

    uint32_t covering = 0;
    bool remapped = false;
    for (uint32_t i = 0; i < VIDEO_REGION_COUNT; i++) {
        const VideoRasterRegion *r = &table->regions[i];
        if ((table->enabled >> i & 1) != 0 && region_covers_row(r, y)) {
            covering |= UINT32_C(1) << i;
            remapped = remapped || !region_in_place(r);
        }
    }
    if (!remapped) {
        return row;
    }

    /* Region 0 is the background (ruling B-R12), so it is painted first. Painting regions 15 down
     * to 1 over it then leaves each pixel to the lowest of regions 1-15 over it. */
    memcpy(buffer, row, width);
    if ((covering & 1) != 0) {
        region_paint(&table->regions[0], raster, width, y, buffer);
    }
    for (uint32_t i = VIDEO_REGION_COUNT - 1; i > 0; i--) {
        if ((covering >> i & 1) != 0) {
            region_paint(&table->regions[i], raster, width, y, buffer);
        }
    }
    return buffer;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
