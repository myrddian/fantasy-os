/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_VIDEO_REGIONS_H
#define CONS32_VIDEO_REGIONS_H

#include "internal.h"

#include <stdbool.h>

/* Raster regions, peripherals v11. Region i is words 4i to 4i + 3 of the table: ORIGIN, SIZE,
 * SOURCE and SCROLL. The registers sit at video offsets 200-2FF. */

#define VIDEO_REGION_COUNT UINT32_C(16)
#define VIDEO_REGION_WORDS (4 * VIDEO_REGION_COUNT)
#define VIDEO_REGION_BASE UINT32_C(0x200)
#define VIDEO_REGION_END UINT32_C(0x300)

typedef struct {
    uint32_t x, y, width, height, source_x, source_y, scroll_x, scroll_y;
} VideoRasterRegion;

/* The table as composition sees it on one row: the latched words with the Copper's moves. */
typedef struct {
    uint32_t words[VIDEO_REGION_WORDS];
    VideoRasterRegion regions[VIDEO_REGION_COUNT];
    uint32_t raster_width, raster_height;
    /* Bit i is set while region i has a nonzero size and is valid. */
    uint32_t enabled;
    /* Every enabled region shows each of its pixels in place, so rows need no remapping. */
    bool identity;
    bool moved;
} VideoRegionTable;

bool video_region_register(uint32_t offset);
uint32_t video_region_peek(const uint8_t *state, uint32_t offset);
uint64_t video_region_write(uint8_t *state, uint32_t offset, uint32_t value);
void video_region_reset(uint8_t *state);
void video_region_vblank(uint8_t *state);

void video_region_begin(const uint8_t *state, VideoRegionTable *table, uint32_t width,
                        uint32_t height);
void video_region_move(VideoRegionTable *table, uint32_t word, uint32_t value);
/* Rechecks the table after a row's moves. */
void video_region_settle(VideoRegionTable *table);
/* Returns raster row y as the regions show it, built in buffer unless the row is unchanged. */
const uint8_t *video_region_row(const VideoRegionTable *table, const uint8_t *raster, uint32_t y,
                                uint8_t *buffer);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
