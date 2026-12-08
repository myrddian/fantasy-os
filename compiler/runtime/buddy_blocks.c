/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "buddy.h"

#include <stddef.h>
#include <string.h>

/* The buddy heap's blocks, roots and free lists (spec/abi/kernel-v2.md#task-heaps). buddy.c owns
 * the arenas and the calls.
 *
 * Each arena starts with its side table, whole pages of one byte for each 16-byte granule of the
 * roots that follow it. The roots are split from there into powers of two, largest first, so an
 * 816-page arena is a 48-page table, a 512-page root and then a 256-page root. A block is 2^order
 * bytes, order 4 (16 bytes) up to its root's, at an offset from its root's base that is a multiple
 * of its size, so a root needs no alignment beyond 8 bytes. The table entry of a block's first
 * granule holds its order and whether it is live, and every other granule's entry is 0. A free
 * block's first 8 bytes link it into the list of its order.
 *
 * The table and the links lie in the program's own memory, where a stray write can reach them.
 * So before anything is written, an order read from the table must fit its block, and a link
 * written through must be NULL or lie in an arena; otherwise the call changes nothing and the
 * caller reports misuse. This keeps an overflow into the heap's metadata from turning into writes
 * outside the heap, though it does not catch every corruption. */

/* The base of arena's roots, which follow its table. */
uint32_t buddy_roots(const Cons32BuddyArena *arena)
{
    return arena->base + arena->table * PAGE_BYTES;
}

/* The table entry of the granule at address, which lies in arena's roots. */
uint8_t *buddy_entry(const Cons32BuddyArena *arena, uint32_t address)
{
    return (uint8_t *)arena->base + ((address - buddy_roots(arena)) >> MIN_ORDER);
}

/* The slot of the arena, not a large run, whose roots hold a granule at address, or NO_SLOT. */
uint32_t buddy_slot_of(const Cons32Buddy *heap, uint32_t address)
{
    uint32_t slot;

    for (slot = 0; slot < heap->slots; slot++) {
        const Cons32BuddyArena *arena = &heap->arenas[slot];
        uint32_t roots = buddy_roots(arena);
        uint32_t offset = address - roots;

        if (arena->pages != 0 && !arena->large && address >= roots &&
            offset < (arena->pages - arena->table) * PAGE_BYTES && offset % MIN_BLOCK == 0) {
            return slot;
        }
    }
    return NO_SLOT;
}

/* The pages of the root that starts the remaining pages of an arena. */
static uint32_t root_pages(uint32_t remaining)
{
    if (remaining >= MAX_ROOT_PAGES) {
        return MAX_ROOT_PAGES;
    }
    /* Fill the bits below the highest set bit, then keep just that bit. */
    remaining |= remaining >> 1;
    remaining |= remaining >> 2;
    remaining |= remaining >> 4;
    remaining |= remaining >> 8;
    remaining |= remaining >> 16;
    return remaining - (remaining >> 1);
}

static uint32_t root_order(uint32_t pages)
{
    uint32_t order = PAGE_ORDER;

    while (pages > 1u) {
        pages >>= 1;
        order++;
    }
    return order;
}

/* The base and order of the root of arena that holds address, which lies in its roots. */
static uint32_t find_root(const Cons32BuddyArena *arena, uint32_t address, uint32_t *order)
{
    uint32_t at = buddy_roots(arena);
    uint32_t remaining = arena->pages - arena->table;
    uint32_t pages = root_pages(remaining);

    while (address >= at + pages * PAGE_BYTES) {
        at += pages * PAGE_BYTES;
        remaining -= pages;
        pages = root_pages(remaining);
    }
    *order = root_order(pages);
    return at;
}

/* Whether a block of order can start at address in arena: order 4 up to its root's, at a
 * multiple of its size in that root. */
int buddy_fits(const Cons32BuddyArena *arena, uint32_t address, uint32_t order)
{
    uint32_t top;
    uint32_t root;

    if (order < MIN_ORDER) {
        return 0;
    }
    root = find_root(arena, address, &top);
    return order <= top && (address - root) % (1u << order) == 0;
}

/* Whether a link read from the heap's memory can be written through: NULL, or a granule of one
 * of the heap's arenas. */
static int link_ok(const Cons32Buddy *heap, const void *link)
{
    return link == NULL || buddy_slot_of(heap, (uint32_t)link) != NO_SLOT;
}

/* Whether the links of block, which lies in an arena, can be written through. */
static int links_ok(const Cons32Buddy *heap, const Block *block)
{
    return link_ok(heap, block->next) && link_ok(heap, block->prev);
}

int buddy_heads_ok(const Cons32Buddy *heap)
{
    uint32_t i;

    for (i = 0; i < CONS32_BUDDY_ORDERS; i++) {
        if (!link_ok(heap, heap->free_blocks[i])) {
            return 0;
        }
    }
    return 1;
}

/* Puts block, a free block of order, at the head of the free list of order, whose head is known
 * to be NULL or in an arena. */
static void push(Cons32Buddy *heap, Block *block, uint32_t order)
{
    Block **head = (Block **)&heap->free_blocks[order - MIN_ORDER];

    block->next = *head;
    block->prev = NULL;
    if (*head != NULL) {
        (*head)->prev = block;
    }
    *head = block;
}

/* Takes block, whose links are known to be NULL or in an arena, out of the free list of order. */
static void unlink_block(Cons32Buddy *heap, Block *block, uint32_t order)
{
    if (block->prev != NULL) {
        block->prev->next = block->next;
    } else {
        heap->free_blocks[order - MIN_ORDER] = block->next;
    }
    if (block->next != NULL) {
        block->next->prev = block->prev;
    }
}

enum { ROOTS_ADD, ROOTS_CHECK, ROOTS_TAKE };

/* Visits each root of arena slot: ROOTS_ADD marks it free and frees it, ROOTS_CHECK returns 0
 * when its links cannot be written through, and ROOTS_TAKE unlinks it. */
static int each_root(Cons32Buddy *heap, uint32_t slot, int action)
{
    const Cons32BuddyArena *arena = &heap->arenas[slot];
    uint32_t at = buddy_roots(arena);
    uint32_t remaining = arena->pages - arena->table;

    while (remaining > 0) {
        uint32_t pages = root_pages(remaining);
        uint32_t order = root_order(pages);

        if (action == ROOTS_ADD) {
            *buddy_entry(arena, at) = (uint8_t)order;
            push(heap, (Block *)at, order);
        } else if (action == ROOTS_CHECK && !links_ok(heap, (Block *)at)) {
            return 0;
        } else if (action == ROOTS_TAKE) {
            unlink_block(heap, (Block *)at, order);
        }
        at += pages * PAGE_BYTES;
        remaining -= pages;
    }
    return 1;
}

/* Clears the table of arena slot and frees its roots, onto heads known to be NULL or in an
 * arena. */
void buddy_add_roots(Cons32Buddy *heap, uint32_t slot)
{
    const Cons32BuddyArena *arena = &heap->arenas[slot];

    memset((void *)arena->base, 0, (arena->pages - arena->table) * (PAGE_BYTES >> MIN_ORDER));
    each_root(heap, slot, ROOTS_ADD);
}

/* Unlinks the roots of arena slot, whose blocks are all free and so merged into its roots. Returns
 * 0, changing nothing, when a root's links cannot be written through. */
int buddy_take_roots(Cons32Buddy *heap, uint32_t slot)
{
    if (!each_root(heap, slot, ROOTS_CHECK)) {
        return 0;
    }
    each_root(heap, slot, ROOTS_TAKE);
    return 1;
}

/* Takes the smallest free block of order or above, splits it down to order, marks it live and
 * counts it in its arena. NULL when none is free, or with *bad set, changing nothing, when the
 * head taken is no free block of an arena or its links cannot be written through. The lists it
 * splits onto are empty, as no smaller block was free. */
Block *buddy_take_block(Cons32Buddy *heap, uint32_t order, int *bad)
{
    uint32_t k = order;
    uint32_t slot;
    Cons32BuddyArena *arena;
    Block *block;

    *bad = 0;
    while (k <= MAX_ORDER && heap->free_blocks[k - MIN_ORDER] == NULL) {
        k++;
    }
    if (k > MAX_ORDER) {
        return NULL;
    }
    block = (Block *)heap->free_blocks[k - MIN_ORDER];
    slot = buddy_slot_of(heap, (uint32_t)block);
    if (slot == NO_SLOT) {
        *bad = 1;
        return NULL;
    }
    arena = &heap->arenas[slot];
    if (*buddy_entry(arena, (uint32_t)block) != k || !buddy_fits(arena, (uint32_t)block, k) ||
        !links_ok(heap, block)) {
        *bad = 1;
        return NULL;
    }
    unlink_block(heap, block, k);
    while (k > order) {
        uint32_t upper;

        k--;
        upper = (uint32_t)block + (1u << k);
        *buddy_entry(arena, upper) = (uint8_t)k;
        push(heap, (Block *)upper, k);
    }
    *buddy_entry(arena, (uint32_t)block) = (uint8_t)(order | LIVE);
    arena->used += 1u << order;
    return block;
}

/* Merges the block of order at *address in arena with its free buddies up to its root, and returns
 * the order reached, with *address its base. Without apply it only checks, returning 0 when a
 * buddy's links cannot be written through; with apply it unlinks each buddy and clears the entry
 * of the upper one of each pair. */
static uint32_t walk_merge(Cons32Buddy *heap, const Cons32BuddyArena *arena, uint32_t *address,
                           uint32_t order, int apply)
{
    uint32_t top;
    uint32_t root = find_root(arena, *address, &top);

    while (order < top) {
        uint32_t other = root + ((*address - root) ^ (1u << order));

        if (*buddy_entry(arena, other) != order) {
            break;
        }
        if (!apply && !links_ok(heap, (Block *)other)) {
            return 0;
        }
        if (apply) {
            unlink_block(heap, (Block *)other, order);
            *buddy_entry(arena, other > *address ? other : *address) = 0;
        }
        *address = other < *address ? other : *address;
        order++;
    }
    return order;
}

/* Returns the live block of order at address in arena slot to the free lists, merged with its
 * free buddies up to its root. The entry of each buddy merged into a lower one becomes 0, so a
 * second free of the block finds no live entry. Returns 0, changing nothing, when a link it would
 * write through is not NULL or in an arena. */
int buddy_merge(Cons32Buddy *heap, uint32_t address, uint32_t slot, uint32_t order)
{
    const Cons32BuddyArena *arena = &heap->arenas[slot];
    uint32_t base = address;
    uint32_t reached = walk_merge(heap, arena, &base, order, 0);

    if (reached == 0 || !link_ok(heap, heap->free_blocks[reached - MIN_ORDER])) {
        return 0;
    }
    walk_merge(heap, arena, &address, order, 1);
    *buddy_entry(arena, address) = (uint8_t)reached;
    push(heap, (Block *)address, reached);
    return 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
