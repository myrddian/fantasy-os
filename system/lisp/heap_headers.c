/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "heap.h"
#include "arena_address.h"
#include "module.h"

#include <kernel.h>
#include <string.h>

#define FREE_CLASS 0x80u
#define NO_CLASS 0xffu
#define HEADER_SLOTS_PER_PAGE (LISP_PAGE_BYTES / 8u)

uint32_t lisp_header_order(uint32_t words)
{
    uint32_t slots = (words + 1u) / 2u;
    uint32_t order = 0;
    while ((1u << order) < slots) {
        order++;
    }
    return order;
}

uint32_t lisp_object_words(uint32_t payload_words)
{
    uint32_t max_words = LISP_HEADER_MAX_PAGES * (LISP_PAGE_BYTES / 4u);
    return payload_words <= max_words - 2u ? (payload_words + 3u) & ~1u : 0;
}

static uint32_t *links(const LispArena *arena, uint32_t slot)
{
    return LISP_ARENA_ADDRESS(arena->base + 8u * slot);
}

/* Only free blocks use their first two words for list links. The side order byte at a block
 * start distinguishes an exact free buddy from a live block or the inside of another block. */
static void free_block(LispArena *arena, uint32_t slot, uint32_t order)
{
    uint32_t next = arena->free_lists[order];
    uint32_t *node = links(arena, slot);
    node[0] = next;
    node[1] = LISP_NO_INDEX;
    if (next != LISP_NO_INDEX) {
        links(arena, next)[1] = slot;
    }
    arena->free_lists[order] = slot;
    arena->orders[slot] = (uint8_t)(FREE_CLASS | order);
}

static void unlist(LispArena *arena, uint32_t slot, uint32_t order)
{
    uint32_t *node = links(arena, slot);
    uint32_t next = node[0], prev = node[1];
    if (next != LISP_NO_INDEX) {
        links(arena, next)[1] = prev;
    }
    if (prev != LISP_NO_INDEX) {
        links(arena, prev)[0] = next;
    } else {
        arena->free_lists[order] = next;
    }
    arena->orders[slot] = NO_CLASS;
}

bool lisp_header_grow(LispWorld *world, uint32_t minimum_words)
{
    uint32_t pages = LISP_OBJECT_PAGES;
    while (pages * (LISP_PAGE_BYTES / 4u) < minimum_words) {
        pages *= 2u;
    }
    LispHeap *heap = world->heap;
    uint32_t index = 0;
    while (index < LISP_HEADER_ARENAS && heap->headers[index].base != 0) {
        index++;
    }
    if (index == LISP_HEADER_ARENAS) {
        return false;
    }
    LispArena *arena = &heap->headers[index];
    uint32_t slots = pages * HEADER_SLOTS_PER_PAGE;
    uint32_t bytes = 4u * lisp_mark_words(slots) + slots;
    uint32_t metadata_pages = (bytes + LISP_PAGE_BYTES - 1u) / LISP_PAGE_BYTES;
    uint32_t base = PagesTake(pages);
    if (base == 0) {
        return false;
    }
    uint32_t metadata = PagesTake(metadata_pages);
    if (metadata == 0) {
        PagesGive(base);
        return false;
    }
    memset(LISP_ARENA_ADDRESS(metadata), 0, metadata_pages * LISP_PAGE_BYTES);
    arena->base = base;
    arena->pages = pages;
    arena->metadata = metadata;
    arena->live_count = 0;
    memset(heap->owners + base / LISP_PAGE_BYTES, (int)(index + 1u), pages);
    arena->orders = (uint8_t *)lisp_mark_init(&arena->marks, LISP_ARENA_ADDRESS(metadata), slots);
    memset(arena->orders, NO_CLASS, slots);
    for (uint32_t i = 0; i < LISP_HEADER_CLASSES; i++) {
        arena->free_lists[i] = LISP_NO_INDEX;
    }
    free_block(arena, 0, lisp_header_order(slots * 2u));
    if (world->object_base == 0) {
        world->object_base = base;
    }
    return true;
}

static LispArena *find_fit(LispWorld *world, uint32_t wanted, uint32_t *order_out)
{
    LispHeap *heap = world->heap;
    for (uint32_t i = 0; i < LISP_HEADER_ARENAS; i++) {
        LispArena *arena = &heap->headers[i];
        if (arena->base == 0 || (heap->gc.releases & (1u << i)) != 0) {
            continue;
        }
        for (uint32_t order = wanted; order < LISP_HEADER_CLASSES; order++) {
            if (arena->free_lists[order] != LISP_NO_INDEX) {
                *order_out = order;
                return arena;
            }
        }
    }
    return NULL;
}

bool lisp_header_reserve(LispWorld *world, uint32_t words)
{
    if (words == 0) {
        return true;
    }
    if (words > LISP_HEADER_MAX_PAGES * (LISP_PAGE_BYTES / 4u)) {
        return false;
    }
    uint32_t order;
    return find_fit(world, lisp_header_order(words), &order) != NULL ||
           lisp_header_grow(world, words);
}

uint32_t lisp_header_take(LispWorld *world, uint32_t words)
{
    uint32_t order, wanted = lisp_header_order(words);
    LispArena *arena = find_fit(world, wanted, &order);
    if (arena == NULL) {
        if (!lisp_header_grow(world, words)) {
            return 0;
        }
        arena = find_fit(world, wanted, &order);
    }
    uint32_t slot = arena->free_lists[order];
    unlist(arena, slot, order);
    while (order > wanted) {
        order--;
        free_block(arena, slot + (1u << order), order);
    }
    arena->orders[slot] = (uint8_t)wanted;
    arena->live_count++;
    lisp_gc_allocated(world, &arena->marks, slot, words / 2u);
    return arena->base + 8u * slot;
}

void lisp_header_free(LispWorld *world, LispArena *arena, uint32_t slot)
{
    uint32_t order = arena->orders[slot];
    uint32_t slots = arena->pages * HEADER_SLOTS_PER_PAGE;
    uint32_t *header = links(arena, slot);
    if ((header[0] & 255u) == LISP_NATIVE_CODE) {
        lisp_module_drop(world, header + 2);
    }
    world->words_used -= header[0] >> 8;
    lisp_bitmap_set(arena->marks.live, slot, 0);
    arena->orders[slot] = NO_CLASS;
    arena->live_count--;
    for (;;) {
        uint32_t buddy = slot ^ (1u << order);
        if (buddy >= slots || arena->orders[buddy] != (FREE_CLASS | order)) {
            break;
        }
        unlist(arena, buddy, order);
        if (buddy < slot) {
            slot = buddy;
        }
        order++;
    }
    free_block(arena, slot, order);
}

uint32_t lisp_header_region(const LispWorld *world, uint32_t address)
{
    uint32_t page = address / LISP_PAGE_BYTES;
    const LispHeap *heap = world->heap;
    return page < heap->owner_count ? heap->owners[page] : 0;
}

LispArena *lisp_header_find(const LispWorld *world, uint32_t address)
{
    uint32_t region = lisp_header_region(world, address);
    return region == 0 ? NULL : &world->heap->headers[region - 1u];
}

void lisp_header_release(LispHeap *heap, uint32_t index)
{
    LispArena *arena = &heap->headers[index];
    memset(heap->owners + arena->base / LISP_PAGE_BYTES, 0, arena->pages);
    PagesGive(arena->base);
    PagesGive(arena->metadata);
    arena->base = 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
