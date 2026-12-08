/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_VIDEO_COPPER_H
#define CONS32_VIDEO_COPPER_H

#include "video_extension_internal.h"

#define VIDEO_COPPER_ENTRIES (CONS32_COPPER_BANK_BYTES / 8)
#define VIDEO_COPPER_MAX_SCENE_EDGES (2 * VIDEO_COPPER_ENTRIES - 1)
/* Display targets 005-007 are GLYPH_CONTROL, GLYPH_FONT and GLYPH_ORIGIN, and 040-07F are the
 * raster region words, region i word j at 040 + 4i + j (peripherals v11). */
#define VIDEO_COPPER_GLYPH UINT32_C(0x005)
#define VIDEO_COPPER_GLYPH_TARGETS UINT32_C(3)
#define VIDEO_COPPER_REGION UINT32_C(0x040)
#define VIDEO_COPPER_REGION_TARGETS UINT32_C(64)
#define VIDEO_COPPER_RASTER_PALETTE UINT32_C(0x100)
#define VIDEO_COPPER_SCENE_PALETTE UINT32_C(0x200)

enum video_scene_target {
    COPPER_BACKDROP,
    COPPER_BG0_SCROLL,
    COPPER_BG1_SCROLL,
    COPPER_BG1_PA,
    COPPER_BG1_PB,
    COPPER_BG1_PC,
    COPPER_BG1_PD,
    COPPER_BG1_REF_X,
    COPPER_BG1_REF_Y,
    COPPER_SCENE_TARGETS,
};

typedef struct {
    uint32_t values[COPPER_SCENE_TARGETS];
} VideoSceneRow;

typedef struct {
    uint32_t checked;
    bool valid;
} VideoCopperScan;

typedef struct {
    const uint8_t *bank;
    uint32_t next;
} VideoCopperCursor;

VideoCopperScan video_copper_scan(const uint8_t *state, bool display, uint32_t select);
uint32_t video_copper_latch_scene(uint8_t *state);
void video_copper_latch_display(uint8_t *state);
VideoCopperCursor video_copper_begin(const uint8_t *state, bool display);
bool video_copper_next(VideoCopperCursor *cursor, uint32_t line, uint32_t *target, uint32_t *value);
VideoSceneRow video_copper_scene_base(const uint8_t *state);
void video_copper_scene_rows(const uint8_t *state, VideoSceneRow *rows, uint32_t height);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
