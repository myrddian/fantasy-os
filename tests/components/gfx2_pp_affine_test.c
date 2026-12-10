/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_test.h"

#include "../../hardware/devices/gfx2_pp.h"
#include "../../hardware/devices/video_internal.h"

#include <string.h>

/* The affine numerators (pixel-processor ISA v1, §Affine accumulators; ruling D9) against the V1
 * device, which samples through the same matrices. V1 returns a pixel, not a coordinate, so its
 * tiles are made to tell: in pass p every pixel of tile t holds the nibble 1 + f, where f is the
 * pixel's column, its row, or one of four 3-bit digits of t. Six passes give the tile and the
 * pixel within it, and so the coordinate V1 computed. */

#define CASES 10000
#define PASSES 6
#define TILES 8192
#define MAP_SIDE 128 /* Tiles: the 1,024 x 1,024 pixel BG1 map of width and height code 2. */
#define MAP_PIXELS (8 * MAP_SIDE)
#define SPRITE_PIXELS 512 /* A 64 x 64 tile sprite. */
#define BG1_AFFINE UINT32_C(0x000010A1)
#define BG1_WRAP UINT32_C(0x00002000)
#define LIMIT (INT64_C(1) << 50)

typedef struct {
    uint32_t uniform[GFX2_UNIFORMS];
    int32_t x, y;
} Case;

/* What the passes told of one V1 sample: the tile, the pixel in it and the palette bank, or
 * visible clear when V1 gave a transparent pixel. */
typedef struct {
    uint32_t tile, x, y, bank;
    bool visible;
} Probe;

static uint32_t seed;

static uint32_t next_random(void)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
}

/* A random word sign-extended from 32 - shift bits, so small magnitudes occur too. */
static uint32_t random_signed(uint32_t shift)
{
    uint32_t value = next_random() >> shift;
    uint32_t sign = UINT32_C(0x80000000) >> shift;
    return (value ^ sign) - sign;
}

static uint32_t probe_digit(uint32_t pass, uint32_t tile, uint32_t x, uint32_t y)
{
    if (pass < 2) {
        return pass == 0 ? x : y;
    }
    return (tile >> (3 * (pass - 2))) & 7u;
}

static void put_probe_tiles(uint8_t *state, uint32_t pass)
{
    uint8_t *tiles = state + CONS32_TILE_OFFSET;
    memset(tiles, 0, 32 * TILES);
    for (uint32_t i = 0; i < 64 * TILES; i++) {
        uint32_t tile = i / 64, x = i % 8, y = (i / 8) % 8;
        uint32_t nibble = 1 + probe_digit(pass, tile, x, y);
        tiles[32 * tile + 4 * y + x / 2] |= (uint8_t)(nibble << (4 * (x % 2)));
    }
}

static void probe_add(Probe *probe, uint32_t pass, uint32_t pixel)
{
    if (pass == 0) {
        *probe = (Probe){.visible = pixel != 0, .bank = pixel >> 4};
    }
    assert(probe->visible == (pixel != 0));
    if (pixel == 0) {
        return;
    }
    assert(pixel >> 4 == probe->bank);
    uint32_t digit = (pixel & 15u) - 1;
    assert(digit < 8);
    if (pass == 0) {
        probe->x = digit;
    } else if (pass == 1) {
        probe->y = digit;
    } else {
        probe->tile |= digit << (3 * (pass - 2));
    }
}

/* Map entry n of BG1 names tile n mod 1,024 with bank n / 1,024, so a sample tells its entry. */
static uint8_t *v1_machine(void)
{
    uint8_t *state = calloc(CONS32_DEVICE_BYTES, 1);
    assert(state != NULL);
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    uint8_t *map = state + CONS32_MAP_OFFSET + (CONS32_SPRITE_OFFSET - CONS32_MAP_OFFSET) / 2;
    for (uint32_t n = 0; n < MAP_SIDE * MAP_SIDE; n++) {
        map[2 * n] = (uint8_t)n;
        map[2 * n + 1] = (uint8_t)(((n >> 8) & 3u) | (n >> 10) << 4);
    }
    return state;
}

/* Background cases: every fourth has full 32-bit entries, the others smaller ones. */
static void background_case(Case *c, uint32_t i)
{
    memset(c, 0, sizeof *c);
    for (uint32_t u = GFX2_U_PA; u <= GFX2_U_REF_Y; u++) {
        c->uniform[u] = random_signed(8 * (i % 4));
    }
    c->x = (int32_t)(next_random() % CONS32_SCENE_STRIDE);
    c->y = (int32_t)(next_random() % CONS32_SCREEN_HEIGHT);
}

static VideoSceneRow background_row(const Case *c)
{
    VideoSceneRow row = {0};
    row.values[COPPER_BG1_PA] = c->uniform[GFX2_U_PA];
    row.values[COPPER_BG1_PB] = c->uniform[GFX2_U_PB];
    row.values[COPPER_BG1_PC] = c->uniform[GFX2_U_PC];
    row.values[COPPER_BG1_PD] = c->uniform[GFX2_U_PD];
    row.values[COPPER_BG1_REF_X] = c->uniform[GFX2_U_REF_X];
    row.values[COPPER_BG1_REF_Y] = c->uniform[GFX2_U_REF_Y];
    return row;
}

/* The V2 coordinate of a case: floor_div of each numerator, each below 2^50 in magnitude. */
static void v2_source(const Case *c, bool sprite, int64_t *sx, int64_t *sy)
{
    int64_t ax, ay;
    gfx2_pp_numerators(c->uniform, sprite, c->x, c->y, &ax, &ay);
    assert(ax > -LIMIT && ax < LIMIT && ay > -LIMIT && ay < LIMIT);
    *sx = video_floor_div17(ax);
    *sy = video_floor_div17(ay);
}

/* The coordinate a probe tells, for a picture pitch tiles wide. */
static void probe_point(const Probe *probe, uint32_t entry, uint32_t pitch, int64_t *px,
                        int64_t *py)
{
    *px = 8 * (entry % pitch) + probe->x;
    *py = 8 * (entry / pitch) + probe->y;
}

static bool inside(int64_t sx, int64_t sy, int64_t side)
{
    return sx >= 0 && sy >= 0 && sx < side && sy < side;
}

/* With V1's wrap bit the coordinate is known modulo the map; without it V1 shows exactly the
 * points inside the map. */
static uint32_t background_check(const Case *c, const Probe *wrapped, const Probe *clipped)
{
    int64_t sx, sy, px, py;
    v2_source(c, false, &sx, &sy);
    assert(wrapped->visible);
    probe_point(wrapped, wrapped->bank << 10 | wrapped->tile, MAP_SIDE, &px, &py);
    assert(px == video_mod(sx, MAP_PIXELS) && py == video_mod(sy, MAP_PIXELS));
    assert(clipped->visible == inside(sx, sy, MAP_PIXELS));
    if (clipped->visible) {
        probe_point(clipped, clipped->bank << 10 | clipped->tile, MAP_SIDE, &px, &py);
        assert(px == sx && py == sy);
    }
    return clipped->visible;
}

static void backgrounds_match_v1(uint8_t *state, Case *cases, Probe *wrapped, Probe *clipped)
{
    seed = 0x00C0FFEE;
    for (uint32_t i = 0; i < CASES; i++) {
        background_case(&cases[i], i);
    }
    for (uint32_t pass = 0; pass < PASSES; pass++) {
        put_probe_tiles(state, pass);
        for (uint32_t i = 0; i < CASES; i++) {
            VideoSceneRow row = background_row(&cases[i]);
            uint32_t x = (uint32_t)cases[i].x, y = (uint32_t)cases[i].y;
            video_write(state, VIDEO_BG1_CONTROL, BG1_AFFINE | BG1_WRAP);
            probe_add(&wrapped[i], pass, video_background_sample_row(state, &row, 1, x, y));
            video_write(state, VIDEO_BG1_CONTROL, BG1_AFFINE);
            probe_add(&clipped[i], pass, video_background_sample_row(state, &row, 1, x, y));
        }
    }
    uint32_t seen = 0;
    for (uint32_t i = 0; i < CASES; i++) {
        seen += background_check(&cases[i], &wrapped[i], &clipped[i]);
    }
    assert(seen >= CASES / 10 && seen <= CASES - CASES / 10);
}

/* Sprite cases: a random position, a pivot that is in the sprite in every second case, and a
 * pixel within 1,024 of the position. */
static void sprite_case(Case *c, uint32_t i)
{
    memset(c, 0, sizeof *c);
    for (uint32_t u = GFX2_U_PA; u <= GFX2_U_PD; u++) {
        c->uniform[u] = random_signed(8 * (i % 4));
    }
    c->uniform[GFX2_U_SPRITE_POSITION] = next_random();
    c->uniform[GFX2_U_SPRITE_PIVOT] = next_random();
    if (i % 2 == 0) {
        c->uniform[GFX2_U_SPRITE_PIVOT] = next_random() % SPRITE_PIXELS | next_random() % SPRITE_PIXELS << 16;
    }
    c->x = video_signed_halfword(c->uniform[GFX2_U_SPRITE_POSITION]) + (int32_t)(next_random() % 2048) - 1024;
    c->y = video_signed_halfword(c->uniform[GFX2_U_SPRITE_POSITION] >> 16) + (int32_t)(next_random() % 2048) -
           1024;
}

/* The V1 descriptor of a case: an affine sprite of 64 x 64 tiles from tile 0 in bank 5, whose
 * scene box is the 2,048 x 2,048 pixels around its position. */
static void sprite_descriptor(const Case *c, uint8_t *descriptor)
{
    const uint32_t words[10] = {c->uniform[GFX2_U_SPRITE_POSITION],
                                c->uniform[GFX2_U_SPRITE_PIVOT],
                                UINT32_C(0x3F3F0000),
                                VIDEO_SPRITE_ENABLE | VIDEO_SPRITE_AFFINE | UINT32_C(0x500),
                                c->uniform[GFX2_U_PA],
                                c->uniform[GFX2_U_PB],
                                c->uniform[GFX2_U_PC],
                                c->uniform[GFX2_U_PD],
                                UINT32_C(0xFC00FC00),
                                UINT32_C(0x07FF07FF)};
    for (uint32_t word = 0; word < 10; word++) {
        gfx2_le_put(descriptor + 4 * word, words[word]);
    }
}

static uint32_t sprite_check(const Case *c, const Probe *probe)
{
    int64_t sx, sy, px, py;
    v2_source(c, true, &sx, &sy);
    assert(probe->visible == inside(sx, sy, SPRITE_PIXELS));
    if (probe->visible) {
        probe_point(probe, probe->tile, SPRITE_PIXELS / 8, &px, &py);
        assert(px == sx && py == sy && probe->bank == 5);
    }
    return probe->visible;
}

static void sprites_match_v1(uint8_t *state, Case *cases, Probe *probes)
{
    seed = 0x5EED5EED;
    for (uint32_t i = 0; i < CASES; i++) {
        sprite_case(&cases[i], i);
    }
    for (uint32_t pass = 0; pass < PASSES; pass++) {
        put_probe_tiles(state, pass);
        for (uint32_t i = 0; i < CASES; i++) {
            uint8_t descriptor[40];
            sprite_descriptor(&cases[i], descriptor);
            uint32_t sample = video_sprite_sample(state, descriptor, cases[i].x, cases[i].y);
            probe_add(&probes[i], pass, sample);
        }
    }
    uint32_t seen = 0;
    for (uint32_t i = 0; i < CASES; i++) {
        seen += sprite_check(&cases[i], &probes[i]);
    }
    assert(seen >= CASES / 10 && seen <= CASES - CASES / 10);
}

static void numerators_match_v1(void)
{
    uint8_t *state = v1_machine();
    Case *cases = calloc(CASES, sizeof *cases);
    Probe *probes = calloc(2 * CASES, sizeof *probes);
    assert(cases != NULL && probes != NULL);
    backgrounds_match_v1(state, cases, probes, probes + CASES);
    sprites_match_v1(state, cases, probes);
    free(probes);
    free(cases);
    free(state);
}

/* The hardware's adds over a 16 x 4 rectangle: lane 0 of the first group of row 0 from the
 * formula, then 2 x PB (PD for AY) a row, 8 x PA (PC) a group and 2k x PA (PC) for lane k. */
static void additive_case(const uint32_t *uniform, bool sprite)
{
    int64_t pa = video_signed_word(uniform[GFX2_U_PA]), pb = video_signed_word(uniform[GFX2_U_PB]);
    int64_t pc = video_signed_word(uniform[GFX2_U_PC]), pd = video_signed_word(uniform[GFX2_U_PD]);
    int64_t row_x, row_y;
    gfx2_pp_numerators(uniform, sprite, 0, 0, &row_x, &row_y);
    for (int32_t y = 0; y < 4; y++) {
        int64_t group_x = row_x, group_y = row_y;
        for (int32_t g = 0; g < 4; g++) {
            for (int32_t k = 0; k < 4; k++) {
                int64_t ax, ay;
                gfx2_pp_numerators(uniform, sprite, 4 * g + k, y, &ax, &ay);
                assert(ax == group_x + 2 * k * pa && ay == group_y + 2 * k * pc);
            }
            group_x += 8 * pa;
            group_y += 8 * pc;
        }
        row_x += 2 * pb;
        row_y += 2 * pd;
    }
}

static void numerators_additive(void)
{
    seed = 0x0ADD171F;
    for (uint32_t i = 0; i < 64; i++) {
        uint32_t uniform[GFX2_UNIFORMS] = {0};
        for (uint32_t u = GFX2_U_PA; u <= GFX2_U_SPRITE_PIVOT; u++) {
            uniform[u] = random_signed(8 * (i % 4));
        }
        additive_case(uniform, false);
        additive_case(uniform, true);
    }
    /* The reset matrix: the identity. */
    uint32_t identity[GFX2_UNIFORMS] = {[GFX2_U_PA] = GFX2_UNIFORM_ONE, [GFX2_U_PD] = GFX2_UNIFORM_ONE};
    additive_case(identity, false);
    additive_case(identity, true);
}

/* Every corner of the inputs: matrix entries of 80000000 and 7FFFFFFF, references of 7FFFFFFF
 * and 80000000, x and y of 0 and 4,095, and sprite positions and pivots of 8000 and 7FFF. */
static void numerators_bound(void)
{
    static const uint32_t word[2] = {UINT32_C(0x80000000), UINT32_C(0x7FFFFFFF)};
    static const uint32_t half[2] = {UINT32_C(0x8000), UINT32_C(0x7FFF)};
    for (uint32_t bits = 0; bits < 4096; bits++) {
        uint32_t uniform[GFX2_UNIFORMS] = {0};
        for (uint32_t u = GFX2_U_PA; u <= GFX2_U_REF_Y; u++) {
            uniform[u] = word[(bits >> (u - GFX2_U_PA)) & 1u];
        }
        uniform[GFX2_U_SPRITE_POSITION] = half[(bits >> 6) & 1u] | half[(bits >> 7) & 1u] << 16;
        uniform[GFX2_U_SPRITE_PIVOT] = half[(bits >> 8) & 1u] | half[(bits >> 9) & 1u] << 16;
        int32_t x = (bits >> 10) & 1u ? 4095 : 0;
        int32_t y = (bits >> 11) & 1u ? 4095 : 0;
        for (uint32_t sprite = 0; sprite < 2; sprite++) {
            int64_t ax, ay;
            gfx2_pp_numerators(uniform, sprite != 0, x, y, &ax, &ay);
            assert(ax > -LIMIT && ax < LIMIT && ay > -LIMIT && ay < LIMIT);
        }
    }
}

/* The two formulas on small integers, where the floor would hide a wrong low bit: PA 3, PB 5,
 * PC -7, PD 11, REF 13 and -17 at pixel (2, 3), and for the sprite X 1, Y -1, PX 2, PY -3. */
static void numerators_exact(void)
{
    const uint32_t uniform[GFX2_UNIFORMS] = {[GFX2_U_PA] = 3, [GFX2_U_PB] = 5, [GFX2_U_PC] = 0xFFFFFFF9,
                                             [GFX2_U_PD] = 11, [GFX2_U_REF_X] = 13, [GFX2_U_REF_Y] = 0xFFFFFFEF,
                                             [GFX2_U_SPRITE_POSITION] = 0xFFFF0001, [GFX2_U_SPRITE_PIVOT] = 0xFFFD0002};
    int64_t ax, ay;
    gfx2_pp_numerators(uniform, false, 2, 3, &ax, &ay);
    assert(ax == 2 * 13 + 3 * 5 + 5 * 7 && ay == 2 * -17 - 7 * 5 + 11 * 7);
    gfx2_pp_numerators(uniform, true, 2, 3, &ax, &ay);
    assert(ax == 2 * 131072 + 3 * 3 + 5 * 9 && ay == -3 * 131072 - 7 * 3 + 11 * 9);
}

/* The three modes of gfx2_pp_source, and the sprite form of LIN. */
static void source_modes(void)
{
    Gfx2PpRow row = {.uniform = {[GFX2_U_SCROLL] = 0xFFFF0003, [GFX2_U_PA] = 0x00030000, [GFX2_U_PD] = 0xFFFF0000,
                                 [GFX2_U_SPRITE_POSITION] = 0xFFFE0005, [GFX2_U_SPRITE_PIVOT] = 0x0007FFFF}};
    Gfx2Lane lane = {.x = 9, .y = 4, .r = {[3] = 0xFFFFFFF0, [6] = 77}};
    int64_t sx, sy;
    gfx2_pp_source(&row, GFX2_FETCH(GFX2_FOP_TEX, 0, GFX2_CM_LIN, 0, 0, 0, 0), &lane, &sx, &sy);
    assert(sx == 12 && sy == 65539);
    gfx2_pp_source(&row, GFX2_FETCH(GFX2_FOP_SPR, 0, GFX2_CM_LIN, 0, 0, 0, 0), &lane, &sx, &sy);
    assert(sx == -1 + (9 - 5) && sy == 7 + (4 + 2));
    gfx2_pp_source(&row, GFX2_FETCH(GFX2_FOP_TEX, 0, GFX2_CM_REG, 0, 0, 3, 6), &lane, &sx, &sy);
    assert(sx == -16 && sy == 77);
    /* AFF: floor((3 x 19) / 2) and floor(-9 / 2); for SPR from ux 4 and uy 6. */
    gfx2_pp_source(&row, GFX2_FETCH(GFX2_FOP_TILE, 0, GFX2_CM_AFF, 0, 0, 0, 0), &lane, &sx, &sy);
    assert(sx == 28 && sy == -5);
    gfx2_pp_source(&row, GFX2_FETCH(GFX2_FOP_SPR, 0, GFX2_CM_AFF, 0, 0, 0, 0), &lane, &sx, &sy);
    assert(sx == -1 + 13 && sy == 7 - 7);
}

void test_gfx2_pp_affine(void)
{
    numerators_match_v1();
    numerators_additive();
    numerators_bound();
    numerators_exact();
    source_modes();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
