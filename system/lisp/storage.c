/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "heap.h"
#include "arena_address.h"
#include "hash.h"

#include <cons32.h>
#include <kernel.h>
#include <string.h>

#define PAIR_SLOTS_PER_PAGE (LISP_PAGE_BYTES / 8u)
#define EMERGENCY_PAIRS 8u

static bool init_arenas(LispWorld *world, uint32_t pages, bool pin)
{
    memset(world, 0, sizeof(*world));
    if (pages == 0 || pages > LISP_MAX_PAIR_PAGES) {
        return false;
    }
    uint32_t base = PagesTake(pages);
    if (base == 0) {
        return false;
    }
    uint32_t slots = pages * PAIR_SLOTS_PER_PAGE;
    uint32_t owner_count = *CONS32_RAM_SIZE / LISP_PAGE_BYTES;
    uint32_t bytes = sizeof(LispHeap) + 4u * lisp_mark_words(slots) + owner_count;
    uint32_t metadata_pages = (bytes + LISP_PAGE_BYTES - 1u) / LISP_PAGE_BYTES;
    uint32_t metadata = PagesTake(metadata_pages);
    if (metadata == 0) {
        PagesGive(base);
        return false;
    }
    memset(LISP_ARENA_ADDRESS(metadata), 0, metadata_pages * LISP_PAGE_BYTES);
    LispHeap *heap = LISP_ARENA_ADDRESS(metadata);
    world->pair_base = base;
    world->heap = heap;
    heap->pages = pages;
    heap->pair_free = LISP_NO_INDEX;
    heap->free_pairs = slots;
    heap->debt_limit = slots / 32u < 4096u ? slots / 32u : 4096u;
    heap->owner_count = owner_count;
    heap->owners = (uint8_t *)lisp_mark_init(&heap->pairs, (uint32_t *)(heap + 1), slots);
    if (!lisp_header_grow(world, 0) || (pin && PairArenaConfigure(base) != 0)) {
        LispArena *arena = &heap->headers[0];
        if (arena->base != 0) {
            lisp_header_release(heap, 0);
        }
        PagesGive(metadata);
        PagesGive(base);
        world->heap = NULL;
        world->pair_base = 0;
        world->object_base = 0;
        return false;
    }
    world->specials = LISP_NIL;
    world->dispatch_specials = LISP_NIL;
    world->emergency_condition = LISP_NIL;
    for (uint32_t i = 0; i < LISP_INTERN_BUCKETS; i++) {
        world->interned[i] = LISP_NIL;
    }
    return true;
}

bool lisp_init_with_pages(LispWorld *world, uint32_t pages)
{
    return init_arenas(world, pages, true);
}

/* Band decoding uses software accessors and never runs native Lisp during validation. */
bool lisp_init_unpinned(LispWorld *world, uint32_t pages)
{
    return init_arenas(world, pages, false);
}

bool lisp_init(LispWorld *world)
{
    return lisp_init_with_pages(world, LISP_PAIR_PAGES);
}

LispValue lisp_error(LispWorld *world, const char *message)
{
    if (world->error == NULL) {
        world->error = message;
    }
    return LISP_NIL;
}

LispValue lisp_fixnum(int32_t number)
{
    return (uint32_t)number << 2;
}

int32_t lisp_number(LispValue value)
{
    uint32_t payload = value >> 2;
    if (payload < (1u << 29)) {
        return (int32_t)payload;
    }
    return -(int32_t)((1u << 30) - payload);
}

bool lisp_is_char(LispValue value)
{
    uint32_t scalar = value >> 6;
    return (value & 63u) == 15u && scalar <= 0x10ffffu &&
           (scalar < 0xd800u || scalar > 0xdfffu);
}

LispValue lisp_char(uint32_t scalar)
{
    return (scalar << 6) | 15u;
}

bool lisp_reserve(LispWorld *world, uint32_t pairs, uint32_t words)
{
    if (pairs != 0 && (pairs >= world->heap->free_pairs ||
                       world->heap->free_pairs - pairs < EMERGENCY_PAIRS)) {
        lisp_gc_start(world);
        lisp_error(world, "storage-condition: pair arena needs collection");
        return false;
    }
    if (!lisp_header_reserve(world, words)) {
        lisp_gc_start(world);
        lisp_error(world, "storage-condition: object arenas need collection");
        return false;
    }
    return true;
}

bool lisp_pair_available(const LispWorld *world)
{
    return world->heap->free_pairs > EMERGENCY_PAIRS;
}

LispValue lisp_cons(LispWorld *world, LispValue car, LispValue cdr)
{
    LispHeap *heap = world->heap;
    if (!lisp_pair_available(world)) {
        lisp_gc_start(world);
        return lisp_error(world, "storage-condition: pair arena needs collection");
    }
    uint32_t slot = heap->pair_free;
    if (slot == LISP_NO_INDEX) {
        slot = world->pairs_used++;
    }
    uint32_t address = world->pair_base + 8u * slot;
    LispValue *cell = LISP_ARENA_ADDRESS(address);
    if (heap->pair_free != LISP_NO_INDEX) {
        heap->pair_free = cell[0];
    }
    lisp_store(world, &cell[0], car);
    lisp_store(world, &cell[1], cdr);
    heap->free_pairs--;
    lisp_gc_allocated(world, &heap->pairs, slot, 1);
    return address + 1u;
}

LispValue *lisp_pair(LispWorld *world, LispValue value)
{
    if (world->pairs_used == 0 || value < world->pair_base) {
        return NULL;
    }
    uint32_t offset = value - world->pair_base;
#ifdef LISP_HOST_COMPILER
    bool live = (offset & 7u) == 1u && offset / 8u < world->pairs_used &&
                lisp_bitmap_has(world->heap->pairs.live, offset / 8u);
#else
    bool live = __builtin_livepair(world->heap->pairs.live, world->pairs_used, offset) != 0;
#endif
    return live ? LISP_ARENA_ADDRESS(value - 1u) : NULL;
}

bool lisp_take(LispWorld *world, LispValue *list, LispValue *value)
{
    LispValue *cell = lisp_pair(world, *list);
    if (cell == NULL) {
        return false;
    }
    lisp_store(world, value, cell[0]);
    lisp_store(world, list, cell[1]);
    return true;
}

bool lisp_list_length(LispWorld *world, LispValue list, uint32_t *length)
{
    uint32_t count = 0;
    /* At each power of two, advance the cycle checkpoint. Each cdr is read once. */
    LispValue checkpoint = list;
    uint32_t span = 1, distance = 0;
    while (list != LISP_NIL) {
        const LispValue *pair = lisp_pair(world, list);
        if (pair == NULL) {
            return false;
        }
        list = pair[1];
        count++;
        if (list == checkpoint) {
            return false;
        }
        if (++distance == span) {
            checkpoint = list;
            span *= 2u;
            distance = 0;
        }
    }
    *length = count;
    return true;
}

LispValue lisp_alloc(LispWorld *world, uint32_t kind, uint32_t payload_words)
{
    uint32_t words = lisp_object_words(payload_words);
    if (words == 0) {
        return lisp_error(world, "storage-condition: object is too large");
    }
    uint32_t address = lisp_header_take(world, words);
    if (address == 0) {
        lisp_gc_start(world);
        return lisp_error(world, "storage-condition: object arenas need collection");
    }
    uint32_t *record = LISP_ARENA_ADDRESS(address);
    memset(record, 0, words * 4u);
    record[0] = words << 8 | kind;
    world->words_used += words;
    return address + 2u;
}

static bool object_shape(const LispValue *record, uint32_t words, uint32_t kind)
{
    switch (kind) {
    case LISP_SYMBOL:
        return words >= 2u + LISP_SYM_FIELDS;
    case LISP_STRING:
    case LISP_VECTOR:
        return words >= 4u && record[2] <= words - 3u;
    case LISP_BYTES:
        return words >= 4u && record[2] <= 4u * (words - 3u);
    case LISP_CLOSURE:
    case LISP_STRUCT:
        return words >= 4u && record[3] <= words - 4u;
    case LISP_STRUCT_DESCRIPTOR:
    case LISP_INTERPRETED_BODY:
    case LISP_CONDITION:
        return words >= 6u;
    case LISP_NATIVE_CODE:
        return words >= 12u;
    case LISP_HASH:
        return words >= LISP_HASH_FIELDS + 2u;
#ifdef LISP_DEVICE_BRIDGE
    case LISP_DEVICE_HANDLE:
#endif
    case LISP_FIXED:
        return words >= 4u;
    case LISP_CELL:
    case LISP_BUILTIN:
    case LISP_METHOD_BODY:
        return words >= 4u;
    default:
        return true;
    }
}

LispValue *lisp_object_record(LispWorld *world, LispValue value)
{
    if ((value & 7u) != 2u) {
        return NULL;
    }
    uint32_t address = value - 2u;
    LispArena *arena = lisp_header_find(world, address);
    if (arena == NULL) {
        return NULL;
    }
    uint32_t slot = (address - arena->base) / 8u;
    if (!lisp_bitmap_has(arena->marks.live, slot)) {
        return NULL;
    }
    LispValue *record = LISP_ARENA_ADDRESS(address);
    uint32_t words = record[0] >> 8;
    uint32_t max_words = 2u << arena->orders[slot];
    if (words < 2u || (words & 1u) != 0 || words > max_words ||
        !object_shape(record, words, record[0] & 255u)) {
        return NULL;
    }
    return record;
}

LispValue *lisp_object(LispWorld *world, LispValue value, uint32_t kind)
{
    LispValue *record = lisp_object_record(world, value);
    return record != NULL && (record[0] & 255u) == kind ? record + 2 : NULL;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
