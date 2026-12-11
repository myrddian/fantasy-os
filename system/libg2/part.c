/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <string.h>

/* The owner part of one device frame (spec/abi/libg2-v1.md#guarded-spans), laid out as the frame
 * builder's batch is (libgfx-v3-frames.md#the-working-set): transfer slots 192 to 254 first,
 * then 32 to 191, which an owner with no scene lessee may use; list words from 1, closed with
 * JUMP 512. Each slot and each run of at most 16 list words is one guarded span. */

#define RUN_WORDS 16u

typedef struct {
    Cons32DeviceStatus status; /* OK until a span fails or the scene is leased */
    uint32_t count; /* transfers appended */
    uint32_t cost; /* an upper bound of the frame's edges */
    uint32_t words; /* bank words written */
    uint32_t surfaces; /* slots 3 to 2 + surfaces are the part's */
    uint32_t run_first; /* the list index of run[0] */
    uint32_t run_count;
    uint32_t run[RUN_WORDS];
    G2SurfaceKey keys[GFX2_OWNER_SURFACES];
} Part;

static Part part;
/* Surface slots from 3 that may still name a surface: written since they were last withdrawn. */
static uint32_t surfaces_live;

/* Opens a guarded span for the part's next writes. The caller writes only while part.status is
 * OK and ends the span with g2_guard_end. */
static uint32_t span_open(void)
{
    Cons32DeviceStatus status;
    uint32_t enabled = g2_guard_begin(&status);

    part.status = status;
    return enabled;
}

static void slot_write(uint32_t slot, const uint32_t *words)
{
    if (part.status != CONS32_DEVICE_OK) {
        return;
    }
    uint32_t enabled = span_open();
    if (part.status == CONS32_DEVICE_OK) {
        gfx2_slot_write(slot, words);
        part.words += CONS32_GFX2_SLOT_WORDS;
    }
    g2_guard_end(enabled);
}

static void run_flush(void)
{
    if (part.status == CONS32_DEVICE_OK && part.run_count != 0) {
        uint32_t enabled = span_open();
        if (part.status == CONS32_DEVICE_OK) {
            for (uint32_t i = 0; i < part.run_count; i++) {
                CONS32_GFX2_LIST[part.run_first + i] = part.run[i];
            }
            part.words += part.run_count;
        }
        g2_guard_end(enabled);
    }
    part.run_first += part.run_count;
    part.run_count = 0;
}

static void run_add(uint32_t word)
{
    if (part.run_count == RUN_WORDS) {
        run_flush();
    }
    part.run[part.run_count++] = word;
}

/* The surface slots an earlier part wrote and this one does not use (as batch_take in
 * system/libgfx/v2_batch.c withdraws the earlier batch's surfaces). */
static void surfaces_withdraw(void)
{
    if (part.status != CONS32_DEVICE_OK || surfaces_live <= part.surfaces) {
        return;
    }
    uint32_t enabled = span_open();
    if (part.status == CONS32_DEVICE_OK) {
        for (uint32_t i = part.surfaces; i < surfaces_live; i++) {
            CONS32_GFX2_SLOT(GFX2_SLOT_OWNER_SURFACES + i)[3] = 0;
        }
        part.words += surfaces_live - part.surfaces;
        surfaces_live = part.surfaces;
    }
    g2_guard_end(enabled);
}

/* BUSY in raw mode, whose list bank is the program's, or while the scene is leased: the library
 * has no scene lessee (design ruling V14), and only the session's own task can lease it. */
static bool part_refused(void)
{
    return g2_state.raw || SceneLessee() != 0;
}

/* A refused part writes nothing. */
void g2_part_open(void)
{
    memset(&part, 0, sizeof(part));
    part.status = part_refused() ? CONS32_DEVICE_BUSY : CONS32_DEVICE_OK;
    part.cost = G2_FRAME_FIXED;
    part.run_first = GFX2_OWNER_FIRST;
}

/* As fits in system/libgfx/v2_batch.c, with the surface slots counted too. */
bool g2_part_fits(uint32_t transfers, uint32_t surfaces, uint32_t cost)
{
    return part.count + transfers <= G2_PASS_TRANSFERS &&
           part.surfaces + surfaces <= GFX2_OWNER_SURFACES && part.cost + cost <= GFX2_PART_COST;
}

/* The transfer slot of the part's n-th command: the owner's own range first (transfer_slot in
 * system/libgfx/v2_batch.c). */
static uint32_t transfer_slot(uint32_t n)
{
    return n < GFX2_OWNER_SLOTS ? GFX2_SLOT_OWNER_TRANSFERS + n
                                : GFX2_SLOT_SPRITES + (n - GFX2_OWNER_SLOTS);
}

/* As append in system/libgfx/v2_batch.c, with the list word in a run. */
void g2_part_add(const Gfx2Transfer *t)
{
    g2_part_append(t, gfx2_charge(t));
}

/* g2_part_add with the transfer's charge already known. */
void g2_part_append(const Gfx2Transfer *t, uint32_t charge)
{
    if (part.count == G2_PASS_TRANSFERS) {
        part.status = part.status == CONS32_DEVICE_OK ? CONS32_DEVICE_INVALID : part.status;
        return;
    }
    uint32_t words[CONS32_GFX2_SLOT_WORDS] = {t->source, t->destination, t->src_xy, t->dst_xy, 0,
                                              0, t->size, t->color, t->mode, t->end_xy};
    uint32_t slot = transfer_slot(part.count);

    slot_write(slot, words);
    run_add((t->op << 24) | slot);
    part.count++;
    part.cost += charge;
}

/* A surface the part already names keeps its slot (gfx2_surface in system/libgfx/v2_batch.c). */
uint32_t g2_part_surface(uint32_t base, uint32_t width, uint32_t height, uint32_t stride,
                         uint32_t word3)
{
    G2SurfaceKey key = {base, width | height << 16, stride, word3};
    uint32_t words[CONS32_GFX2_SLOT_WORDS] = {key.base, key.size, key.stride, key.word3};

    for (uint32_t i = 0; i < part.surfaces; i++) {
        if (memcmp(&part.keys[i], &key, sizeof(key)) == 0) {
            return GFX2_SLOT_OWNER_SURFACES + i;
        }
    }
    if (part.surfaces == GFX2_OWNER_SURFACES || part.status != CONS32_DEVICE_OK) {
        return 0;
    }
    uint32_t slot = GFX2_SLOT_OWNER_SURFACES + part.surfaces;
    slot_write(slot, words);
    if (part.status != CONS32_DEVICE_OK) {
        return 0;
    }
    part.keys[part.surfaces++] = key;
    if (surfaces_live < part.surfaces) {
        surfaces_live = part.surfaces;
    }
    return slot;
}

/* The part's surfaces, for the frames in flight (v2_flight.c; flight_note in v2_batch.c), and
 * its counts for g2_frame_status. A g2_submit clears the counts at its start, so its parts add
 * up; a part committed outside a submit is a submit of its own. */
static void committed(uint32_t stamp)
{
    uint32_t bases[GFX2_OWNER_SURFACES];

    for (uint32_t i = 0; i < part.surfaces; i++) {
        bases[i] = part.keys[i].base;
    }
    gfx2_flight_note(stamp, bases, part.surfaces);
    if (!g2_state.submitting) {
        memset(&g2_state.submit, 0, sizeof(g2_state.submit));
    }
    g2_state.submit.passes++;
    g2_state.submit.transfers += part.count;
    g2_state.submit.cost += part.cost;
    g2_state.submit.bank_words += part.words;
}

/* As gfx2_batch_commit in system/libgfx/v2_batch.c, in guarded spans. */
Cons32DeviceStatus g2_part_commit(uint32_t flip, uint32_t *fence)
{
    if (part.status == CONS32_DEVICE_OK && part_refused()) {
        part.status = CONS32_DEVICE_BUSY;
    }
    run_add(GFX2_JUMP(GFX2_SCENE_GATE));
    run_flush();
    surfaces_withdraw();
    if (part.status != CONS32_DEVICE_OK) {
        return part.status;
    }
    Cons32DeviceStatus status = g2_commit(GFX2_PART_OWNER, flip, fence);
    if (status == CONS32_DEVICE_OK) {
        committed(*fence);
    }
    return status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
