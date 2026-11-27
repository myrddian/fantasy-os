#include "buddy.h"

#include <stddef.h>

/* The buddy heap's blocks, roots and free lists (spec/abi/kernel-v2.md#task-heaps). buddy.c owns
 * the arenas and the calls.
 *
 * Each arena is split from its base into power-of-two roots, largest first, so a 768-page arena
 * is a 512-page root and then a 256-page root. A block is 2^order bytes, order 4 (16 bytes) up to
 * its root's, at an offset from its root's base that is a multiple of its size, so a root needs
 * no alignment beyond 8 bytes. A free block's payload links it into the list of its order.
 *
 * The heap's memory belongs to its program, which can write anything there, while the heap's
 * state may belong to someone else, as a task heap's belongs to the kernel. So no address read
 * from the heap's memory is used until it is known to lie in one of the heap's arenas, and every
 * write lands in an arena or in the state. A link that fails the check is misuse. */

/* The slot of the arena, not a large run, in which a block can start at address, or NO_SLOT. */
uint32_t buddy_slot_of(const Cons32Buddy *heap, uint32_t address)
{
    uint32_t slot;

    for (slot = 0; slot < heap->slots; slot++) {
        const Cons32BuddyArena *arena = &heap->arenas[slot];
        uint32_t offset = address - arena->base;

        if (arena->pages != 0 && !arena->large && address >= arena->base &&
            offset <= arena->pages * PAGE_BYTES - MIN_BLOCK && offset % MIN_BLOCK == 0) {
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

/* The base and order of the root of arena that holds address, which lies in the arena. */
uint32_t buddy_find_root(const Cons32BuddyArena *arena, uint32_t address, uint32_t *order)
{
    uint32_t at = arena->base;
    uint32_t remaining = arena->pages;
    uint32_t pages = root_pages(remaining);

    while (address >= at + pages * PAGE_BYTES) {
        at += pages * PAGE_BYTES;
        remaining -= pages;
        pages = root_pages(remaining);
    }
    *order = root_order(pages);
    return at;
}

/* Puts block, which lies in an arena, at the head of the free list of order. */
static void push(Cons32Buddy *heap, Block *block, uint32_t order)
{
    Block **head = (Block **)&heap->free_blocks[order - MIN_ORDER];

    block->tag = order | FREE;
    block->spare = 0;
    block->next = *head;
    block->prev = NULL;
    if (*head != NULL) {
        (*head)->prev = block;
    }
    *head = block;
}

/* Takes block out of the free list of order. Returns 0, changing nothing, when its links do not
 * hold: a link outside the arenas, or no prev while it is not the head. */
static int unlink_block(Cons32Buddy *heap, Block *block, uint32_t order)
{
    Block **head = (Block **)&heap->free_blocks[order - MIN_ORDER];
    Block *next = block->next;
    Block *prev = block->prev;

    if ((next != NULL && buddy_slot_of(heap, (uint32_t)next) == NO_SLOT) ||
        (prev != NULL && buddy_slot_of(heap, (uint32_t)prev) == NO_SLOT) ||
        (prev == NULL && *head != block)) {
        buddy_misuse(heap);
        return 0;
    }
    if (prev != NULL) {
        prev->next = next;
    } else {
        *head = next;
    }
    if (next != NULL) {
        next->prev = prev;
    }
    return 1;
}

/* Frees each root of arena slot, or with take set unlinks each, which must then be free whole.
 * Returns 0 when a root is not. */
static int walk_roots(Cons32Buddy *heap, uint32_t slot, int take)
{
    const Cons32BuddyArena *arena = &heap->arenas[slot];
    uint32_t at = arena->base;
    uint32_t remaining = arena->pages;

    while (remaining > 0) {
        uint32_t pages = root_pages(remaining);
        uint32_t order = root_order(pages);

        if (!take) {
            push(heap, (Block *)at, order);
        } else if (((Block *)at)->tag != (order | FREE) || !unlink_block(heap, (Block *)at, order)) {
            return 0;
        }
        at += pages * PAGE_BYTES;
        remaining -= pages;
    }
    return 1;
}

void buddy_add_roots(Cons32Buddy *heap, uint32_t slot)
{
    walk_roots(heap, slot, 0);
}

int buddy_take_roots(Cons32Buddy *heap, uint32_t slot)
{
    return walk_roots(heap, slot, 1);
}

/* Takes the smallest free block of order or above, splits it down to order and counts it in its
 * arena. NULL when none is free, or when the free lists do not hold. */
Block *buddy_take_block(Cons32Buddy *heap, uint32_t order)
{
    uint32_t k = order;
    uint32_t slot;
    Block *block;

    while (k <= MAX_ORDER && heap->free_blocks[k - MIN_ORDER] == NULL) {
        k++;
    }
    if (k > MAX_ORDER) {
        return NULL;
    }
    block = (Block *)heap->free_blocks[k - MIN_ORDER];
    slot = buddy_slot_of(heap, (uint32_t)block);
    if (slot == NO_SLOT || !unlink_block(heap, block, k)) {
        return NULL;
    }
    while (k > order) {
        k--;
        push(heap, (Block *)((char *)block + (1u << k)), k);
    }
    block->tag = order;
    block->spare = 0;
    heap->arenas[slot].used += 1u << order;
    return block;
}

/* Returns block, a live block of arena slot, to the free lists, merged with its free buddies. Its
 * own header is marked free first, so a second free of it is seen even once it has merged. */
void buddy_merge(Cons32Buddy *heap, Block *block, uint32_t slot)
{
    uint32_t order = block->tag;
    uint32_t address = (uint32_t)block;
    uint32_t top;
    uint32_t root = buddy_find_root(&heap->arenas[slot], address, &top);

    block->tag = order | FREE;
    while (order < top) {
        uint32_t other = root + ((address - root) ^ (1u << order));

        if (((Block *)other)->tag != (order | FREE)) {
            break;
        }
        if (!unlink_block(heap, (Block *)other, order)) {
            return;
        }
        if (other < address) {
            address = other;
        }
        order++;
    }
    push(heap, (Block *)address, order);
}
