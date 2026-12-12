/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_GFX2_V1_SCENE_H
#define CONS32_GFX2_V1_SCENE_H

#include "gfx2_list_test.h"

#include <stdbool.h>

/* V1 scenes on a V2 machine (pixel-processor ISA v1, §V1 equivalence; rulings D13 and D14). The
 * builder stands in for libgfx: it reads a V1 device array whose scene was submitted and writes
 * the V2 set that draws the same scene, taking the accepted sprites from V1's own
 * video_plan_sprites and the per-row values from V1's own video_copper_scene_rows. */

/* The V2 machine of the scenes: room for V1's 8,192 tiles and three row tables, and both maps. */
#define GFX2_V1_INPUT UINT32_C(1048576)
#define GFX2_V1_MAP UINT32_C(65536)
#define GFX2_V1_OUTPUT UINT32_C(32768)
#define GFX2_V1_VRAM UINT32_C(16777216)
#define GFX2_V1_BYTES UINT32_C(54127488)

typedef struct {
    uint32_t band_height; /* h of BANDS. */
    bool row_tables;      /* Compile the scene Copper's rows into three row tables. */
} Gfx2V1Options;

/* The descriptor slots of the set: surfaces, programs, uniform blocks and sprite i at
 * GFX2_V1_SPRITES + i. */
enum gfx2_v1_slot {
    GFX2_V1_TARGET = 1, /* The scene back page, the scene size with STRIDE 640. */
    GFX2_V1_MAP0,
    GFX2_V1_MAP1,
    GFX2_V1_TILES,
    GFX2_V1_ROWS_BACKDROP, /* One word a row: U0. */
    GFX2_V1_ROWS_BG0,      /* One word a row: U16. */
    GFX2_V1_ROWS_BG1,      /* Eight words a row: U16-U23. */
    GFX2_V1_PROG_BACKDROP = 32,
    GFX2_V1_PROG_TILE,
    GFX2_V1_PROG_TILE_AFFINE,
    GFX2_V1_PROG_SPRITE,
    GFX2_V1_PROG_SPRITE_AFFINE,
    GFX2_V1_UNIFORMS_BG0, /* SCROLL and LAYER. */
    GFX2_V1_UNIFORMS_BG1, /* SCROLL, LAYER, PA-PD, REF_X and REF_Y. */
    GFX2_V1_SPRITES = 40
};

/* The surface bindings the programs and the row tables use. */
enum gfx2_v1_binding {
    GFX2_V1_S_TILES,
    GFX2_V1_S_MAP, /* Rebound to the layer's map before each background. */
    GFX2_V1_S_ROWS_BACKDROP,
    GFX2_V1_S_ROWS_BG0,
    GFX2_V1_S_ROWS_BG1
};

/* gfx2_v1_reference submits the V1 scene, ticks it to publication and returns the front scene
 * buffer. gfx2_v1_build then copies tile RAM to input TRAM byte 0, both maps to map RAM bytes 0
 * and 32,768, and the scene palette and presentation registers through the bus; it writes the
 * working banks and commits. v1 must hold the submitted scene, its registers unchanged since.
 * gfx2_v1_publish runs one frame of the committed set through its publication.
 * gfx2_v1_equal compares the scene rectangle with the V2 scene front page (ruling D13). */
const uint8_t *gfx2_v1_reference(uint8_t *v1);
void gfx2_v1_build(const uint8_t *v1, uint8_t *v2, const Gfx2V1Options *options);
void gfx2_v1_publish(uint8_t *v2);
bool gfx2_v1_equal(const uint8_t *reference, const uint8_t *v2, uint32_t scene_size);

/* The painter's-order list of the scene (gfx2_v1_list.c), which gfx2_v1_build calls. */
void gfx2_v1_list(const uint8_t *v1, uint8_t *v2, const Gfx2V1Options *options);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
