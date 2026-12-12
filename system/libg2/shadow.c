/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* The RAM shadow of the owner part (spec/abi/libg2-v1.md#incremental-writes, design ruling V13):
 * what the library last wrote to the transfer slots, the surface slots and the list words it
 * uses. Every submit emits every command, and only the words that differ from the shadow are
 * written. What the shadow knows is a prefix of each range: a slot or list word past it is
 * written whole and becomes known. Forgetting the prefixes is the generation the design names:
 * the next part then writes every word. A COMMIT leaves the working copy as it was, so the
 * shadow stays true from one commit to the next. */

typedef struct {
    Cons32DeviceStatus status; /* OK until a span fails */
    uint32_t words; /* bank words written */
} Writer;

static struct {
    uint32_t generation;
    uint32_t slots_known, surfaces_known, list_known; /* the prefixes the shadow holds */
    /* Surface slots from 3 that may still name a surface: written since they were last
     * withdrawn. Every gfx2_set_init withdraws them all, so forgetting keeps this. */
    uint32_t surfaces_live;
    uint32_t slot[G2_PASS_TRANSFERS][G2_SLOT_USED];
    uint32_t surface[GFX2_OWNER_SURFACES][G2_SURFACE_USED];
    uint32_t list[G2_PASS_TRANSFERS + 2u]; /* list words 0 to 224; 0 is the gate, never used */
} shadow;

void g2_shadow_invalidate(void)
{
    shadow.generation++;
    shadow.slots_known = 0;
    shadow.surfaces_known = 0;
    shadow.list_known = 0;
}

void g2_shadow_reset(void)
{
    g2_shadow_invalidate();
    shadow.surfaces_live = 0;
}

uint32_t g2_shadow_generation(void)
{
    return shadow.generation;
}

/* Words 4 and 5 of a held slot are zero, as every write leaves them. */
bool g2_shadow_holds(uint32_t n, const Gfx2Transfer *t)
{
    if (n >= shadow.slots_known) {
        return false;
    }
    const uint32_t *row = shadow.slot[n];
    return row[0] == t->source && row[1] == t->destination && row[2] == t->src_xy &&
           row[3] == t->dst_xy && row[6] == t->size && row[7] == t->color && row[8] == t->mode &&
           row[9] == t->end_xy;
}

static uint32_t span_open(Writer *w)
{
    Cons32DeviceStatus status;
    uint32_t enabled = g2_guard_begin(&status);

    w->status = status;
    return enabled;
}

/* A slot the shadow does not know is written whole, zeros past its used words included. */
static void slot_whole(Writer *w, uint32_t slot, const uint32_t *from, uint32_t used,
                       uint32_t *row)
{
    uint32_t words[CONS32_GFX2_SLOT_WORDS] = {0};

    for (uint32_t i = 0; i < used; i++) {
        words[i] = from[i];
    }
    uint32_t enabled = span_open(w);
    if (w->status == CONS32_DEVICE_OK) {
        gfx2_slot_write(slot, words);
        w->words += CONS32_GFX2_SLOT_WORDS;
        for (uint32_t i = 0; i < used; i++) {
            row[i] = from[i];
        }
    }
    g2_guard_end(enabled);
}

/* A known slot: one span, opened only when a word differs, writes the words that do. */
static void slot_changed(Writer *w, uint32_t slot, const uint32_t *from, uint32_t used,
                         uint32_t *row)
{
    uint32_t i = 0;

    while (i < used && from[i] == row[i]) {
        i++;
    }
    if (i == used) {
        return;
    }
    volatile uint32_t *bank = CONS32_GFX2_SLOT(slot);
    uint32_t enabled = span_open(w);
    if (w->status == CONS32_DEVICE_OK) {
        for (; i < used; i++) {
            if (from[i] != row[i]) {
                bank[i] = from[i];
                row[i] = from[i];
                w->words++;
            }
        }
    }
    g2_guard_end(enabled);
}

static void slot_put(Writer *w, uint32_t slot, const uint32_t *from, uint32_t used,
                     uint32_t *row, bool known)
{
    if (w->status != CONS32_DEVICE_OK) {
        return;
    }
    if (known) {
        slot_changed(w, slot, from, used, row);
    } else {
        slot_whole(w, slot, from, used, row);
    }
}

static void surfaces_put(Writer *w, const G2PassHead *head)
{
    for (uint32_t i = 0; i < head->surfaces; i++) {
        const G2SurfaceKey *key = &head->keys[i];
        uint32_t words[G2_SURFACE_USED] = {key->base, key->size, key->stride, key->word3};
        slot_put(w, GFX2_SLOT_OWNER_SURFACES + i, words, G2_SURFACE_USED, shadow.surface[i],
                 i < shadow.surfaces_known);
    }
    if (w->status == CONS32_DEVICE_OK && shadow.surfaces_known < head->surfaces) {
        shadow.surfaces_known = head->surfaces;
    }
    if (head->surfaces > shadow.surfaces_live) {
        shadow.surfaces_live = head->surfaces;
    }
}

static void transfers_put(Writer *w, const G2Part *part)
{
    uint32_t count = part->head.count;

    for (uint32_t i = 0; i < count; i++) {
        if (part->same[i] == 0) {
            slot_put(w, g2_part_slot(i), part->slot[i], G2_SLOT_USED, shadow.slot[i],
                     i < shadow.slots_known);
        }
    }
    if (w->status == CONS32_DEVICE_OK && shadow.slots_known < count) {
        shadow.slots_known = count;
    }
}

/* List words first to first + run - 1 in one span, if one differs or is not known. */
static void list_run(Writer *w, const uint32_t *words, uint32_t first, uint32_t run)
{
    uint32_t i = 0;

    while (i < run && first + i < shadow.list_known && words[i] == shadow.list[first + i]) {
        i++;
    }
    if (i == run || w->status != CONS32_DEVICE_OK) {
        return;
    }
    uint32_t enabled = span_open(w);
    if (w->status == CONS32_DEVICE_OK) {
        for (; i < run; i++) {
            uint32_t at = first + i;
            if (at >= shadow.list_known || words[i] != shadow.list[at]) {
                CONS32_GFX2_LIST[at] = words[i];
                shadow.list[at] = words[i];
                w->words++;
            }
        }
    }
    g2_guard_end(enabled);
}

/* The list words 1 to count and JUMP 512 after them, in runs of G2_SPAN_WORDS. */
static void list_put(Writer *w, const G2Part *part)
{
    uint32_t count = part->head.count;
    uint32_t words[G2_SPAN_WORDS];

    for (uint32_t done = 0; done <= count && w->status == CONS32_DEVICE_OK;) {
        uint32_t run = 0;
        for (; run < G2_SPAN_WORDS && done + run <= count; run++) {
            uint32_t n = done + run;
            words[run] = n < count ? part->list[n] : GFX2_JUMP(GFX2_SCENE_GATE);
        }
        list_run(w, words, GFX2_OWNER_FIRST + done, run);
        done += run;
    }
    if (w->status == CONS32_DEVICE_OK && shadow.list_known < GFX2_OWNER_FIRST + count + 1u) {
        shadow.list_known = GFX2_OWNER_FIRST + count + 1u;
    }
}

/* The surface slots an earlier part wrote and this one does not use (as batch_take in
 * system/libgfx/v2_batch.c withdraws the earlier batch's surfaces): word 3 zero, written where
 * the shadow does not know it is zero. */
static void surfaces_withdraw(Writer *w, uint32_t used)
{
    uint32_t enabled = 0;
    bool open = false;

    for (uint32_t i = used; i < shadow.surfaces_live && w->status == CONS32_DEVICE_OK; i++) {
        if (i < shadow.surfaces_known && shadow.surface[i][3] == 0) {
            continue;
        }
        if (!open) {
            enabled = span_open(w);
            open = true;
            if (w->status != CONS32_DEVICE_OK) {
                break;
            }
        }
        CONS32_GFX2_SLOT(GFX2_SLOT_OWNER_SURFACES + i)[3] = 0;
        shadow.surface[i][3] = 0;
        w->words++;
    }
    if (open) {
        g2_guard_end(enabled);
    }
    if (w->status == CONS32_DEVICE_OK) {
        shadow.surfaces_live = used;
    }
}

Cons32DeviceStatus g2_shadow_write(const G2Part *part, uint32_t *words)
{
    Writer w = {CONS32_DEVICE_OK, 0};

    if (part->generation != shadow.generation) {
        return CONS32_DEVICE_INVALID;
    }
    surfaces_put(&w, &part->head);
    transfers_put(&w, part);
    list_put(&w, part);
    surfaces_withdraw(&w, part->head.surfaces);
    *words += w.words;
    if (w.status != CONS32_DEVICE_OK) {
        g2_shadow_invalidate();
    }
    return w.status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
