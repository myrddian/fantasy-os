/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32_block.h>
#include <cons32_copper_blitter.h>
#include <cons32_gfx.h>
#include <kernel.h>
#include <stddef.h>
#include <stdint.h>

#include "cons32.h"

/* SCENEPANE, for tests/integration/kernel/scene_lease.sh: a game in a pane through the scene
 * lease (spec/abi/kernel-v6.md#the-scene-lease, spec/abi/libgfx-v2.md#scene-sessions), run from
 * SHELL. Without arguments it is the owner: it opens raster 1, paints a key-coloured area larger
 * than the pane, places the scene in the pane with the origin, the clip and the key, and leases
 * the scene engine to a second SCENEPANE, "game", which draws a backdrop and a sprite, submits,
 * checks what its session refuses, finds a SUBMIT that meets the Blitter refused as busy, and
 * traps. The lease comes back, and a third, "again", leases it once more and returns it. The
 * owner then waits for a key, so the test can read the composed frame, which still shows the
 * game's scene inside the pane only. Each step prints one line.
 * With the argument pane it is a game for the GUI's scene pane (tests/integration/gui/pixels.sh):
 * it waits for the GUI's lease, draws the same scene and runs until it is ended. */

#define PANE_X 200
#define PANE_Y 100
#define PANE_W 160u
#define PANE_H 120u
#define OUTSIDE 40u  /* the raster colour around the key area */
#define KEY 41u      /* the key colour, painted over more than the pane */
#define BACKDROP 5u  /* scene palette entries */
#define SPRITE 1u
#define LOWER 6u      /* the backdrop the scene Copper selects from scene line COPPER_LINE */
#define COPPER_LINE 100u
#define SPRITE_TILE 1u
#define SPRITE_AT 16

static const char *const self = "/BIN/TST/SCENEPANE";

/* Waits up to 2 s for the owner's SceneLease. */
static int32_t leased(void)
{
    for (int32_t polls = 0; polls < 200; polls++) {
        if (SceneLessee() == TaskId()) {
            return 1;
        }
        TaskSleep(10);
    }
    return 0;
}

/* A solid 8 x 8 tile of nibble 1, moved into tile RAM with MOVER, which reaches it through the
 * CPU. Returns whether the copy finished and tile RAM holds it. */
static int32_t mover_tile(void)
{
    static uint8_t tile[32];
    volatile uint8_t *at = CONS32_TILE_RAM + 32u * SPRITE_TILE;
    Cons32Rect r;
    int32_t left;

    for (uint32_t i = 0; i < 32u; i++) {
        tile[i] = 0x11u;
    }
    cons32_rect_set(&r, (void *)at, tile, 32u, 32u, 32u, 1u);
    left = cons32_copy_rect(&r);
    return left == 0 && at[0] == 0x11u && at[31] == 0x11u;
}

static Cons32DeviceStatus sprite(void)
{
    Cons32GfxSprite s = {0};

    s.x = SPRITE_AT;
    s.y = SPRITE_AT;
    s.tile = SPRITE_TILE;
    s.width = 1;
    s.height = 1;
    s.flags = CONS32_GFX_SPRITE_ENABLE;
    return gfx_scene_sprite(0, &s);
}

/* Submits the scene and waits for it to publish. SUBMIT is refused while the Blitter runs, which
 * the graphics owner may start at any time, so a lessee tries again for up to 2 s. */
static int32_t publish(void)
{
    uint32_t fence = 0;
    Cons32DeviceStatus status = gfx_scene_submit(&fence);

    for (int32_t polls = 0; polls < 200 && status == CONS32_DEVICE_BUSY; polls++) {
        TaskSleep(10);
        status = gfx_scene_submit(&fence);
    }
    return status == CONS32_DEVICE_OK && gfx_scene_wait(fence) == CONS32_DEVICE_OK;
}

/* The scene: twice the pane's size, so only the clip keeps it inside the pane. */
static int32_t draw_scene(void)
{
    Cons32GfxBackground off = {0};
    int32_t ok;

    ok = gfx_scene_size(2u * PANE_W, 2u * PANE_H, BACKDROP) == CONS32_DEVICE_OK &&
         gfx_scene_palette_set(BACKDROP, 0x00FF00u) == CONS32_DEVICE_OK &&
         gfx_scene_palette_set(SPRITE, 0xFF0000u) == CONS32_DEVICE_OK &&
         gfx_scene_background(0, &off) == CONS32_DEVICE_OK &&
         gfx_scene_background(1, &off) == CONS32_DEVICE_OK &&
         gfx_sprites_disable(1, 127) == CONS32_DEVICE_OK && sprite() == CONS32_DEVICE_OK;
    return ok && publish();
}

/* Waits up to 3 s for RASTER to read raster. */
static int32_t raster_reads(uint32_t raster)
{
    for (int32_t polls = 0; polls < 300; polls++) {
        if (*CONS32_VIDEO_RASTER == raster) {
            return 1;
        }
        TaskSleep(10);
    }
    return 0;
}

/* The scene Copper, the lessee's: from COPPER_LINE down the backdrop is LOWER. The owner closes
 * and reopens its session meanwhile, whose GRAPHICS_RELEASE clears both Copper selects; the
 * scene select must still be the lessee's afterwards (fix round 1), and a second SUBMIT shows
 * the lower backdrop. Returns whether the select was kept and the scene published. */
static int32_t copper_kept(void)
{
    uint32_t select;

    if (gfx_scene_palette_set(LOWER, 0x0000FFu) != CONS32_DEVICE_OK ||
        gfx_copper_begin(CONS32_GFX_COPPER_SCENE) != CONS32_DEVICE_OK ||
        gfx_copper_move(COPPER_LINE, CONS32_COPPER_BACKDROP, LOWER) != CONS32_DEVICE_OK ||
        gfx_copper_commit(NULL) != CONS32_DEVICE_OK) {
        return 0;
    }
    select = *CONS32_SCENE_COPPER;
    if (select == 0 || !raster_reads(0) || !raster_reads(1)) {
        return 0;
    }
    TaskSleep(50); /* the owner's open and composition */
    return *CONS32_SCENE_COPPER == select && publish();
}

/* SUBMIT meets the Blitter, which may run an owner's fill at any time: a fill of 256 KiB of
 * graphics scratch, which nothing here uses, started through the registers, runs while the lessee
 * submits. The hardware refuses that SUBMIT, so LIBGFX must report CONS32_DEVICE_BUSY and give no
 * fence, and a SUBMIT after the fill is accepted. Returns whether both held. */
static int32_t submit_meets_blitter(void)
{
    uint32_t fence = 0;
    Cons32DeviceStatus refused;

    *CONS32_BLIT_DST = (uint32_t)CONS32_BLIT_SCRATCH;
    *CONS32_BLIT_DST_XY = 0;
    *CONS32_BLIT_DST_STRIDE = 1024u;
    *CONS32_BLIT_SIZE = CONS32_PACK_XY(1024, 256);
    *CONS32_BLIT_COLOR = 0;
    *CONS32_BLIT_MODE = 0;
    *CONS32_BLIT_START = CONS32_BLIT_FILL;
    refused = gfx_scene_submit(&fence);
    if (refused != CONS32_DEVICE_BUSY || fence != 0 ||
        (*CONS32_BLIT_STATUS & CONS32_BLIT_BUSY) == 0) {
        return 0;
    }
    while ((*CONS32_BLIT_STATUS & CONS32_BLIT_BUSY) != 0) {
        TaskYield();
    }
    return gfx_scene_submit(&fence) == CONS32_DEVICE_OK && gfx_scene_wait(fence) == CONS32_DEVICE_OK;
}

/* The lessee: the owner's calls are not its own, the Blitter stays with the owner, and the
 * scene is its. It ends by trapping, Review Focus 7. */
static int32_t game(void)
{
    Cons32GfxBlit blit = {CONS32_GFX_RASTER, CONS32_GFX_RASTER, 0, 0, 8, 8, 4, 4, 0};
    Cons32GfxComposition place = {1, 0, 0, {0, 0, 16, 16}, 0};
    int32_t not_owner, opened, blitted, placed, met, moved, drawn, kept;

    if (!leased()) {
        cons32_print("SCENEPANE game no lease\n");
        return 2;
    }
    not_owner = SceneLease(TaskId());
    opened = gfx_open(CONS32_GFX_DEFAULT, 0);
    blitted = gfx_blit(&blit);
    placed = gfx_scene_compose(&place);
    met = submit_meets_blitter();
    moved = mover_tile();
    drawn = draw_scene();
    kept = copper_kept();
    cons32_print("SCENEPANE game lease %d open %d blit %d compose %d mover %d scene %d copper %d\n",
                 not_owner, opened, blitted == CONS32_GFX_REFUSED,
                 placed == CONS32_GFX_REFUSED, moved, drawn, kept);
    cons32_print("SCENEPANE game busy blitter %d\n", met);
    return *(volatile int32_t *)0x01000000;
}

/* The second lessee: opens a session on the returned scene and gives the lease back, after
 * which its session's scene calls find the lease gone. */
static int32_t again(void)
{
    int32_t opened, returned, lost;

    if (!leased()) {
        return 2;
    }
    opened = gfx_open(CONS32_GFX_DEFAULT, 0);
    returned = SceneReturn();
    lost = gfx_scene_size(16, 16, 0) == CONS32_DEVICE_CONFLICT;
    cons32_print("SCENEPANE again open %d return %d lessee %d lost %d\n", opened, returned,
                 SceneLessee(), lost);
    gfx_close();
    return 0;
}

/* Raster 1: the outside colour, the key over more than the pane, the scene placed in the pane. */
static int32_t place_pane(void)
{
    Cons32GfxComposition place = {1, PANE_X, PANE_Y, {PANE_X, PANE_Y, PANE_W, PANE_H}, KEY};

    return gfx_open(CONS32_GFX_DIRECT_1024, 0) == CONS32_DEVICE_OK &&
           gfx_palette_set(OUTSIDE, 0x102030u) == CONS32_DEVICE_OK &&
           gfx_palette_set(KEY, 0x405060u) == CONS32_DEVICE_OK &&
           gfx_fill(0, 0, 1024, 768, OUTSIDE) == CONS32_DEVICE_OK &&
           gfx_fill(PANE_X, PANE_Y, 2u * PANE_W, 2u * PANE_H, KEY) == CONS32_DEVICE_OK &&
           gfx_scene_compose(&place) == CONS32_DEVICE_OK;
}

/* Once the game has selected its scene Copper, the owner closes its own session and opens it
 * again, as a GUI may, with the lease held throughout. */
static void reopen(void)
{
    for (int32_t polls = 0; polls < 300 && *CONS32_SCENE_COPPER == 0; polls++) {
        TaskSleep(10);
    }
    gfx_close();
    place_pane();
}

/* Runs SCENEPANE mode, leases it the scene and waits for its end, reopening the owner's session
 * meanwhile for the game. While it is leased the owner's own scene calls are refused: refused is
 * whether they were. */
static int32_t lease_to(const char *mode, int32_t *lease, int32_t *refused)
{
    int32_t child = TaskRunWith(self, mode, TASK_INTERACTIVE, 0);

    *lease = SceneLease(child);
    *refused = gfx_scene_size(16, 16, 0) == CONS32_GFX_REFUSED;
    if (mode[0] == 'g') {
        reopen();
    }
    return TaskWait(child);
}

static int32_t owner(void)
{
    uint32_t rgb = 0;
    int32_t placed, lease, refused, code, again_lease, again_code, mine;

    placed = place_pane();
    cons32_print("SCENEPANE owner %d\n", placed);
    code = lease_to("game", &lease, &refused);
    cons32_print("SCENEPANE trapped %d lease %d refused %d lessee %d\n", code, lease, refused,
                 SceneLessee());
    again_code = lease_to("again", &again_lease, &refused);
    cons32_print("SCENEPANE again %d lease %d\n", again_code, again_lease);
    mine = gfx_scene_palette_get(BACKDROP, &rgb) == CONS32_DEVICE_OK && rgb == 0x00FF00u;
    cons32_print("SCENEPANE scene back %d\n", mine);
    cons32_print("SCENEPANE waiting\n");
    GetChar();
    gfx_close();
    return 0;
}

/* A game in a GUI scene pane: the GUI leases it the scene and places the scene in the pane. It
 * draws the scene once and then waits frame after frame until the GUI's close ends it. */
static int32_t pane(void)
{
    int32_t opened;
    int32_t moved;
    int32_t drawn;

    if (!leased()) {
        cons32_print("SCENEPANE pane no lease\n");
        return 2;
    }
    opened = gfx_open(CONS32_GFX_DEFAULT, 0);
    moved = mover_tile();
    drawn = draw_scene();
    cons32_print("SCENEPANE pane open %d mover %d scene %d\n", opened, moved, drawn);
    for (;;) {
        gfx_wait_frame(NULL);
    }
}

int main(int argc, char **argv)
{
    if (argc > 1 && argv[1][0] == 'p') {
        return pane();
    }
    if (argc > 1 && argv[1][0] == 'g') {
        return game();
    }
    if (argc > 1 && argv[1][0] == 'a') {
        return again();
    }
    return owner();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
