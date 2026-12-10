/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_pp_tiles_test.h"

/* TILE (pixel-processor ISA v1, §TILE, §Residency; rulings P2 and D10). S0 is bound to slot 2,
 * the map: a map-RAM surface 64 bytes by 32 rows, a 32 x 32 map, that ends on the last byte of
 * map RAM and holds entry 0 everywhere unless a case says otherwise. S1 is the tile set. */

#define MAP 2
#define MAP_BYTES 2048
#define MAP_BASE (GFX2_MIN_MAP - MAP_BYTES)
#define MAP_SIZE UINT32_C(0x00200040)
#define MAP_WORD3 UINT32_C(0x80000023)
#define TILE_LIN UINT32_C(0x20100000)
#define TILE_AFF UINT32_C(0x20900000)
#define ONE UINT32_C(0x00010000)
#define LAYER_WRAP UINT32_C(0x00002000)

static DrawSet set;

/* What a case varies: the fetch, SCROLL, LAYER, PA and REF_X, and the map surface's base and
 * size. */
typedef struct {
    uint32_t fetch, scroll, layer, pa, ref_x, map_base, map_size;
} TileCase;

static const TileCase plain = {TILE_LIN, 0, 0, ONE, 0, MAP_BASE, MAP_SIZE};

static void tile_set(const TileCase *c)
{
    draw_set_reset(&set);
    draw_set_surface(&set, MAP, c->map_base, c->map_size, 64, MAP_WORD3);
    tiles_set_surface(&set);
    tiles_set_program(&set, c->fetch);
    const uint32_t list[] = {SURF(0, MAP), SURF(1, TILES), UNI(GFX2_U_SCROLL), c->scroll,
                             UNI(GFX2_U_LAYER), c->layer, UNI(GFX2_U_PA), c->pa,
                             UNI(GFX2_U_REF_X), c->ref_x, PROG_BACKDROP, BANDS1, 8, DRAW, 0, FULL,
                             PROG36, DRAW, 0, FULL, ENDB, 0};
    draw_set_list(&set, list, 22);
}

/* A machine for the case, with the map surface's bytes zeroed. */
static uint8_t *tile_machine(const TileCase *c)
{
    tile_set(c);
    uint8_t *state = tiles_machine(&set);
    memset(gfx2_tram_map(state) + c->map_base, 0, 64 * (c->map_size >> 16));
    return state;
}

static void put_entry(uint8_t *state, const TileCase *c, uint32_t index, uint32_t entry)
{
    uint8_t *at = gfx2_tram_map(state) + c->map_base + 2 * index;
    at[0] = (uint8_t)entry;
    at[1] = (uint8_t)(entry >> 8);
}

/* Runs the case with one map entry set, and expects value at the points and 7 elsewhere. */
static void tile_case(const TileCase *c, uint32_t index, uint32_t entry, const uint32_t *points,
                      uint32_t count, uint32_t value)
{
    uint8_t *state = tile_machine(c);
    put_entry(state, c, index, entry);
    tiles_run(state);
    tiles_expect(state, points, count, value);
    gfx2_free(state);
}

static void tile_entry(void)
{
    const uint32_t at[] = {XY(2, 0)}, flipped[] = {XY(5, 0)}, turned[] = {XY(2, 7)};
    tile_case(&plain, 0, 0x3001, at, 1, 0x35);
    tile_case(&plain, 0, 0x3401, flipped, 1, 0x35);
    tile_case(&plain, 0, 0x3801, turned, 1, 0x35);
    /* The second entry of the row is the second tile. */
    const uint32_t second[] = {XY(10, 0)};
    tile_case(&plain, 1, 0xF001, second, 1, 0xF5);
}

static void tile_scroll_wrap(void)
{
    const uint32_t at[] = {XY(2, 0)};
    TileCase c = plain;
    c.scroll = 0x00000100;
    tile_case(&c, 0, 0x3001, at, 1, 0x35);
    c.scroll = 0x01000000;
    tile_case(&c, 0, 0x3001, at, 1, 0x35);
    c.scroll = 0x00000003;
    const uint32_t scrolled[] = {XY(7, 0)};
    tile_case(&c, 1, 0x3001, scrolled, 1, 0x35);

    /* 64 tiles wide: 256 pixels on is tile column 32, entry 32, which a 32-wide map would put
     * at column 0 of row 1. One row down is entry 64. */
    c.layer = 0x00000010;
    c.scroll = 0x00000100;
    tile_case(&c, 0, 0x3001, at, 0, 0);
    tile_case(&c, 32, 0x3001, at, 1, 0x35);
    c.scroll = 0x00080000;
    tile_case(&c, 64, 0x3001, at, 1, 0x35);
    c.layer = 0;
    tile_case(&c, 64, 0x3001, at, 0, 0);
    tile_case(&c, 32, 0x3001, at, 1, 0x35);
    /* 64 tiles high: 256 rows on is tile row 32, which a 32-high map wraps to row 0. The map
     * surface ends at row 31, so the entry is not resident. */
    c.layer = 0x00000040;
    c.scroll = 0x01000000;
    tile_case(&c, 0, 0x3001, at, 0, 0);
}

static void tile_block(void)
{
    const uint32_t at[] = {XY(2, 0)};
    TileCase c = plain;
    c.layer = 0x00000100;
    tile_case(&c, 0, 0x3001, at, 0, 0);
    /* Block 7 and index 3FF is tile 8,191; block 0 is tile 1 again. Other LAYER bits are
     * ignored. */
    c.layer = 0x00000700;
    tile_case(&c, 0, 0x33FF, at, 0, 0);
    c.layer = 0xFFFFC80F;
    tile_case(&c, 0, 0x3001, at, 1, 0x35);
}

static void tile_residency(void)
{
    const uint32_t at[] = {XY(2, 0)};
    /* Tile 16 is the 32 bytes after the set, which hold nibble 5. Tile 15 is the set's last. */
    tile_case(&plain, 0, 0x3010, at, 0, 0);
    uint8_t *state = tile_machine(&plain);
    put_entry(state, &plain, 0, 0x300F);
    *tile_byte(state, 15, 31) = 0x90;
    tiles_run(state);
    const uint32_t last[] = {XY(7, 7)};
    tiles_expect(state, last, 1, 0x39);
    gfx2_free(state);

    /* The map cut to 16 rows: tile row 15 is its last, and row 16 holds an entry that is in
     * map RAM but not in the surface. */
    TileCase c = plain;
    c.map_size = 0x00100040;
    c.scroll = 0x00780000;
    tile_case(&c, 15 * 32, 0x3001, at, 1, 0x35);
    c.scroll = 0x00800000;
    tile_case(&c, 16 * 32, 0x3001, at, 0, 0);
    /* The last entry of each map is the last two bytes of map RAM. */
    c.map_base = GFX2_MIN_MAP - 1024;
    c.scroll = 0x007800F8;
    tile_case(&c, 15 * 32 + 31, 0x3001, at, 1, 0x35);
    c = plain;
    c.scroll = 0x00F800F8;
    tile_case(&c, 1023, 0x3001, at, 1, 0x35);

    /* A size code of 3 is transparent everywhere (ruling D10). */
    c = plain;
    c.layer = 0x00000030;
    tile_case(&c, 0, 0x3001, at, 0, 0);
    c.layer = 0x000000C0;
    tile_case(&c, 0, 0x3001, at, 0, 0);
    c.fetch = TILE_AFF;
    c.layer = 0x000020F0;
    tile_case(&c, 0, 0x3001, at, 0, 0);
}

static void tile_affine_wrap(void)
{
    /* PA 0.5: sx = floor((2x + 1) / 4), so the tile's pixel 2 is columns 4 and 5. */
    const uint32_t doubled[] = {XY(4, 0), XY(5, 0)};
    TileCase c = plain;
    c.fetch = TILE_AFF;
    c.pa = 0x00008000;
    tile_case(&c, 0, 0x3001, doubled, 2, 0x35);
    /* REF_X -8: sx is -8 to -1, outside the map, or with the wrap bit tile column 31. */
    c.ref_x = 0xFFF80000;
    tile_case(&c, 31, 0x3001, doubled, 0, 0);
    c.layer = LAYER_WRAP;
    tile_case(&c, 31, 0x3001, doubled, 2, 0x35);
    /* A text layer wraps without the bit. */
    c = plain;
    c.scroll = 0x0000FFF8;
    const uint32_t at[] = {XY(2, 0)};
    tile_case(&c, 31, 0x3001, at, 1, 0x35);
}

/* The guards a commit cannot reach, driven directly. The entry and the tile just past each
 * space are planted, so a read that left its space would show. */
static void tile_guards(void)
{
    uint8_t *state = tile_machine(&plain);
    put_entry(state, &plain, 0, 0x3001);
    put_entry(state, &plain, 1024, 0x3001); /* Output buffer 0, past map RAM. */
    Gfx2Cp cp;
    gfx2_cp_reset(&cp, draw_set_bytes(&set));
    cp.memory = state;
    Gfx2PpRow row;
    gfx2_pp_row_uniforms(&cp, 0, &row);
    Gfx2Surface map, tiles;
    assert(gfx2_surface_read(cp.set, MAP, &map) && gfx2_surface_read(cp.set, TILES, &tiles));

    assert(gfx2_sample_tile(&row, &map, &tiles, false, 2, 0) == 0x35);
    assert(gfx2_sample_tile(&row, &map, &tiles, false, 258, -256) == 0x35);
    assert(gfx2_sample_tile(&row, &map, &tiles, true, 258, 0) == 0);
    assert(gfx2_sample_tile(&row, &map, &tiles, true, 2, -1) == 0);
    assert(gfx2_sample_tile(&row, &map, &tiles, true, INT64_MIN, INT64_MAX) == 0);
    assert(gfx2_sample_tile(&row, &map, &tiles, false, INT64_MIN + 2, INT64_MIN) == 0x35);
    /* 64 tiles high: tile row 32 is the entry just past map RAM. */
    row.uniform[GFX2_U_LAYER] = 0x00000040;
    assert(gfx2_sample_tile(&row, &map, &tiles, false, 2, 256) == 0);
    row.uniform[GFX2_U_LAYER] = 0;

    /* A map whose extent claims more than map RAM, and a set that claims more than TRAM. */
    map.height = 64;
    row.uniform[GFX2_U_LAYER] = 0x00000040;
    assert(gfx2_sample_tile(&row, &map, &tiles, false, 2, 256) == 0);
    map.height = 32;
    row.uniform[GFX2_U_LAYER] = 0;
    put_entry(state, &plain, 0, 0x3010);
    tiles.height = 32;
    assert(gfx2_sample_tile(&row, &map, &tiles, false, 2, 0) == 0);
    tiles.height = 16;
    put_entry(state, &plain, 0, 0x3001);

    /* Surfaces of the wrong space or format, and no memory. */
    tiles.format = 3;
    assert(gfx2_sample_tile(&row, &map, &tiles, false, 2, 0) == 0);
    tiles.format = 2;
    tiles.space = GFX2_SPACE_MAP;
    assert(gfx2_sample_tile(&row, &map, &tiles, false, 2, 0) == 0);
    tiles.space = GFX2_SPACE_INPUT;
    /* A map in input TRAM, where the same address holds the same entry. */
    gfx2_tram_input(state)[MAP_BASE] = 0x01;
    gfx2_tram_input(state)[MAP_BASE + 1] = 0x30;
    map.space = GFX2_SPACE_INPUT;
    assert(gfx2_sample_tile(&row, &map, &tiles, false, 2, 0) == 0);
    map.space = GFX2_SPACE_MAP;
    assert(gfx2_sample_tile(&row, &map, &tiles, false, 2, 0) == 0x35);
    cp.memory = NULL;
    assert(gfx2_sample_tile(&row, &map, &tiles, false, 2, 0) == 0);
    gfx2_free(state);
}

/* gfx2_resident: the bytes lie inside [BASE, BASE + (height - 1) x STRIDE + row bytes). */
static void resident(void)
{
    const Gfx2Surface surface = {.base = 100, .width = 5, .height = 3, .stride = 8, .row_bytes = 5};
    assert(gfx2_resident(&surface, 100, 1) && gfx2_resident(&surface, 100, 21));
    assert(gfx2_resident(&surface, 120, 1) && gfx2_resident(&surface, 119, 2));
    assert(!gfx2_resident(&surface, 99, 1) && !gfx2_resident(&surface, 99, 2));
    assert(!gfx2_resident(&surface, 121, 1) && !gfx2_resident(&surface, 120, 2));
    assert(!gfx2_resident(&surface, 100, 22) && !gfx2_resident(&surface, 100, 0));
    assert(!gfx2_resident(&surface, UINT64_MAX, 2) && !gfx2_resident(&surface, 0, UINT32_MAX));
    Gfx2Surface empty = surface;
    empty.height = 0;
    assert(!gfx2_resident(&empty, 100, 1));
    const Gfx2Surface top = {.base = UINT32_MAX, .height = UINT32_MAX, .stride = UINT32_MAX,
                             .row_bytes = UINT32_MAX};
    assert(gfx2_resident(&top, UINT32_MAX, UINT32_MAX) && !gfx2_resident(&top, 0, 1));
}

void test_gfx2_pp_tile(void)
{
    tile_entry();
    tile_scroll_wrap();
    tile_block();
    tile_residency();
    tile_affine_wrap();
    tile_guards();
    resident();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
