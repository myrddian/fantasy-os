/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "copblit_v2.h"

#include "../logo_art.h"
#include "../mesh.h"

#include <string.h>

/* The demo's draw lists. Commands live in two pools linked into lists once a frame; a command
 * that did not change costs the submit little (the shadow of incremental writes). */

#define STAGE_MAX 64u
#define FRAME_MAX 32u
#define SHADOW_RADIUS 5
#define SHADOW_Y 429
#define CENTER_X 320

static Cons32G2Cmd stage[STAGE_MAX];
static Cons32G2Cmd frame_cmds[FRAME_MAX];
static uint32_t used;
static uint32_t logo_tiles[LOGO_TILE_WORDS];
static uint16_t logo_map[LOGO_MAP_WIDTH * LOGO_TILES_H];
static uint8_t logo_pixels[LOGO_WIDTH * LOGO_HEIGHT];

/* The twelve edges of the octahedron, as pairs of vertices. */
static const uint8_t edges[DEMO_EDGES][2] = {
    {4, 0}, {0, 2}, {2, 4}, {2, 1}, {1, 4}, {1, 3}, {3, 4}, {3, 0}, {5, 2}, {5, 0}, {5, 1}, {5, 3},
};

static Cons32G2Cmd *add(Cons32G2Cmd *pool, uint32_t max, uint32_t op)
{
    if (used == max) {
        return NULL;
    }
    Cons32G2Cmd *c = &pool[used];
    memset(c, 0, sizeof(*c));
    c->op = (uint8_t)op;
    if (used != 0) {
        pool[used - 1].next = c;
    }
    used++;
    return c;
}

static void fill(Cons32G2Cmd *pool, uint32_t max, int32_t x, int32_t y, uint32_t w, uint32_t h,
                 uint32_t color)
{
    Cons32G2Cmd *c = add(pool, max, CONS32_G2_OP_FILL);
    if (c != NULL) {
        c->x = (int16_t)x;
        c->y = (int16_t)y;
        c->w = (int16_t)w;
        c->h = (int16_t)h;
        c->color = color;
    }
}

/* The logo's tiles and map, as the V1 demo builds them, expanded into an 8-bit bitmap whose
 * colours 1 to 3 are raster indices LOGO_INDEX + 1 to + 3, and uploaded into an asset, which is
 * allocated while *asset is 0. */
Cons32DeviceStatus demo2_logo_asset(uint32_t *asset)
{
    const uint8_t *tiles = (const uint8_t *)logo_tiles;
    uint32_t done = 0;

    demo_logo_build(logo_tiles, logo_map);
    for (uint32_t y = 0; y < LOGO_HEIGHT; y++) {
        for (uint32_t x = 0; x < LOGO_WIDTH; x++) {
            uint32_t tile = logo_map[(y >> 3) * LOGO_MAP_WIDTH + (x >> 3)];
            uint32_t byte = tiles[32u * tile + 4u * (y & 7u) + ((x & 7u) >> 1)];
            uint32_t color = (byte >> ((x & 1u) * 4u)) & 15u;
            logo_pixels[y * LOGO_WIDTH + x] = (uint8_t)(color == 0 ? 0 : LOGO_INDEX + color);
        }
    }
    Cons32DeviceStatus status = CONS32_DEVICE_OK;
    if (*asset == 0) { /* after LOST and g2_restore the asset is only uploaded again */
        status = g2_asset_alloc(sizeof(logo_pixels), 0, asset);
    }
    if (status == CONS32_DEVICE_OK) {
        status = g2_asset_surface(*asset, LOGO_WIDTH, LOGO_HEIGHT, LOGO_WIDTH, CONS32_G2_8BPP);
    }
    if (status == CONS32_DEVICE_OK) {
        status = g2_asset_upload(*asset, 0, logo_pixels, sizeof(logo_pixels), &done);
    }
    return status;
}

static void shadow(Cons32G2Cmd *pool, uint32_t max)
{
    for (int32_t y = -SHADOW_RADIUS; y <= SHADOW_RADIUS; y++) {
        int32_t radius = 72 - 2 * y * y;
        fill(pool, max, CENTER_X - radius, SHADOW_Y + y, (uint32_t)(2 * radius), 1, SHADOW_INDEX);
    }
}

static void logo(Cons32G2Cmd *pool, uint32_t max, uint32_t asset)
{
    Cons32G2Cmd *c = add(pool, max, CONS32_G2_OP_KEY);
    if (c != NULL) {
        c->x = LOGO_X;
        c->y = LOGO_Y;
        c->w = LOGO_WIDTH;
        c->h = LOGO_HEIGHT;
        c->source = asset;
        c->color = 0;
    }
}

/* The V1 demo's stage (copblit.c paint_stage): the sky, ten sparks and the stage's lines. */
void demo2_stage_list(Cons32G2List *list, uint32_t asset)
{
    static const uint16_t sparks[10][2] = {
        {23, 27},  {50, 95},  {83, 11},   {161, 119}, {212, 47},
        {324, 24}, {433, 35}, {500, 120}, {595, 54},  {622, 109},
    };
    used = 0;
    fill(stage, STAGE_MAX, 0, 0, RASTER_WIDTH, RASTER_HEIGHT, SKY_INDEX);
    for (uint32_t i = 0; i < 10; i++) {
        fill(stage, STAGE_MAX, sparks[i][0] - 2, sparks[i][1], 5, 1, SPARK_INDEX);
        fill(stage, STAGE_MAX, sparks[i][0], sparks[i][1] - 2, 1, 5, SPARK_INDEX);
    }
    fill(stage, STAGE_MAX, 0, SPLIT_Y, RASTER_WIDTH, 2, LINE_INDEX);
    fill(stage, STAGE_MAX, 0, SPLIT_Y + 5, RASTER_WIDTH, 1, LINE_INDEX);
    for (uint32_t i = 0; i < 6; i++) {
        uint32_t length = 60 - 5 * i;
        int32_t y = 183 + (int32_t)(12 * i + i * i);
        fill(stage, STAGE_MAX, 0, y, length, 1, LINE_INDEX);
        fill(stage, STAGE_MAX, RASTER_WIDTH - (int32_t)length, y, length, 1, LINE_INDEX);
    }
    fill(stage, STAGE_MAX, 0, 452, RASTER_WIDTH, 1, LINE_INDEX);
    fill(stage, STAGE_MAX, 0, 460, RASTER_WIDTH, 2, LINE_INDEX);
    fill(stage, STAGE_MAX, 0, 472, RASTER_WIDTH, 1, LINE_INDEX);
    logo(stage, STAGE_MAX, asset);
    list->first = &stage[0];
}

/* Each frame: the object's box cleared, its shadow, the logo keyed in and the twelve edges,
 * each in the colour of a face. */
void demo2_frame_list(Cons32G2List *list, uint32_t asset, uint32_t frame)
{
    DemoPoint points[DEMO_VERTICES];

    used = 0;
    fill(frame_cmds, FRAME_MAX, OBJECT_X, OBJECT_Y, OBJECT_WIDTH, OBJECT_HEIGHT, SKY_INDEX);
    shadow(frame_cmds, FRAME_MAX);
    logo(frame_cmds, FRAME_MAX, asset);
    demo_project(frame, points);
    for (uint32_t i = 0; i < DEMO_EDGES; i++) {
        Cons32G2Cmd *c = add(frame_cmds, FRAME_MAX, CONS32_G2_OP_LINE);
        if (c != NULL) {
            c->x = (int16_t)points[edges[i][0]].x;
            c->y = (int16_t)points[edges[i][0]].y;
            c->w = (int16_t)points[edges[i][1]].x;
            c->h = (int16_t)points[edges[i][1]].y;
            c->color = FACE_INDEX + (i & 7u);
        }
    }
    list->first = &frame_cmds[0];
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
