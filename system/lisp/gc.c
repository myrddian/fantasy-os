/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "heap.h"
#include "arena_address.h"
#include "module.h"

#define PAIR_REGION 0u
#define FIRST_HEADER_REGION 1u

void lisp_gc_start(LispWorld *world)
{
    LispCollector *gc = &world->heap->gc;
    if (gc->phase != GC_IDLE) {
        return;
    }
    gc->phase = GC_ROOTS;
    gc->epoch ^= 1u;
    gc->debt = 0;
    gc->root_kind = 0;
    gc->root_index = 0;
    gc->root_slot = 0;
    gc->root_frame = NULL;
    gc->sweep_region = PAIR_REGION;
    gc->sweep_word = 0;
    gc->object = LISP_NIL;
}

void lisp_gc_allocated(LispWorld *world, LispMarks *marks, uint32_t slot, uint32_t debt)
{
    LispCollector *gc = &world->heap->gc;
    lisp_bitmap_set(marks->live, slot, 1);
    lisp_bitmap_set(marks->epochs, slot, gc->epoch);
    if (gc->debt < world->heap->debt_limit) {
        gc->debt += debt;
    }
}

static void shade_region(LispCollector *gc, LispMarks *marks, uint32_t slot, uint32_t region)
{
    uint32_t word = slot / 32u, mask = 1u << (slot % 32u);
    if ((marks->live[word] & mask) != 0 && ((marks->epochs[word] & mask) != 0) != (gc->epoch != 0)) {
        /* Only white slots reach this point. Flipping this bit sets the current epoch. */
        marks->epochs[word] ^= mask;
        lisp_gray_add(marks, slot);
        gc->gray_regions |= 1u << region;
    }
}

void lisp_gc_shade(LispWorld *world, LispValue value)
{
    uint32_t tag = value & 7u;
    if ((tag != 1u && tag != 2u) || world->heap == NULL) {
        return;
    }
    LispHeap *heap = world->heap;
    LispCollector *gc = &heap->gc;
    if (gc->phase != GC_MARK && gc->phase != GC_ROOTS) {
        return;
    }
    if (tag == 1u) {
        uint32_t offset = value - world->pair_base;
        if (offset < 8u * world->pairs_used) {
            shade_region(gc, &heap->pairs, offset / 8u, PAIR_REGION);
        }
        return;
    }
    uint32_t address = value - 2u;
    uint32_t region = lisp_header_region(world, address);
    if (region != 0) {
        LispArena *arena = &heap->headers[region - FIRST_HEADER_REGION];
        shade_region(gc, &arena->marks, (address - arena->base) / 8u, region);
    }
}

void lisp_store(LispWorld *world, LispValue *slot, LispValue value)
{
    uint32_t tag = value & 7u;
    if (tag == 1u || tag == 2u) {
        lisp_gc_shade(world, value);
    }
    *slot = value;
}

static bool mark_step(LispWorld *world)
{
    LispHeap *heap = world->heap;
    LispCollector *gc = &heap->gc;
    if (gc->object == LISP_NIL) {
        if (gc->gray_regions == 0) {
            return false;
        }
        uint32_t region = lisp_first_bit(gc->gray_regions);
        LispMarks *marks = &heap->pairs;
        uint32_t tagged_base = world->pair_base + 1u;
        if (region != PAIR_REGION) {
            LispArena *arena = &heap->headers[region - FIRST_HEADER_REGION];
            marks = &arena->marks;
            tagged_base = arena->base + 2u;
        }
        gc->object = tagged_base + 8u * lisp_gray_pop(marks);
        lisp_gc_trace_start(world, gc);
        if (marks->summary[LISP_GRAY_LEVELS - 1u][0] == 0) {
            gc->gray_regions &= ~(1u << region);
        }
        return true;
    }
    if (!lisp_gc_trace_step(world, gc)) {
        gc->object = LISP_NIL;
    }
    return true;
}

static void free_pair(LispWorld *world, uint32_t slot)
{
    LispHeap *heap = world->heap;
    uint32_t *cell = LISP_ARENA_ADDRESS(world->pair_base + 8u * slot);
    cell[0] = heap->pair_free;
    cell[1] = 0;
    heap->pair_free = slot;
    heap->free_pairs++;
    lisp_bitmap_set(heap->pairs.live, slot, 0);
}

/* Frees every white pair in one bitmap word: at most 32 short frees, so a sweep step stays
 * within the slice bound and reclaims a word of garbage pairs at once. */
static void free_white_pairs(LispWorld *world, uint32_t word, uint32_t white)
{
    while (white != 0) {
        uint32_t bit = lisp_first_bit(white);
        free_pair(world, word * 32u + bit);
        white &= white - 1u;
    }
}

static bool sweep_step(LispWorld *world)
{
    LispHeap *heap = world->heap;
    LispCollector *gc = &heap->gc;
    uint32_t region = gc->sweep_region;
    if (region > LISP_HEADER_ARENAS) {
        return false;
    }
    LispArena *arena = NULL;
    LispMarks *marks = &heap->pairs;
    uint32_t slots = world->pairs_used;
    if (region != PAIR_REGION) {
        arena = &heap->headers[region - FIRST_HEADER_REGION];
        marks = &arena->marks;
        slots = arena->base != 0 && arena->live_count != 0 ? arena->pages * (LISP_PAGE_BYTES / 8u) : 0;
    }
    uint32_t word = gc->sweep_word;
    if (word >= (slots + 31u) / 32u) {
        if (region > FIRST_HEADER_REGION && arena->base != 0 && arena->live_count == 0) {
            gc->releases |= 1u << (region - FIRST_HEADER_REGION);
        }
        gc->sweep_region++;
        gc->sweep_word = 0;
        return true;
    }
    uint32_t epochs = marks->epochs[word];
    uint32_t white = marks->live[word] & (gc->epoch != 0 ? ~epochs : epochs);
    if (white == 0) {
        gc->sweep_word++;
        return true;
    }
    if (arena == NULL) {
        free_white_pairs(world, word, white);
        gc->sweep_word++;
        return true;
    }
    lisp_header_free(world, arena, word * 32u + lisp_first_bit(white));
    return true;
}

bool lisp_gc_slice(LispWorld *world)
{
    LispCollector *gc = &world->heap->gc;
    uint32_t quota = gc->phase == GC_SWEEP ? 1u : LISP_GC_QUOTA;
    for (uint32_t step = 0; step < quota; step++) {
        switch (gc->phase) {
        case GC_ROOTS:
            if (!lisp_gc_root_step(world)) {
                gc->phase = GC_MARK;
            }
            break;
        case GC_MARK:
            if (!mark_step(world)) {
                gc->phase = GC_SWEEP;
                return true;
            }
            break;
        case GC_SWEEP:
            if (!sweep_step(world)) {
                gc->phase = GC_IDLE;
                gc->cycles++;
                return false;
            }
            break;
        case GC_IDLE:
            return false;
        }
    }
    return true;
}

/* At most one empty header arena is handed to the kernel outside the measured collector slice. */
static void release_arena(LispHeap *heap)
{
    LispCollector *gc = &heap->gc;
    if (gc->releases != 0) {
        uint32_t index = lisp_first_bit(gc->releases);
        lisp_header_release(heap, index);
        gc->releases &= ~(1u << index);
    }
}

/* Collector work at a dispatcher safe point between frame steps: starts a due cycle and runs
 * one slice. Cold compiler boot has no Lisp peers, so it finishes a started cycle instead. */
void lisp_gc_safe_point(LispWorld *world)
{
    LispCollector *gc = &world->heap->gc;
    if (gc->phase == GC_IDLE && gc->debt >= world->heap->debt_limit) {
        lisp_gc_start(world);
    }
    if (world->cold_compiling) {
        while (lisp_gc_slice(world)) {
        }
    } else {
        lisp_gc_slice(world);
    }
}

void lisp_gc_poll(LispWorld *world)
{
    lisp_gc_safe_point(world);
    release_arena(world->heap);
    lisp_module_reap(world);
}

bool lisp_gc_pending(const LispWorld *world)
{
    const LispCollector *gc = &world->heap->gc;
    return gc->phase != GC_IDLE || gc->debt >= world->heap->debt_limit ||
           world->retired_modules != NULL;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
