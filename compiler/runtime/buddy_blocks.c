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
 * block's first 8 bytes link it into the list of its order. */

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
    uint32_t pages = MAX_ROOT_PAGES;

    while (pages > remaining) {
        pages >>= 1;
    }
    return pages;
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

/* Puts block, a free block of order, at the head of the free list of order. */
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

/* Takes block out of the free list of order. */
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

/* Clears the table of arena slot, then marks each of its roots free and frees it, or with take
 * set unlinks each, as the arena goes back. */
static void walk_roots(Cons32Buddy *heap, uint32_t slot, int take)
{
    const Cons32BuddyArena *arena = &heap->arenas[slot];
    uint32_t at = buddy_roots(arena);
    uint32_t remaining = arena->pages - arena->table;

    if (!take) {
        memset((void *)arena->base, 0, remaining * (PAGE_BYTES >> MIN_ORDER));
    }
    while (remaining > 0) {
        uint32_t pages = root_pages(remaining);
        uint32_t order = root_order(pages);

        if (take) {
            unlink_block(heap, (Block *)at, order);
        } else {
            *buddy_entry(arena, at) = (uint8_t)order;
            push(heap, (Block *)at, order);
        }
        at += pages * PAGE_BYTES;
        remaining -= pages;
    }
}

void buddy_add_roots(Cons32Buddy *heap, uint32_t slot)
{
    walk_roots(heap, slot, 0);
}

/* Unlinks the roots of arena slot, whose blocks are all free and so merged into its roots. */
void buddy_take_roots(Cons32Buddy *heap, uint32_t slot)
{
    walk_roots(heap, slot, 1);
}

/* Takes the smallest free block of order or above, splits it down to order, marks it live and
 * counts it in its arena. NULL when none is free. */
Block *buddy_take_block(Cons32Buddy *heap, uint32_t order)
{
    uint32_t k = order;
    Cons32BuddyArena *arena;
    Block *block;

    while (k <= MAX_ORDER && heap->free_blocks[k - MIN_ORDER] == NULL) {
        k++;
    }
    if (k > MAX_ORDER) {
        return NULL;
    }
    block = (Block *)heap->free_blocks[k - MIN_ORDER];
    arena = &heap->arenas[buddy_slot_of(heap, (uint32_t)block)];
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

/* Returns the live block at address in arena slot to the free lists, merged with its free buddies
 * up to its root. The entry of each buddy merged into a lower one becomes 0, so a second free of
 * the block finds no live entry. */
void buddy_merge(Cons32Buddy *heap, uint32_t address, uint32_t slot)
{
    const Cons32BuddyArena *arena = &heap->arenas[slot];
    uint32_t order = *buddy_entry(arena, address) & ~LIVE;
    uint32_t top;
    uint32_t root = find_root(arena, address, &top);

    while (order < top) {
        uint32_t other = root + ((address - root) ^ (1u << order));

        if (*buddy_entry(arena, other) != order) {
            break;
        }
        unlink_block(heap, (Block *)other, order);
        *buddy_entry(arena, other > address ? other : address) = 0;
        address = other < address ? other : address;
        order++;
    }
    *buddy_entry(arena, address) = (uint8_t)order;
    push(heap, (Block *)address, order);
}
