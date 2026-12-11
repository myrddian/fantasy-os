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

#define SURFACE_SLOTS 13u /* owner surface slots 3 to 15 */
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
    SurfaceKey keys[SURFACE_SLOTS];
} Batch;

/* The surfaces of a flushed batch, which its frame names until it is published. One frame runs
 * at a time and one more commit can wait behind it, so two batches can be in flight. */
typedef struct {
    uint32_t stamp, count;
    uint32_t bases[SURFACE_SLOTS];
} Flight;

static Batch batch;
static Flight flights[2];

void gfx2_batch_reset(void)
{
    memset(&batch, 0, sizeof(batch));
    memset(flights, 0, sizeof(flights));
}

static void flight_note(uint32_t stamp)
{
    flights[0] = flights[1];
    flights[1].stamp = stamp;
    flights[1].count = batch.surfaces;
    for (uint32_t i = 0; i < batch.surfaces; i++) {
        flights[1].bases[i] = batch.keys[i].base;
    }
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

bool gfx2_flight_names(uint32_t base, uint32_t *stamp)
{
    bool named = false;

    for (uint32_t flight = 0; flight < 2u; flight++) {
        const Flight *f = &flights[flight];
        for (uint32_t i = 0; i < f->count && !gfx2_published(f->stamp); i++) {
            if (f->bases[i] == base) {
                *stamp = f->stamp;
                named = true;
            }
        }
    }
    return named;
}

uint32_t gfx2_batch_id(void)
{
    return batch.open ? batch.id : 0;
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

/* Closes the part and commits it. BUSY changes nothing and the batch stays. Any other result
 * ends the batch: its frame is committed, or the device refused the list and it is discarded. */
static Cons32DeviceStatus commit(uint32_t flip, bool step, uint32_t *stamp)
{
    CONS32_GFX2_LIST[GFX2_OWNER_FIRST + batch.count] = GFX2_JUMP(GFX2_SCENE_GATE);
    Cons32DeviceStatus status = step ? gfx2_commit_start(GFX2_PART_OWNER, flip, stamp)
                                     : gfx2_commit(GFX2_PART_OWNER, flip, stamp);
    if (status == CONS32_DEVICE_BUSY) {
        return status;
    }
    batch.open = false;
    batch.count = 0;
    if (status == CONS32_DEVICE_OK) {
        flight_note(*stamp);
        gfx2_sync_flushed(flip != 0);
        if (flip != 0 && gfx_state.route != 0) {
            flipped();
        }
    }
    return status;
}

/* A buffered session commits when it has drawing or presents. A direct session commits only
 * drawing, and every such frame flips, so its drawing shows (ruling G3). */
static Cons32DeviceStatus flush(uint32_t flags, bool step, uint32_t *fence)
{
    bool sleeps = !step && __builtin_rdctx(7) != 0;
    bool drawing = batch.open && batch.count != 0;
    bool flip = gfx_state.route == 0 ? drawing : (flags & CONS32_GFX_FLIP) != 0;
    uint32_t stamp = gfx2_state.issued;

    if (drawing || flip) {
        Cons32DeviceStatus status = batch_open(sleeps);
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

Cons32DeviceStatus gfx2_record(const Gfx2Transfer *transfer)
{
    Cons32DeviceStatus status = gfx2_reserve(1, gfx2_charge(transfer), true);

    if (status == CONS32_DEVICE_OK) {
        append(transfer, true);
    }
    return status;
}

/* The slot of an operand: the one the transfer already carries when it has no surface of its
 * own. */
static uint32_t operand_slot(const GfxSurface *surface, uint32_t format, uint32_t given)
{
    return surface == NULL ? given : gfx2_surface(surface, format);
}

/* A batch with no surface slot left for the operands is flushed, and the new one has them. */
Cons32DeviceStatus gfx2_record_on(Gfx2Transfer *t, const GfxSurface *source,
                                  const GfxSurface *destination, bool sleeps)
{
    uint32_t format = t->op == GFX2_OP_EXPAND ? GFX2_FORMAT_1BPP : GFX2_FORMAT_8BPP;
    Cons32DeviceStatus status = gfx2_reserve(1, gfx2_charge(t), sleeps);

    for (uint32_t attempt = 0; status == CONS32_DEVICE_OK; attempt++) {
        uint32_t from = operand_slot(source, format, t->source);
        uint32_t to = operand_slot(destination, GFX2_FORMAT_8BPP, t->destination);
        if ((source == NULL || from != 0) && to != 0) {
            t->source = from;
            t->destination = to;
            append(t, true);
            return CONS32_DEVICE_OK;
        }
        if (attempt != 0) {
            return CONS32_DEVICE_IO;
        }
        status = gfx2_flush_full(sleeps);
        if (status == CONS32_DEVICE_OK) {
            status = gfx2_reserve(1, gfx2_charge(t), sleeps);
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
    if (batch.surfaces == SURFACE_SLOTS) {
        return 0;
    }
    gfx2_slot_write(GFX2_SLOT_OWNER_SURFACES + batch.surfaces, words);
    batch.keys[batch.surfaces] = key;
    return GFX2_SLOT_OWNER_SURFACES + batch.surfaces++;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
