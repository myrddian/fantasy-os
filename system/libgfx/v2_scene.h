/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LIBGFX_V2_SCENE_H
#define CONS32_LIBGFX_V2_SCENE_H

/* Scenes under the V2 driver (spec/abi/libgfx-v3-frames.md#building-a-scene, #residency),
 * included by v2_internal.h: the scene record, the sprite budget, the stores, the residency
 * plan and the scene part of the list. */

/* The scene's stores and staging in VRAM, and the TRAM spaces of a surface's word 3. */
#define GFX2_TILE_STORE 0x3A0000u
#define GFX2_TILE_STORE_BYTES 262144u
#define GFX2_MAP_STORE 0x3E0000u
#define GFX2_MAP_BYTES 32768u /* one layer's map in the store */
#define GFX2_SCENE_STAGING 0x3F0000u
#define GFX2_SPACE_INPUT 1u
#define GFX2_SPACE_MAP 2u

/* The scene surfaces. The three in VRAM are valid only in a frame that copies from them, so a
 * scene that loads nothing locks no store against uploads. Slots 27 to 29 are the row tables'. */
#define GFX2_SCENE_TARGET 16u /* the scene back page */
#define GFX2_SCENE_TILE_STORE 17u /* the tile store, */
#define GFX2_SCENE_MAP_STORE 18u /* the map store */
#define GFX2_SCENE_STAGE 19u /* and scene staging, as rows of GFX2_EXTENT_ROW bytes */
#define GFX2_SCENE_INPUT 20u /* input TRAM and */
#define GFX2_SCENE_MAP_RAM 21u /* map RAM as such rows, for LOAD */
#define GFX2_SCENE_TILES 22u /* and 23: each background's resident tile block, 4 bpp */
#define GFX2_SCENE_SPRITE_TILES 24u /* the first 262,144 bytes of input TRAM, 4 bpp */
#define GFX2_SCENE_MAPS 25u /* and 26: each background's resident map */

/* An extent is whole rows of 256 bytes in its store and in TRAM, so one surface over each names
 * every extent, as a rectangle 256 bytes wide (frame builder ruling F15). */
#define GFX2_EXTENT_ROW 256u
#define GFX2_SCENE_TRANSFERS 26u /* slots 166 to 191 */
#define GFX2_SPRITE_BUDGET 393216u
#define GFX2_SPRITES 128u
#define GFX2_SPRITE_WORDS 10u /* DRAWD reads words 0 to 9 of a descriptor */
#define GFX2_PART_COMMANDS 2048u /* decoded commands a part may have: half of COMMAND_CAP */
#define GFX2_OP_LOAD 0x30u

/* The scene record: the V1 register and descriptor values, as the scene calls validated them.
 * A layer is SCROLL, its control word, PA to PD, REF_X and REF_Y: uniforms U16 to U23. A sprite
 * is words 0 to 9 of its V1 descriptor, with what the submit would otherwise work out for each
 * sprite at every scene kept beside it from the call that set it: the samples and the rows of
 * its destination box inside the viewport, and the range of the tile store that its run takes.
 * A sprite is dirty until its descriptor slot holds its words: the call that sets it marks it,
 * and so does anything that overwrites the slots or moves what is resident. */
typedef struct {
    uint32_t size, backdrop;
    uint32_t layer[2][8];
    uint32_t enabled[GFX2_SPRITES / 32u]; /* a bit for each enabled sprite */
    uint32_t dirty[GFX2_SPRITES / 32u]; /* a bit for each sprite whose slot is out of date */
    uint32_t layout; /* the residency layout that the clean slots were written for */
    uint32_t sprites[GFX2_SPRITES][GFX2_SPRITE_WORDS];
    uint32_t cost[GFX2_SPRITES];
    uint32_t source[GFX2_SPRITES], end[GFX2_SPRITES];
    uint16_t rows[GFX2_SPRITES];
    uint8_t kind[GFX2_SPRITES]; /* the priority in bits 1:0 and affine in bit 2 */
} Gfx2Scene;

/* v2_scene_record.c: the calls that set the record, after their shared checks. The record is
 * taken from the program's heap by the first of them, or by a submit, and gfx2_scene_record
 * gives it. v2_scene.c: the submit and the poll. gfx2_scene_reset returns the record and
 * empties what the driver knows of TRAM and of scene staging: at open and at close.
 * gfx2_scene_place commits a frame of the scene part that only places the staged map entries,
 * and waits for its publication. With interrupts off it cannot wait: it commits the frame, so
 * that a later call finds the entries placed, and is busy. gfx2_scene_place_step is its commit
 * alone, for a step, which never sleeps: CONS32_DEVICE_BUSY asks for another step. */
Cons32DeviceStatus gfx2_scene_size(uint32_t width, uint32_t height, uint32_t backdrop);
Cons32DeviceStatus gfx2_scene_background(uint32_t layer, const Cons32GfxBackground *background);
Cons32DeviceStatus gfx2_scene_sprite(uint32_t index, const uint32_t *words);
Cons32DeviceStatus gfx2_sprites_disable(uint32_t first, uint32_t count);
Cons32DeviceStatus gfx2_scene_submit(uint32_t *fence);
Cons32DeviceStatus gfx2_scene_poll(uint32_t fence);
Cons32DeviceStatus gfx2_scene_place(void);
Cons32DeviceStatus gfx2_scene_place_step(uint32_t *stamp);
void gfx2_scene_reset(void);
Cons32DeviceStatus gfx2_scene_record(Gfx2Scene **scene);
void gfx2_scene_record_free(void);

/* v2_budget.c: V1's sprite budget (spec/abi/libgfx-v3.md#the-sprite-budget). gfx2_sprite_box
 * gives the samples of a sprite's destination box inside the viewport, 0 for a disabled sprite,
 * and the rows of that box. gfx2_budget applies the rule to the record: it returns the count
 * drawn, with the samples accepted and the count dropped. Its one walk of the enabled sprites
 * also does what the submit would otherwise walk them again for: it lists the accepted sprites
 * by priority, each list in index order, which painter's order reads from its end; it adds up
 * the samples and rows of the plain and of the affine ones, for the frame's cost; and it lists
 * each one's run of tiles as a need (v2_residency.c), `listed` telling whether all had room. */
typedef struct {
    uint8_t list[4][GFX2_SPRITES];
    uint32_t count[4];
    uint32_t samples[2], rows[2];
    bool listed;
} Gfx2Painter;

uint32_t gfx2_sprite_box(const uint32_t *words, uint32_t scene_size, uint32_t *rows);
uint32_t gfx2_budget(const Gfx2Scene *scene, Gfx2Painter *painter, uint32_t *samples,
                     uint32_t *dropped);

/* v2_programs.c: the five programs of slots 160 to 164 (ruling L13). */
#define GFX2_PROGRAM_BACKDROP 160u
#define GFX2_PROGRAM_TILE 161u
#define GFX2_PROGRAM_TILE_AFFINE 162u
#define GFX2_PROGRAM_SPRITE 163u
#define GFX2_PROGRAM_SPRITE_AFFINE 164u
/* The bindings the programs read: the sprites' tiles, a background's map and its tiles. */
#define GFX2_BIND_SPRITE_TILES 0u
#define GFX2_BIND_MAP 1u
#define GFX2_BIND_TILES 2u
void gfx2_programs_write(void);

/* v2_residency.c: what is resident in TRAM (ruling F4). An extent is `bytes` of a store from the
 * VRAM address `source`, resident at `offset` of its space; a sprite run that wraps past tile
 * 8,191 has a source range that passes the store's end. `used` is the plan that last needed it. */
typedef struct {
    uint32_t space, source, bytes, offset, used;
} Gfx2Extent;

enum { GFX2_PLAN_RESIDENT, GFX2_PLAN_STREAMED, GFX2_PLAN_REFUSED };

#define GFX2_SPRITE_AREA 262144u /* where a sprite's rewritten tile base can reach */
#define GFX2_GROUPS GFX2_SCENE_TRANSFERS /* a group loads at least one extent */

/* What a scene's frame loads. The caller gives the scene transfers that are taken already, by
 * the staged map entries, and the plan adds its own: one a load, and two for a run that wraps.
 * - A resident plan has no groups: its loads come before the bands. When they need more
 *   transfers than a part has, `load` holds those of one frame that only loads, `load_frames`
 *   counts such frames before the scene's, and the caller plans again after each.
 * - A streamed plan cuts painter's order into `groups`: group g begins with item
 *   `group_item[g]` of that order and loads `load[group_first[g]]` up to the next group's first
 *   in every band, before it draws: the rows that another group wrote over. The loads from
 *   `group_first[groups]` on come once, before the bands. Its `load_frames` is 1 when the
 *   staged entries must be placed by a frame of their own first. */
typedef struct {
    uint32_t transfers;
    uint32_t loads;
    uint32_t load_frames;
    uint32_t groups;
    uint8_t group_first[GFX2_GROUPS + 1u];
    uint8_t group_item[GFX2_GROUPS + 1u];
    Gfx2Extent load[GFX2_SCENE_TRANSFERS];
} Gfx2Plan;

/* A resident range of a store: its VRAM addresses, and where `source` lies in TRAM once the
 * plan is made. A caller that walks the sprites keeps the last one, and asks again only for a
 * sprite whose run lies outside it. */
typedef struct {
    uint32_t source, end, offset;
} Gfx2Run;

/* v2_needs.c: the ranges of the stores that a scene, or one group of a streamed scene, samples.
 * A need is whole rows; `low` marks one that sprites sample, which must lie in the first
 * 262,144 bytes of input TRAM. A resident plan gives each the table entry that holds it,
 * `extent`, and where its first byte is in TRAM, `offset`. They are listed between
 * gfx2_needs_begin and the plan: gfx2_need adds a range, rounded out to whole rows, and gives
 * the listed range that holds it. It is false when the list is full. gfx2_needs gives the list.
 * gfx2_needs_fit tells whether the listed needs fit TRAM together, laid out with nothing else
 * in it. gfx2_need_pieces is the transfers that load a need: two for a run that wraps.
 * gfx2_need_run gives where a listed range is resident, after a resident plan. The files that
 * compare ranges of the stores share gfx2_range_inside, in v2_needs.h. */
typedef struct {
    uint32_t space, source, bytes, extent, offset;
    bool low;
} Gfx2Need;

void gfx2_needs_begin(void);
bool gfx2_need(uint32_t space, uint32_t source, uint32_t bytes, bool low, Gfx2Run *held);
Gfx2Need *gfx2_needs(uint32_t *count);
bool gfx2_needs_fit(void);
uint32_t gfx2_need_pieces(uint32_t space, uint32_t source, uint32_t bytes);
void gfx2_need_run(uint32_t space, uint32_t source, uint32_t bytes, Gfx2Run *run);

/* v2_residency.c, the plan (spec/abi/libgfx-v3-frames.md#the-plan). gfx2_plan takes the listed
 * needs. When they fit TRAM together it makes them resident: it keeps what is resident, evicts
 * the least recently used extents that the scene does not need and, where that leaves a need
 * without room, lays TRAM out anew. Otherwise the scene is streamed (v2_stream.c) or refused.
 * gfx2_plan_done tells the table whether a resident plan's frame was committed: its loads never
 * ran otherwise, and the extents whose loads wait for a later frame are given up either way.
 * gfx2_residency_touch forgets what was loaded from a range of a store that an upload has
 * changed. gfx2_residency_reset forgets everything, and is the one call for whatever leaves
 * TRAM unknown: an open and a close. A streamed frame's bands write over TRAM, so after it the
 * table is reset too, by gfx2_residency_keep, which then enters the ranges that the frame left
 * where the caller says: the rows that no group wrote anything else over. gfx2_residency_holds
 * tells whether a range of a store is resident at exactly its `offset`.
 * gfx2_residency_layout changes whenever an extent is placed or given up, so what was worked
 * out from the earlier layout is stale. */
uint32_t gfx2_plan(Gfx2Plan *plan, const Gfx2Scene *scene, const Gfx2Painter *painter);
void gfx2_plan_done(bool committed);
void gfx2_residency_touch(uint32_t source, uint32_t bytes);
void gfx2_residency_reset(void);
void gfx2_residency_keep(const Gfx2Extent *kept, uint32_t count);
bool gfx2_residency_holds(const Gfx2Extent *range);
uint32_t gfx2_residency_layout(void);

/* v2_scene_part.c: the scene part as it is written, words 513 to 1,022 with its transfers in
 * slots 166 to 191, and the bounds the driver keeps it in: the decoded commands and the edges. */
typedef struct {
    uint32_t word; /* the next list word */
    uint32_t transfers; /* transfer slots taken */
    uint32_t once, body; /* commands decoded once, and in every band */
    uint32_t cost, band_cost; /* a bound of the edges spent once, and in every band */
    uint32_t bands;
    uint32_t surfaces; /* the scene surfaces this part names, a bit each */
    bool banded; /* inside the band body */
    bool full; /* out of words or transfer slots */
} Gfx2Part;

#define GFX2_PART_LAST 1021u /* the last word a command may take: the closing JUMP is in 1,022 */

void gfx2_part_begin(Gfx2Part *part);
void gfx2_part_command(Gfx2Part *part, uint32_t header, uint32_t cost);
void gfx2_part_argument(Gfx2Part *part, uint32_t value);
void gfx2_part_transfer(Gfx2Part *part, const Gfx2Transfer *transfer);
bool gfx2_part_end(Gfx2Part *part);
/* A scene surface, written when it differs from what its slot holds. gfx2_scene_withdraw clears
 * VALID in the three VRAM surfaces, and gfx2_scene_surfaces_reset forgets the slots. */
void gfx2_scene_surface(Gfx2Part *part, uint32_t slot, uint32_t base, uint32_t size,
                        uint32_t stride, uint32_t word3);
void gfx2_scene_withdraw(void);
void gfx2_scene_surfaces_reset(void);

/* v2_scene_build.c: the scene part of a scene: its loads, then the bands in painter's order.
 * False when the part would pass a bound, which refuses the scene. The build's state is shared
 * with the streamed band body, which draws a group at a time: gfx2_build_background is a
 * layer's surfaces and its draw, and gfx2_build_sprites the draws of a run of sprites, with the
 * slot of each that is dirty. */
typedef struct {
    Gfx2Scene *scene;
    const Gfx2Plan *plan;
    Gfx2Part part;
    Gfx2Run run; /* the resident range that the last sprite's slot was written from */
    uint32_t program; /* the program the body selected last */
    uint32_t group; /* the group being drawn, of a streamed plan */
} Gfx2Build;

bool gfx2_scene_build(Gfx2Scene *scene, const Gfx2Painter *painter, const Gfx2Plan *plan);
void gfx2_build_background(Gfx2Build *build, uint32_t layer);
void gfx2_build_sprites(Gfx2Build *build, const uint8_t *order, uint32_t n);

/* v2_loads.c: the LOADs of a plan's extents `first` up to `end`, with the surfaces they copy
 * between: one each, and two for a sprite run that wraps past the store's end. */
void gfx2_part_loads(Gfx2Part *part, const Gfx2Plan *plan, uint32_t first, uint32_t end);

/* v2_stream.c: the streamed plan and its band body. gfx2_stream_plan cuts painter's order into
 * the fewest consecutive groups whose needs each fit TRAM, and is GFX2_PLAN_REFUSED for an item
 * that does not fit alone and for more extents than a part has transfers. gfx2_stream_run gives
 * where a range is resident while a group draws. gfx2_stream_body is the band body after the
 * backdrop: each group's loads and then its draws. gfx2_layer_needs (v2_scene.c) lists what a
 * layer samples: its tile block and its map. */
uint32_t gfx2_stream_plan(Gfx2Plan *plan, const Gfx2Scene *scene, const Gfx2Painter *painter);
void gfx2_stream_run(uint32_t group, uint32_t space, uint32_t source, uint32_t bytes,
                     Gfx2Run *run);
void gfx2_stream_body(Gfx2Build *build);
bool gfx2_layer_needs(const Gfx2Scene *scene, uint32_t layer);

/* v2_stream_rows.c: what a streamed plan loads. Each group has TRAM to itself: `extent` holds
 * the extents of group g from `first[g]` up to the next group's first, at the offsets they have
 * while it draws. gfx2_stream_rows makes the plan's loads of them and returns the transfers they
 * take: for each group the rows that another group wrote something else over, and after the
 * last group's the rows to load once, before the bands, which are those that are not resident
 * already. gfx2_stream_committed records what the plan's frame leaves resident. */
typedef struct {
    uint32_t groups;
    uint8_t first[GFX2_GROUPS + 1u];
    Gfx2Extent extent[GFX2_SCENE_TRANSFERS];
} Gfx2Layout;

uint32_t gfx2_stream_rows(Gfx2Plan *plan, const Gfx2Layout *layout);
void gfx2_stream_committed(void);

/* v2_stores.c: gfx_tile_upload and gfx_map_upload under the V2 driver, by the V1 address of
 * their first byte. A map entry that an upload cannot send as part of a whole word waits in
 * scene staging: gfx2_stores_head begins a scene part with the COPYs that place them,
 * gfx2_stores_placed forgets them once that part is committed, and gfx2_stores_staged counts
 * them. */
Cons32DeviceStatus gfx2_store_upload(uint32_t address, const uint8_t *bytes, uint32_t length);
void gfx2_stores_head(Gfx2Part *part);
void gfx2_stores_placed(void);
uint32_t gfx2_stores_staged(void);
void gfx2_stores_reset(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
