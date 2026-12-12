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
 * JUMP 512. The part is built in RAM and written at its commit through the shadow (shadow.c). */

G2Part g2_part;

/* BUSY in raw mode, whose list bank is the program's, or while the scene is leased: the library
 * has no scene lessee (design ruling V14), and only the session's own task can lease it. A
 * lessee owns slots 32 to 191, so a lease seen voids the shadow. */
static bool part_refused(void)
{
    if (SceneLessee() != 0) {
        g2_shadow_invalidate();
        return true;
    }
    return g2_state.raw;
}

/* A refused part writes nothing. */
void g2_part_open(void)
{
    g2_pass_reset(&g2_part.head);
    g2_part.generation = g2_shadow_generation();
    g2_part.status = part_refused() ? CONS32_DEVICE_BUSY : CONS32_DEVICE_OK;
}

/* As fits in system/libgfx/v2_batch.c, with the surface slots counted too. */
bool g2_part_fits(uint32_t transfers, uint32_t surfaces, uint32_t cost)
{
    const G2PassHead *head = &g2_part.head;

    return head->count + transfers <= G2_PASS_TRANSFERS &&
           head->surfaces + surfaces <= GFX2_OWNER_SURFACES &&
           head->cost + cost <= GFX2_PART_COST;
}

/* The transfer slot of the part's n-th transfer: the owner's own range first (transfer_slot in
 * system/libgfx/v2_batch.c). */
uint32_t g2_part_slot(uint32_t n)
{
    return n < GFX2_OWNER_SLOTS ? GFX2_SLOT_OWNER_TRANSFERS + n
                                : GFX2_SLOT_SPRITES + (n - GFX2_OWNER_SLOTS);
}

/* A slot the shadow already holds is compared, not stored: an unchanged command costs no
 * stores and no second pass over its words. */
void g2_part_put(G2Part *part, uint32_t n, const Gfx2Transfer *t)
{
    part->list[n] = (t->op << 24) | g2_part_slot(n);
    part->same[n] = g2_shadow_holds(n, t) ? 1u : 0u;
    if (part->same[n] != 0) {
        return;
    }
    uint32_t *words = part->slot[n];
    words[0] = t->source;
    words[1] = t->destination;
    words[2] = t->src_xy;
    words[3] = t->dst_xy;
    words[4] = 0;
    words[5] = 0;
    words[6] = t->size;
    words[7] = t->color;
    words[8] = t->mode;
    words[9] = t->end_xy;
}

void g2_part_add(const Gfx2Transfer *t)
{
    g2_part_append(t, gfx2_charge(t));
}

void g2_part_append(const Gfx2Transfer *t, uint32_t charge)
{
    G2PassHead *head = &g2_part.head;

    if (head->count == G2_PASS_TRANSFERS) {
        if (g2_part.status == CONS32_DEVICE_OK) {
            g2_part.status = CONS32_DEVICE_INVALID;
        }
        return;
    }
    g2_part_put(&g2_part, head->count, t);
    g2_part.node[head->count] = (uint16_t)head->count;
    head->count++;
    head->cost += charge;
}

/* A surface the part already names keeps its slot (gfx2_surface in system/libgfx/v2_batch.c). */
uint32_t g2_part_surface(uint32_t base, uint32_t width, uint32_t height, uint32_t stride,
                         uint32_t word3)
{
    G2PassHead *head = &g2_part.head;
    G2SurfaceKey key = {base, width | height << 16, stride, word3};

    for (uint32_t i = 0; i < head->surfaces; i++) {
        if (memcmp(&head->keys[i], &key, sizeof(key)) == 0) {
            return GFX2_SLOT_OWNER_SURFACES + i;
        }
    }
    if (head->surfaces == GFX2_OWNER_SURFACES) {
        return 0;
    }
    head->keys[head->surfaces] = key;
    return GFX2_SLOT_OWNER_SURFACES + head->surfaces++;
}

/* The part's surfaces, for the frames in flight (v2_flight.c; flight_note in v2_batch.c), and
 * its counts for g2_frame_status. A g2_submit clears the counts at its start, so its parts add
 * up; a part committed outside a submit is a submit of its own. */
static void committed(uint32_t stamp, uint32_t words)
{
    const G2PassHead *head = &g2_part.head;
    uint32_t bases[GFX2_OWNER_SURFACES];

    for (uint32_t i = 0; i < head->surfaces; i++) {
        bases[i] = head->keys[i].base;
    }
    gfx2_flight_note(stamp, bases, head->surfaces);
    if (!g2_state.submitting) {
        memset(&g2_state.submit, 0, sizeof(g2_state.submit));
    }
    g2_state.submit.passes++;
    g2_state.submit.transfers += head->count;
    g2_state.submit.cost += head->cost;
    g2_state.submit.bank_words += words;
}

/* COMMIT_RESULT of a refused part as Cons32G2Frame's refusal: a list word of a transfer names
 * the command it came from, anything else (a descriptor, JUMP 512) no command. */
static uint32_t refusal(void)
{
    uint32_t enabled = gfx_irq_save(); /* the result and the sequence of one commit */
    uint32_t result = *CONS32_GFX2_COMMIT_RESULT;
    bool same = *CONS32_GFX2_COMMIT_SEQ == gfx2_state.commit_seq;
    gfx_irq_restore(enabled);
    uint32_t word = (result >> 16) & 0x3FFu;
    uint32_t node = 0xFFFFu;

    if (!same) {
        return node << 16; /* a later commit's result: the code is not known */
    }
    if (word >= GFX2_OWNER_FIRST && word < GFX2_OWNER_FIRST + g2_part.head.count) {
        node = g2_part.node[word - GFX2_OWNER_FIRST];
    }
    return (result & 0xFFu) | node << 16;
}

/* As gfx2_batch_commit in system/libgfx/v2_batch.c, in guarded spans. A part that fails once it
 * has written a bank word leaves the shadow invalid (design ruling V13). */
Cons32DeviceStatus g2_part_commit(uint32_t flip, uint32_t *fence)
{
    Cons32DeviceStatus status = g2_part.status;
    uint32_t words = 0;

    if (status == CONS32_DEVICE_OK && part_refused()) {
        status = CONS32_DEVICE_BUSY;
    }
    if (status == CONS32_DEVICE_OK) {
        status = g2_shadow_write(&g2_part, &words);
    }
    if (status == CONS32_DEVICE_OK) {
        status = g2_commit(GFX2_PART_OWNER, flip, fence);
    }
    if (status == CONS32_DEVICE_IO) {
        status = CONS32_DEVICE_REFUSED; /* the device refused the program's commands */
    }
    if (status == CONS32_DEVICE_OK) {
        committed(*fence, words);
    } else if (words != 0) {
        g2_shadow_invalidate();
    }
    if (status == CONS32_DEVICE_REFUSED) {
        g2_state.submit.refusal = refusal();
    }
    return status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
