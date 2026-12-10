/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_v1_scene.h"

#include "../../hardware/devices/gfx2_cp.h"
#include "../../hardware/devices/video_internal.h"

/* The list of a V1 scene, in V1's painter's order (pixel-processor ISA v1, §V1 equivalence): the
 * backdrop, then for priority 3 down to 0, BG1, BG0 and that priority's accepted sprites from
 * the highest index down. The band body is replayed, so it may assume nothing of the state a
 * band starts with: the backdrop draw selects its program and its row table every time. */

#define BG_AFFINE UINT32_C(0x1000)
#define ROWTAB_ENABLE UINT32_C(0x100)
#define PROGRAM_WORDS 2

typedef struct {
    const uint8_t *v1;
    uint8_t *v2;
    bool row_tables;
    uint32_t size;    /* The V1 scene size word, which is also a DRAW's size word. */
    uint32_t words;   /* List words written so far. */
    uint32_t program; /* The slot of the program the body selected last, or 0. */
    bool table;       /* Whether the body left a row table enabled. */
} List;

static void emit(List *list, uint32_t word)
{
    assert(list->words < GFX2_LIST_WORDS - 1);
    gfx2_put_list(list->v2, list->words++, word);
}

static void command(List *list, uint32_t opcode, uint32_t imm)
{
    emit(list, opcode << 24 | imm);
}

static void command1(List *list, uint32_t opcode, uint32_t imm, uint32_t argument)
{
    emit(list, opcode << 24 | UINT32_C(1) << 16 | imm);
    emit(list, argument);
}

static void bind(List *list, uint32_t binding, uint32_t slot)
{
    command(list, GFX2_OP_SURF, slot << 8 | binding);
}

/* A PROG when the kind of draw changes. */
static void select_program(List *list, uint32_t slot)
{
    if (list->program != slot) {
        command(list, GFX2_OP_PROG, (PROGRAM_WORDS - 1) << 8 | slot);
        list->program = slot;
    }
}

/* The row table of binding S*n* over count uniforms from U*first*, when the scene has tables. */
static void rows_on(List *list, uint32_t binding, uint32_t first, uint32_t count)
{
    if (list->row_tables) {
        command1(list, GFX2_OP_ROWTAB, ROWTAB_ENABLE | binding, (count - 1) << 8 | first);
        list->table = true;
    }
}

/* Sprites take no row values: a BG1 table would replace the matrix DRAWD loads. */
static void rows_off(List *list)
{
    if (list->table) {
        command1(list, GFX2_OP_ROWTAB, 0, 0);
        list->table = false;
    }
}

static void load_uniforms(List *list, uint32_t slot, uint32_t count)
{
    command1(list, GFX2_OP_UNIL, slot, (count - 1) << 8 | GFX2_U_SCROLL);
}

static void draw_scene(List *list)
{
    emit(list, (uint32_t)GFX2_OP_DRAW << 24 | UINT32_C(2) << 16);
    emit(list, 0);
    emit(list, list->size);
}

static void backdrop(List *list)
{
    list->program = 0;
    select_program(list, GFX2_V1_PROG_BACKDROP);
    rows_on(list, GFX2_V1_S_ROWS_BACKDROP, 0, 1);
    draw_scene(list);
}

/* BG0 takes SCROLL and LAYER from its block and SCROLL from its table. BG1 takes U16-U23 from
 * its table, or from its block: a DRAWD before it has left a sprite's matrix in U18-U21
 * (ruling D7). Only BG1 can be affine. */
static void background(List *list, uint32_t layer)
{
    bind(list, GFX2_V1_S_MAP, GFX2_V1_MAP0 + layer);
    if (layer == 0) {
        load_uniforms(list, GFX2_V1_UNIFORMS_BG0, 2);
        rows_on(list, GFX2_V1_S_ROWS_BG0, GFX2_U_SCROLL, 1);
    } else if (list->row_tables) {
        rows_on(list, GFX2_V1_S_ROWS_BG1, GFX2_U_SCROLL, 8);
    } else {
        load_uniforms(list, GFX2_V1_UNIFORMS_BG1, 8);
    }
    bool affine = layer == 1 && (video_read(list->v1, VIDEO_BG1_CONTROL) & BG_AFFINE);
    select_program(list, affine ? GFX2_V1_PROG_TILE_AFFINE : GFX2_V1_PROG_TILE);
    draw_scene(list);
}

/* The accepted sprites of one priority, from the highest index down (ruling C9: the plan, with
 * V1's budget and drop rule, is the library's). */
static void sprites(List *list, const Sprite_Plan *plan, uint32_t priority)
{
    for (uint32_t i = VIDEO_SPRITE_COUNT; i > 0; i--) {
        uint32_t sprite = i - 1;
        const uint8_t *descriptor = list->v1 + CONS32_SPRITE_OFFSET + VIDEO_SPRITE_BYTES * sprite;
        uint32_t control = gfx2_le(descriptor + 12);
        if (!(plan->accepted[sprite / 8] & (1u << (sprite % 8))) ||
            ((control >> 4) & 3u) != priority) {
            continue;
        }
        rows_off(list);
        bool affine = control & VIDEO_SPRITE_AFFINE;
        select_program(list, affine ? GFX2_V1_PROG_SPRITE_AFFINE : GFX2_V1_PROG_SPRITE);
        command(list, GFX2_OP_DRAWD, GFX2_V1_SPRITES + sprite);
    }
}

/* What comes before the body: the bindings that never change, and the backdrop in U0. */
static void preamble(List *list)
{
    bind(list, GFX2_V1_S_TILES, GFX2_V1_TILES);
    if (list->row_tables) {
        bind(list, GFX2_V1_S_ROWS_BACKDROP, GFX2_V1_ROWS_BACKDROP);
        bind(list, GFX2_V1_S_ROWS_BG0, GFX2_V1_ROWS_BG0);
        bind(list, GFX2_V1_S_ROWS_BG1, GFX2_V1_ROWS_BG1);
    }
    command1(list, GFX2_OP_UNI, 0, video_read(list->v1, VIDEO_BACKDROP));
}

void gfx2_v1_list(const uint8_t *v1, uint8_t *v2, const Gfx2V1Options *options)
{
    List list = {.v1 = v1, .v2 = v2, .row_tables = options->row_tables};
    list.size = video_read(v1, VIDEO_SCENE_SIZE);
    uint32_t bg0 = video_read(v1, VIDEO_BG0_CONTROL);
    uint32_t bg1 = video_read(v1, VIDEO_BG1_CONTROL);
    Sprite_Plan plan;
    video_plan_sprites(v1, list.size, &plan);

    preamble(&list);
    command1(&list, GFX2_OP_BANDS, GFX2_V1_TARGET, options->band_height);
    backdrop(&list);
    for (uint32_t p = 4; p > 0; p--) {
        uint32_t priority = p - 1;
        /* A layer's control holds its enable in bit 0 and its priority in bits 2:1. */
        uint32_t enabled_here = 1 + 2 * priority;
        if ((bg1 & 7u) == enabled_here) {
            background(&list, 1);
        }
        if ((bg0 & 7u) == enabled_here) {
            background(&list, 0);
        }
        sprites(&list, &plan, priority);
    }
    command(&list, GFX2_OP_ENDB, 0);
    emit(&list, 0);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
