/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <cons32_gfx2.h>
#include <string.h>

/* The batch (spec/abi/libgfx-v3.md#the-v2-drivers-model, libgfx-v3-frames.md#building-the-owner-
 * part): the transfers recorded since the last flush, written straight into the disarmed owner
 * part, one list word and one descriptor each. A flush closes the part with JUMP 512 and commits
 * it. The part is rewritten only once the frame of the earlier flush has started, so one frame
 * is in flight at a time. */

#define NO_LIMIT 0xffffffffu
/* What every frame costs before its transfers: FRAME_BASE, L_FRAME, the gates, JUMPs and END. */
#define FRAME_FIXED (64u + 4096u + 8u)

typedef struct {
    uint32_t base, size, stride, word3;
} SurfaceKey;

typedef struct {
    bool open; /* the earlier flush has started and the owner part is this batch's */
    uint32_t id; /* counts the batches from 1, so that staging and bitmaps tell them apart */
    uint32_t count; /* transfers recorded */
    uint32_t capacity; /* transfer slots the batch may use */
    uint32_t cost; /* an upper bound of the frame's edges so far */
    uint32_t surfaces; /* slots 3 to 2 + surfaces are assigned */
    SurfaceKey keys[GFX2_OWNER_SURFACES];
} Batch;

static Batch batch;

void gfx2_batch_reset(void)
{
    memset(&batch, 0, sizeof(batch));
    gfx2_flight_reset();
}

/* The flushed batch's surfaces, for the frames in flight (v2_flight.c). */
static void flight_note(uint32_t stamp)
{
    uint32_t bases[GFX2_OWNER_SURFACES];

    for (uint32_t i = 0; i < batch.surfaces; i++) {
        bases[i] = batch.keys[i].base;
    }
    gfx2_flight_note(stamp, bases, batch.surfaces);
}

bool gfx2_batch_names(uint32_t base)
{
    for (uint32_t i = 0; batch.open && i < batch.surfaces; i++) {
        if (batch.keys[i].base == base) {
            return true;
        }
    }
    return false;
}

uint32_t gfx2_batch_id(void)
{
    return batch.open ? batch.id : 0;
}

uint32_t gfx2_batch_count(void)
{
    return batch.open ? batch.count : 0;
}

void gfx2_batch_close(void)
{
    batch.open = false;
    batch.count = 0;
}

/* The part of the raster a transfer can draw: its box, moved by its window's origin and kept
 * inside the window. False for a transfer to a bitmap. */
static bool raster_box(const Gfx2Transfer *t, GfxBox *box)
{
    int32_t x = gfx2_signed_half(t->dst_xy);
    int32_t y = gfx2_signed_half(t->dst_xy >> 16);
    GfxBox window = gfx_box(0, 0, gfx_state.width, gfx_state.height);

    if (t->destination != GFX2_SLOT_RASTER) {
        uint32_t index = t->destination - GFX2_SLOT_OWNER_SURFACES;
        const SurfaceKey *key = &batch.keys[index];
        if (index >= batch.surfaces ||
            key->word3 != GFX2_SURFACE_WORD3(GFX2_FORMAT_8BPP, GFX2_ROLE_RASTER_BACK)) {
            return false;
        }
        window = gfx_box((int32_t)(key->base % key->stride), (int32_t)(key->base / key->stride),
                         key->size & 0xffffu, key->size >> 16);
    }
    GfxBox drawn = gfx_box(window.left + x, window.top + y, t->size & 0xffffu, t->size >> 16);
    if (t->op == GFX2_OP_LINE) {
        int32_t end_x = window.left + gfx2_signed_half(t->end_xy);
        int32_t end_y = window.top + gfx2_signed_half(t->end_xy >> 16);
        drawn.left = drawn.left < end_x ? drawn.left : end_x;
        drawn.top = drawn.top < end_y ? drawn.top : end_y;
        drawn.right = (window.left + x > end_x ? window.left + x : end_x) + 1;
        drawn.bottom = (window.top + y > end_y ? window.top + y : end_y) + 1;
    }
    *box = gfx_intersect(&drawn, &window);
    return !gfx_empty(box);
}

/* The transfer slot of the batch's n-th command: the owner's own range first. */
static uint32_t transfer_slot(uint32_t n)
{
    return n < GFX2_OWNER_SLOTS ? GFX2_SLOT_OWNER_TRANSFERS + n
                                : GFX2_SLOT_SPRITES + (n - GFX2_OWNER_SLOTS);
}

static void append(const Gfx2Transfer *t, bool drawing)
{
    uint32_t words[CONS32_GFX2_SLOT_WORDS] = {t->source, t->destination, t->src_xy, t->dst_xy, 0,
                                              0, t->size, t->color, t->mode, t->end_xy};
    uint32_t slot = transfer_slot(batch.count);
    GfxBox box;

    gfx2_slot_write(slot, words);
    if (slot >= GFX2_SLOT_PROGRAMS && slot <= GFX2_SLOT_UNIFORMS) {
        gfx2_state.programs_stale = true;
    } else if (slot == GFX2_SLOT_SPRITES) {
        gfx2_state.sprites_stale = true;
    }
    CONS32_GFX2_LIST[GFX2_OWNER_FIRST + batch.count] = (t->op << 24) | slot;
    batch.count++;
    batch.cost += gfx2_charge(t);
    if (drawing && gfx_state.route == 0 && raster_box(t, &box)) {
        gfx2_sync_drawn(&box);
    }
}

void gfx2_append(const Gfx2Transfer *transfer)
{
    append(transfer, true);
}

/* Takes the owner part for a new batch once the earlier flush has started. A direct session's
 * part begins with the replace COPY that brings the back page level with the front (ruling F6).
 * A wait that ends in CONFLICT found the earlier commit discarded and nothing more will start it:
 * by a refusal already reported, after which the session draws on, or by a release, which
 * gfx2_route_current sees once the wait is over. */
static Cons32DeviceStatus batch_take(bool sleeps)
{
    GfxBox box;
    Cons32DeviceStatus status =
        gfx2_wait(gfx2_state.issued, CONS32_GFX_FRAME_STARTED, sleeps ? NO_LIMIT : 0);
    if (!gfx2_route_current()) {
        return CONS32_DEVICE_CONFLICT;
    }
    if (status == CONS32_DEVICE_PENDING) {
        return CONS32_DEVICE_BUSY;
    }
    if (status != CONS32_DEVICE_OK && status != CONS32_DEVICE_CONFLICT) {
        return status;
    }

    /* The earlier batch's surfaces are withdrawn, so that the sets to come lock only the VRAM
     * their own transfers name (spec/devices/mmio-v14-upload.md#vram-pages-and-reference-masks). */
    for (uint32_t i = 0; i < batch.surfaces; i++) {
        CONS32_GFX2_SLOT(GFX2_SLOT_OWNER_SURFACES + i)[3] = 0;
    }
    gfx2_scene_withdraw();
    batch.open = true;
    batch.id += batch.id == 0xffffffffu ? 2u : 1u;
    batch.count = 0;
    batch.surfaces = 0;
    batch.cost = FRAME_FIXED;
    batch.capacity = GFX2_OWNER_SLOTS + (SceneLessee() == 0 ? GFX2_SCENE_SLOTS : 0u);
    if (gfx2_sync_pending(&box)) {
        uint32_t xy = CONS32_PACK_XY(box.left, box.top);
        Gfx2Transfer copy = {GFX2_OP_COPY, GFX2_SLOT_RASTER_FRONT, GFX2_SLOT_RASTER, xy, xy,
                             CONS32_PACK_XY(box.right - box.left, box.bottom - box.top), 0, 0, 0};
        append(&copy, false);
    }
    return CONS32_DEVICE_OK;
}

/* A batch that is taken gets first the entries of a submitted queue that no batch has yet
 * (v2_queue.c), so what is drawn from now on follows them. They may fill it. It is then flushed,
 * and the next batch is waited for. */
static Cons32DeviceStatus batch_open(bool sleeps)
{
    Cons32DeviceStatus status = CONS32_DEVICE_OK;

    while (status == CONS32_DEVICE_OK && !batch.open) {
        status = batch_take(sleeps);
        if (status == CONS32_DEVICE_OK) {
            (void)gfx2_queue_feed();
        }
    }
    return status;
}

/* A buffered session's committed flip: what is recorded from now on draws the page that the flip
 * frees, so the session's front page, its damage lists and its count of presents move here, as
 * the V1 driver moves them when its flip retires. */
static void flipped(void)
{
    gfx_state.front ^= 1u;
    gfx_damage_advance();
    ++gfx_state.presents;
}

/* Closes the part and commits it, alone or with the scene part, whose flip is bit 1 of `flip`.
 * BUSY changes nothing and the batch stays. Any other result ends the batch: its frame is
 * committed, or the device refused the list and it is discarded. */
Cons32DeviceStatus gfx2_batch_commit(uint32_t part, uint32_t flip, bool step, uint32_t *stamp)
{
    bool raster = (flip & 1u) != 0;

    CONS32_GFX2_LIST[GFX2_OWNER_FIRST + batch.count] = GFX2_JUMP(GFX2_SCENE_GATE);
    Cons32DeviceStatus status = step ? gfx2_commit_start(part, flip, stamp)
                                     : gfx2_commit(part, flip, stamp);
    if (status == CONS32_DEVICE_BUSY) {
        return status;
    }
    gfx2_batch_close();
    if (status == CONS32_DEVICE_OK) {
        flight_note(*stamp);
        gfx2_sync_flushed(raster);
        if (raster && gfx_state.route != 0) {
            flipped();
        }
    }
    return status;
}

static Cons32DeviceStatus commit(uint32_t flip, bool step, uint32_t *stamp)
{
    return gfx2_batch_commit(GFX2_PART_OWNER, flip, step, stamp);
}

/* A buffered session commits when it has drawing or presents. A direct session commits only
 * drawing, and every such frame flips, so its drawing shows (ruling G3). */
static Cons32DeviceStatus flush(uint32_t flags, bool step, uint32_t *fence)
{
    bool sleeps = !step && __builtin_rdctx(7) != 0;
    /* What is left of a submitted queue goes into a batch first, so the flush commits it and
     * its fence is the queue's last frame (v2_queue.c). */
    Cons32DeviceStatus status = gfx2_queue_drain(sleeps);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    bool drawing = batch.open && batch.count != 0;
    bool flip = gfx_state.route == 0 ? drawing : (flags & CONS32_GFX_FLIP) != 0;
    uint32_t stamp = gfx2_state.issued;

    if (drawing || flip) {
        status = batch_open(sleeps);
        if (status == CONS32_DEVICE_OK) {
            status = commit(flip ? 1u : 0u, step, &stamp);
        }
        if (status != CONS32_DEVICE_OK) {
            return status;
        }
    }
    if (fence) {
        *fence = stamp;
    }
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus gfx2_flush(uint32_t flags, uint32_t *fence)
{
    return flush(flags, false, fence);
}

Cons32DeviceStatus gfx2_flush_step(uint32_t flags, uint32_t *fence)
{
    return flush(flags, true, fence);
}

/* A full batch becomes a frame without a flip, which draws the back page and leaves the display
 * as it is (ruling F8). A session that has lost the display commits nothing. */
Cons32DeviceStatus gfx2_flush_full(bool sleeps)
{
    uint32_t stamp;

    if (!gfx2_route_current()) {
        return CONS32_DEVICE_CONFLICT;
    }
    return commit(0, !(sleeps && __builtin_rdctx(7) != 0), &stamp);
}

static bool fits(uint32_t transfers, uint32_t cost)
{
    return batch.count + transfers <= batch.capacity && batch.cost + cost <= GFX2_PART_COST;
}

/* A reservation that an empty batch cannot hold is busy for good: the caller records less at a
 * time. */
Cons32DeviceStatus gfx2_reserve(uint32_t transfers, uint32_t cost, bool sleeps)
{
    sleeps = sleeps && __builtin_rdctx(7) != 0;
    if (!gfx2_route_current()) {
        return CONS32_DEVICE_CONFLICT;
    }
    Cons32DeviceStatus status = batch_open(sleeps);

    if (status == CONS32_DEVICE_OK && !fits(transfers, cost)) {
        status = gfx2_flush_full(sleeps);
        if (status == CONS32_DEVICE_OK) {
            status = batch_open(sleeps);
        }
        if (status == CONS32_DEVICE_OK && !fits(transfers, cost)) {
            status = CONS32_DEVICE_BUSY;
        }
    }
    return status;
}

/* A surface the batch already names keeps its slot. The slot is written at once: the part is
 * disarmed, and gfx2_slot_write keeps it complete or invalid for any other session's commit. */
uint32_t gfx2_surface(const GfxSurface *surface, uint32_t format)
{
    uint32_t role = surface->raster ? GFX2_ROLE_RASTER_BACK : 0u;
    SurfaceKey key = {surface->base, surface->width | surface->height << 16, surface->stride,
                      GFX2_SURFACE_WORD3(format, role)};
    uint32_t words[CONS32_GFX2_SLOT_WORDS] = {key.base, key.size, key.stride, key.word3};

    /* The whole page is the raster surface itself. */
    if (surface->raster && surface->base == 0 && surface->width == gfx_state.width &&
        surface->height == gfx_state.height) {
        return GFX2_SLOT_RASTER;
    }
    if (!batch.open) {
        return 0;
    }
    for (uint32_t i = 0; i < batch.surfaces; i++) {
        if (memcmp(&batch.keys[i], &key, sizeof(key)) == 0) {
            return GFX2_SLOT_OWNER_SURFACES + i;
        }
    }
    if (batch.surfaces == GFX2_OWNER_SURFACES) {
        return 0;
    }
    gfx2_slot_write(GFX2_SLOT_OWNER_SURFACES + batch.surfaces, words);
    batch.keys[batch.surfaces] = key;
    return GFX2_SLOT_OWNER_SURFACES + batch.surfaces++;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
