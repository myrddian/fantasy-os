/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <cons32_gfx2.h>

/* Building a scene (spec/abi/libgfx-v3-frames.md#building-a-scene): the scene part renders the
 * scene record into the scene back page, in bands, in V1's painter's order. The commands are
 * those of Stage 4's list builder (tests/components/gfx2_v1_list.c), which the hardware's own
 * tests compare with the V1 renderer. */

#define OP_SURF 0x10000000u
#define OP_PROG 0x11000000u
#define OP_UNI 0x12010000u
#define OP_UNIL 0x13010000u
#define OP_DRAW 0x20020000u
#define OP_DRAWD 0x21000000u
#define OP_BANDS 0x22010000u
#define OP_ENDB 0x23000000u
#define PROGRAM_WORDS 0x100u /* two words: the count less one in bits 11:8 */
#define U_SCROLL 16u
#define BG_ENABLED 1u
#define BG_AFFINE 0x1000u
#define BG_BLOCK 0x700u
#define SPRITE_AFFINE 2u
#define SCENE_STRIDE 640u
#define SPRITE_AREA 262144u
#define WORD3_TARGET 0x80002003u /* VRAM, the scene back page, 8 bpp */
#define WORD3_STORE 0x80000003u /* VRAM bytes */
#define WORD3_INPUT 0x80000013u /* input TRAM bytes */
#define WORD3_MAP 0x80000023u /* map RAM bytes */
#define WORD3_TILES 0x80000012u /* input TRAM, 4 bpp */
#define DRAW_EDGES 5u /* DRAW_BASE, and the rounding of a band's share of the pixel cycles */

typedef struct {
    Gfx2Scene *scene;
    Gfx2Part part;
    Gfx2Run run; /* the resident range that the last sprite's slot was written from */
    uint32_t program; /* the program the body selected last */
} Build;

static uint32_t rows_of(uint32_t bytes)
{
    return bytes / GFX2_EXTENT_ROW;
}

/* The surfaces a LOAD copies between: a store or scene staging, and its TRAM space, each as
 * rows of 256 bytes, at most 4,096 of them. */
static void load_surfaces(Build *build, const Gfx2Extent *extent, uint32_t *source, uint32_t *base)
{
    bool map = extent->space == GFX2_SPACE_MAP;
    uint32_t space = map ? *CONS32_GFX2_TRAM_MAP_SIZE : *CONS32_GFX2_TRAM_INPUT_SIZE;
    uint32_t bytes = map ? 2u * GFX2_MAP_BYTES : GFX2_TILE_STORE_BYTES;

    *source = map ? GFX2_SCENE_MAP_STORE : GFX2_SCENE_TILE_STORE;
    *base = map ? GFX2_MAP_STORE : GFX2_TILE_STORE;
    gfx2_scene_surface(&build->part, *source, *base, GFX2_EXTENT_ROW | rows_of(bytes) << 16,
                       GFX2_EXTENT_ROW, WORD3_STORE);
    gfx2_scene_surface(&build->part, map ? GFX2_SCENE_MAP_RAM : GFX2_SCENE_INPUT, 0,
                       GFX2_EXTENT_ROW | rows_of(space) << 16, GFX2_EXTENT_ROW,
                       map ? WORD3_MAP : WORD3_INPUT);
}

/* One LOAD for each missing extent, and two for a sprite run that wraps past the store's end,
 * placed end to end. */
static void loads(Build *build, const Gfx2Plan *plan)
{
    for (uint32_t i = 0; i < plan->loads; i++) {
        const Gfx2Extent *extent = &plan->load[i];
        uint32_t source, base;
        load_surfaces(build, extent, &source, &base);

        uint32_t first = rows_of(extent->source - base);
        uint32_t rows = rows_of(extent->bytes);
        uint32_t kept = rows;
        if (extent->space == GFX2_SPACE_INPUT && first + rows > rows_of(GFX2_TILE_STORE_BYTES)) {
            kept = rows_of(GFX2_TILE_STORE_BYTES) - first;
        }
        Gfx2Transfer load = {GFX2_OP_LOAD, source, source + 3u, first << 16,
                             rows_of(extent->offset) << 16, GFX2_EXTENT_ROW | kept << 16, 0, 0, 0};
        gfx2_part_transfer(&build->part, &load);
        if (kept != rows) {
            load.src_xy = 0;
            load.dst_xy += kept << 16;
            load.size = GFX2_EXTENT_ROW | (rows - kept) << 16;
            gfx2_part_transfer(&build->part, &load);
        }
    }
}

static void bind(Build *build, uint32_t binding, uint32_t slot)
{
    gfx2_part_command(&build->part, OP_SURF | slot << 8 | binding, 4);
}

static void select_program(Build *build, uint32_t slot)
{
    if (build->program != slot) {
        gfx2_part_command(&build->part, OP_PROG | PROGRAM_WORDS | slot, 1);
        build->program = slot;
    }
}

/* What a draw of `columns` by `rows` adds to the frame over all its bands: the row setups and
 * the pixel cycles, two a group of four pixels, or four for an affine fetch, at four an edge. */
static void draw_cost(Build *build, uint32_t columns, uint32_t rows, bool affine)
{
    uint32_t groups = (columns / 4u + 2u) * rows;

    build->part.cost += 2u * rows + (affine ? groups : (groups + 1u) / 2u);
}

static void draw_scene(Build *build, bool affine)
{
    uint32_t size = build->scene->size;

    gfx2_part_command(&build->part, OP_DRAW, DRAW_EDGES);
    gfx2_part_argument(&build->part, 0);
    gfx2_part_argument(&build->part, size);
    draw_cost(build, size & 0xffffu, size >> 16, affine);
}

/* A background: its map and its tile block bound, its uniforms loaded from slot 165, and one
 * DRAW of the whole target. BG0's are SCROLL and LAYER in slot words 0 and 1, BG1's all eight
 * from word 2, since a DRAWD before it has left a sprite's matrix in U18 to U21. */
static void background(Build *build, uint32_t layer)
{
    bool affine = (build->scene->layer[layer][1] & BG_AFFINE) != 0;
    uint32_t count = layer == 0 ? 2u : 8u;

    bind(build, GFX2_BIND_MAP, GFX2_SCENE_MAPS + layer);
    bind(build, GFX2_BIND_TILES, GFX2_SCENE_TILES + layer);
    gfx2_part_command(&build->part, OP_UNIL | GFX2_SLOT_UNIFORMS, 1u + count);
    gfx2_part_argument(&build->part, (layer == 0 ? 0u : 2u) << 16 | (count - 1u) << 8 | U_SCROLL);
    select_program(build, affine ? GFX2_PROGRAM_TILE_AFFINE : GFX2_PROGRAM_TILE);
    draw_scene(build, affine);
}

/* A sprite's words in its slot, with the tile base rewritten to where its run is resident: the
 * four that DRAWD reads of a plain sprite, and all ten of an affine one. */
static void sprite_slot(Build *build, uint32_t index)
{
    const Gfx2Scene *scene = build->scene;
    const uint32_t *words = scene->sprites[index];
    volatile uint32_t *slot = CONS32_GFX2_SLOT(GFX2_SLOT_SPRITES + index);
    uint32_t source = scene->source[index];

    if (source < build->run.source || scene->end[index] > build->run.end) {
        gfx2_need_run(GFX2_SPACE_INPUT, source, scene->end[index] - source, &build->run);
    }
    slot[0] = words[0];
    slot[1] = words[1];
    slot[2] = (words[2] & ~0x1fffu) |
              (build->run.offset + (source - build->run.source)) / GFX_TILE_BYTES;
    slot[3] = words[3];
    for (uint32_t word = 4; (words[3] & SPRITE_AFFINE) != 0 && word < GFX2_SPRITE_WORDS; word++) {
        slot[word] = words[word];
    }
}

/* The accepted sprites of one priority, from the highest index down: a PROG where the kind
 * changes and a DRAWD each, and the slot of a sprite that is dirty. The walk writes the list
 * itself, since a scene may have 128 of them in every frame. */
static void sprites(Build *build, const Gfx2Painter *painter, uint32_t priority)
{
    Gfx2Scene *scene = build->scene;
    const uint8_t *order = painter->list[priority];
    volatile uint32_t *list = CONS32_GFX2_LIST;
    uint32_t word = build->part.word, programs = 0, n = painter->count[priority];

    for (; n > 0 && word < GFX2_PART_LAST; n--) {
        uint32_t index = order[n - 1u];
        uint32_t program = GFX2_PROGRAM_SPRITE + (scene->kind[index] >> 2);
        uint32_t bit = 1u << (index & 31u);
        if ((scene->dirty[index / 32u] & bit) != 0) {
            sprite_slot(build, index);
            scene->dirty[index / 32u] &= ~bit;
        }
        if (build->program != program) {
            build->program = program;
            list[word++] = OP_PROG | PROGRAM_WORDS | program;
            programs++;
        }
        list[word++] = OP_DRAWD | (GFX2_SLOT_SPRITES + index);
    }
    build->part.full = build->part.full || n != 0;
    build->part.body += word - build->part.word;
    build->part.band_cost += programs + DRAW_EDGES * (word - build->part.word - programs);
    build->part.word = word;
}

/* What the sprites add to the frame over all their bands, as draw_cost has it: a box of c
 * columns and r rows has at most c r / 4 + 2 r groups. */
static void sprites_cost(Build *build, const Gfx2Painter *painter)
{
    uint32_t plain = painter->samples[0] / 4u + 2u * painter->rows[0];
    uint32_t affine = painter->samples[1] / 4u + 2u * painter->rows[1];

    build->part.cost += 2u * (painter->rows[0] + painter->rows[1]) + (plain + 1u) / 2u + affine;
}

/* The band body. It is replayed, so it assumes nothing of the state a band starts with: the
 * backdrop's draw selects its program every time. */
static void bands(Build *build, const Gfx2Painter *painter)
{
    const Gfx2Scene *scene = build->scene;
    uint32_t width = scene->size & 0xffffu, height = scene->size >> 16;
    uint32_t band = *CONS32_GFX2_TRAM_OUTPUT_SIZE / ((width + 3u) & ~3u);

    band = band > height ? height : band;
    band = band > 1024u ? 1024u : band;
    gfx2_part_command(&build->part, OP_BANDS | GFX2_SCENE_TARGET, 0);
    gfx2_part_argument(&build->part, band);
    build->part.bands = (height + band - 1u) / band;
    build->part.banded = true;

    build->program = 0;
    select_program(build, GFX2_PROGRAM_BACKDROP);
    draw_scene(build, false);
    for (uint32_t p = 4; p > 0; p--) {
        /* A layer's control holds its enable in bit 0 and its priority in bits 2:1. */
        uint32_t enabled_here = BG_ENABLED + 2u * (p - 1u);
        if ((scene->layer[1][1] & 7u) == enabled_here) {
            background(build, 1);
        }
        if ((scene->layer[0][1] & 7u) == enabled_here) {
            background(build, 0);
        }
        sprites(build, painter, p - 1u);
    }
    /* BANDS costs an edge a band, and ENDB stores the band: 32 edges and 8 a row, with the
     * target's bytes in the frame's memory term. */
    gfx2_part_command(&build->part, OP_ENDB, 1u + 32u);
    build->part.cost += 8u * height + (width * height + 7u) / 8u;
    sprites_cost(build, painter);
}

/* The surfaces the programs sample, and slot 165: each enabled layer's map and tile block where
 * the plan made them resident, with tile base block 0 in LAYER, since the surface begins at the
 * block. */
static void layers(Build *build)
{
    uint32_t uniforms[CONS32_GFX2_SLOT_WORDS] = {0};

    for (uint32_t layer = 0; layer < 2u; layer++) {
        const uint32_t *values = build->scene->layer[layer];
        uint32_t control = values[1];
        uint32_t *block = uniforms + (layer == 0 ? 0u : 2u);
        block[0] = values[0];
        block[1] = control & ~BG_BLOCK;
        for (uint32_t i = 2; layer == 1u && i < 8u; i++) {
            block[i] = values[i];
        }
        if ((control & BG_ENABLED) == 0) {
            continue;
        }
        uint32_t row = 64u << ((control >> 4) & 3u); /* two bytes a tile */
        uint32_t tall = 32u << ((control >> 6) & 3u);
        uint32_t tiles = GFX2_TILE_STORE + GFX2_MAP_BYTES * ((control >> 8) & 7u);
        uint32_t map = GFX2_MAP_STORE + GFX2_MAP_BYTES * layer;
        Gfx2Run run;
        /* The block may lie inside a longer range that sprites' runs made of it. */
        gfx2_need_run(GFX2_SPACE_INPUT, tiles, GFX2_MAP_BYTES, &run);
        gfx2_scene_surface(&build->part, GFX2_SCENE_TILES + layer,
                           run.offset + (tiles - run.source), 128u | 512u << 16, 64, WORD3_TILES);
        gfx2_need_run(GFX2_SPACE_MAP, map, row * tall, &run);
        gfx2_scene_surface(&build->part, GFX2_SCENE_MAPS + layer, run.offset + (map - run.source),
                           row | tall << 16, row, WORD3_MAP);
    }
    gfx2_slot_write(GFX2_SLOT_UNIFORMS, uniforms);
}

/* Every sprite's slot is out of date once a batch has used the slots for transfers, or what is
 * resident has moved since the slots were written. */
static void slots_check(Gfx2Scene *scene)
{
    uint32_t layout = gfx2_residency_layout();

    if (gfx2_state.sprites_stale || scene->layout != layout) {
        for (uint32_t word = 0; word < GFX2_SPRITES / 32u; word++) {
            scene->dirty[word] = 0xffffffffu;
        }
        gfx2_state.sprites_stale = false;
        scene->layout = layout;
    }
}

bool gfx2_scene_build(Gfx2Scene *scene, const Gfx2Painter *painter, const Gfx2Plan *plan)
{
    Build build;
    uint32_t input = *CONS32_GFX2_TRAM_INPUT_SIZE;

    build.scene = scene;
    build.run.source = 0;
    build.run.end = 0;
    build.run.offset = 0;
    gfx2_part_begin(&build.part);
    if (gfx2_state.programs_stale) {
        gfx2_programs_write();
    }
    gfx2_stores_head(&build.part);
    loads(&build, plan);
    gfx2_scene_surface(&build.part, GFX2_SCENE_TARGET, 0, scene->size, SCENE_STRIDE, WORD3_TARGET);
    layers(&build);
    if ((painter->count[0] | painter->count[1] | painter->count[2] | painter->count[3]) != 0) {
        slots_check(scene);
        input = input > SPRITE_AREA ? SPRITE_AREA : input;
        gfx2_scene_surface(&build.part, GFX2_SCENE_SPRITE_TILES, 0, 128u | (input / 64u) << 16, 64,
                           WORD3_TILES);
        bind(&build, GFX2_BIND_SPRITE_TILES, GFX2_SCENE_SPRITE_TILES);
    }
    gfx2_part_command(&build.part, OP_UNI, 1);
    gfx2_part_argument(&build.part, scene->backdrop);
    bands(&build, painter);
    return gfx2_part_end(&build.part);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
