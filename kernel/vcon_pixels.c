/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "vcon.h"

#include <string.h>

/* Pixel consoles (spec/abi/kernel-v6.md#pixel-consoles, ADR 0028 section 2): a console with a
 * surface of one byte per pixel in a pool run of its own, ConCreatePixels and ConSurface.
 * vcon_damage.c keeps the damage box. A pixel console is otherwise a text console, its grid
 * 80 x 30, which ConCells and the console record still read.
 *
 * A freed console's surface may still be drawn on: a task that was on the console keeps the
 * pointer ConSurface gave it after the task moves to the system console. So the surface's pages
 * return to the pool only when the last task that was on the console ends, and until then the
 * surface is an orphan here, with those tasks as its holders. A task is on one console, so it
 * holds at most one orphan, and every orphan has a holder: TASK_CAPACITY orphans always do. */

/* The surface bytes zeroed in one span with interrupts off: under 5,000 clocks, a tick included.
 * memset takes FILLW (ruling G1-R8), about 1.5 clocks a byte with about 2,900 of call, lock and
 * tick (make bench-console), so a step of 1,024 bytes is about 4,500. */
#define ZERO_STEP 1024u
#define HOLDER_WORDS (TASK_CAPACITY / 32u)

typedef struct Orphan {
    uint32_t base; /* 0 for a free slot */
    uint32_t pages;
    uint32_t holders[HOLDER_WORDS]; /* bit i for task i */
} Orphan;

static Orphan orphans[TASK_CAPACITY];
static Orphan *building; /* the orphan vcon_surface_hold fills as vcon_free moves the tasks */
static uint32_t orphan_count; /* the orphans kept, so a task end with none walks no slots */

static uint32_t surface_bytes(const VConsole *c)
{
    return (uint32_t)(c->surface_w * c->surface_h);
}

/* Takes a pool run for a w x h surface for console c, not yet ready, when w is not 0. Returns
 * false, changing nothing, when the pool has no run for it. */
bool vcon_surface_take(VConsole *c, int32_t w, int32_t h)
{
    uint32_t pages = ((uint32_t)(w * h) + PAGE_SIZE - 1u) / PAGE_SIZE;
    uint32_t base;

    if (w == 0) {
        return true;
    }
    base = PagesAlloc(pages);
    if (base == 0) {
        return false;
    }
    c->surface = (uint8_t *)base;
    c->surface_w = w;
    c->surface_h = h;
    c->surface_pages = pages;
    return true;
}

/* The steps that zero console c's surface, 0 for a text console. */
int32_t vcon_surface_steps(const VConsole *c)
{
    return (int32_t)((surface_bytes(c) + ZERO_STEP - 1u) / ZERO_STEP);
}

/* Zeroes the step-th ZERO_STEP bytes of console c's surface, or its last bytes. */
void vcon_surface_zero(VConsole *c, int32_t step)
{
    uint32_t at = (uint32_t)step * ZERO_STEP;
    uint32_t n = surface_bytes(c) - at < ZERO_STEP ? surface_bytes(c) - at : ZERO_STEP;

    memset(c->surface + at, 0, n);
}

/* A free orphan slot, which the bound above guarantees. */
static Orphan *free_orphan(void)
{
    uint32_t i;

    for (i = 0; i < TASK_CAPACITY; i++) {
        if (orphans[i].base == 0) {
            return &orphans[i];
        }
    }
    Panic("vcon: no orphan slot for a surface");
    return NULL;
}

/* Task i, which was on pixel console c, holds c's surface: vcon_free calls this as it moves the
 * console's tasks, in the loop it makes anyway, so a free costs no second pass over the tasks. */
void vcon_surface_hold(VConsole *c, uint32_t i)
{
    if (!vcon_is_pixels(c) || task_get(i)->entry->state == TASK_FREE) {
        return;
    }
    if (building == NULL) {
        building = free_orphan();
    }
    building->holders[i / 32u] |= 1u << (i % 32u);
}

/* Console c's surface once vcon_free has moved its tasks: freed now if no task was on c, or else
 * kept as an orphan until the last of those tasks ends. */
void vcon_surface_release(VConsole *c)
{
    if (!vcon_is_pixels(c)) {
        return;
    }
    if (building == NULL) {
        PagesFree((uint32_t)c->surface, c->surface_pages);
    } else {
        building->base = (uint32_t)c->surface;
        building->pages = c->surface_pages;
        building = NULL;
        orphan_count++;
    }
    c->surface = NULL;
}

static bool held(const Orphan *o)
{
    uint32_t i;

    for (i = 0; i < HOLDER_WORDS; i++) {
        if (o->holders[i] != 0) {
            return true;
        }
    }
    return false;
}

/* Task, ending, lets go of the orphan it holds, if any, which is freed if it was the last, with a
 * window after the free. Called with the lock held. */
void vcon_surface_task_end(Task *task)
{
    uint32_t id = task->entry->id;
    uint32_t bit = 1u << (id % 32u);
    uint32_t i;

    for (i = 0; i < TASK_CAPACITY && orphan_count != 0; i++) {
        Orphan *o = &orphans[i];

        if (o->base != 0 && (o->holders[id / 32u] & bit) != 0) {
            o->holders[id / 32u] &= ~bit;
            if (!held(o)) {
                PagesFree(o->base, o->pages);
                o->base = 0;
                orphan_count--;
                kernel_window();
            }
            return; /* a task holds at most one orphan */
        }
    }
}

/* Console id in *out, a pixel console the caller may draw on, its owner or a task on it, or only
 * its owner when owner_only is true: 0, -4 for an id that names no pixel console, or -1. Id 0
 * names the caller's own console, as for ConChildren. Called with the lock held. */
int32_t vcon_drawable(int32_t id, bool owner_only, VConsole **out)
{
    Task *self = sched_current();
    VConsole *c = id == 0 ? self->vcon : vcon_get(id);

    if (c == NULL || !vcon_is_pixels(c)) {
        return KERR_INVALID;
    }
    if (c->owner != (int32_t)self->entry->id && (owner_only || self->vcon != c)) {
        return KERR_NOT_FOUND;
    }
    *out = c;
    return 0;
}

/* A new pixel console with a zeroed w x h surface and an 80 x 30 grid, owned by the caller.
 * Returns its id, -4 for w not a multiple of 4 in 4 to 1024 or h outside 1 to 768, or -3 when all
 * 64 consoles exist or the pool has no run for its grid and input or its surface. */
int32_t ConCreatePixels(int32_t w, int32_t h)
{
    if (w < 4 || w > VCON_SURFACE_MAX_W || w % 4 != 0 || h < 1 || h > VCON_SURFACE_MAX_H) {
        return KERR_INVALID;
    }
    return vcon_create(CONS32_TEXT_COLUMNS, CONS32_TEXT_ROWS, w, h);
}

/* Stores console id's surface at pixels and its size at w and h, each skipped when NULL. Returns
 * 0, -4 for an id that names no pixel console or a pointer whose word is not in RAM, or -1 for a
 * task that is neither the console's owner nor on it. */
int32_t ConSurface(int32_t id, uint8_t **pixels, int32_t *w, int32_t *h)
{
    VConsole *c = NULL;
    uint8_t *surface = NULL;
    int32_t width = 0;
    int32_t height = 0;
    int32_t result;

    if ((pixels != NULL && fs_check_buffer(pixels, sizeof *pixels) != 0) ||
        (w != NULL && fs_check_buffer(w, sizeof *w) != 0) ||
        (h != NULL && fs_check_buffer(h, sizeof *h) != 0)) {
        return KERR_INVALID;
    }
    kernel_lock();
    result = vcon_drawable(id, false, &c);
    if (result == 0) {
        surface = c->surface;
        width = c->surface_w;
        height = c->surface_h;
    }
    kernel_unlock();
    if (result != 0) {
        return result;
    }
    if (pixels != NULL) {
        *pixels = surface;
    }
    if (w != NULL) {
        *w = width;
    }
    if (h != NULL) {
        *h = height;
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
