#include <stdlib.h>
#include <string.h>

#include "cons32.h"

/* A binary buddy heap over runs of pages (spec/abi/kernel-v2.md#task-heaps, ADR 0016).
 *
 * Each run is an arena, split from its base into power-of-two roots, largest first, so a
 * 768-page arena is a 512-page root and then a 256-page root. A block is 2^order bytes, order 4
 * (16 bytes) up to its root's, and starts with an 8-byte header:
 *
 *   tag:   the order, with FREE set while the block is free
 *   arena: the slot of the arena that holds it
 *
 * A free block's payload links it into the list of its order. Block addresses are offsets from
 * the root's base, so a root needs no alignment beyond 8 bytes, and every payload is 8-aligned.
 * An allocation takes the smallest free block that fits and splits it in halves down to the order
 * it needs. A freed block merges with its buddy while that is free and of the same order, up to
 * the root. When nothing fits, the heap grows by an arena twice the size of the one before, from
 * 16 pages up to 256, the number of arenas held setting the size. A request over 512 KiB is a run
 * of exactly its pages, with no header, found by its base. An arena other than the first goes
 * back through give once its last block is freed.
 *
 * Misuse is not detected: freeing a pointer the heap did not return, freeing twice or using a
 * block after free corrupts the heap. */

typedef struct Block {
    uint32_t tag;
    uint32_t arena;
    struct Block *next; /* while free */
    struct Block *prev;
} Block;

#define HEADER 8u
#define FREE 0x100u
#define MIN_ORDER 4u
#define MAX_ORDER (MIN_ORDER + CONS32_BUDDY_ORDERS - 1u)
#define PAGE_ORDER 12u
#define PAGE_BYTES (1u << PAGE_ORDER)
#define MAX_ROOT_PAGES (1u << (MAX_ORDER - PAGE_ORDER))
#define LARGE_LIMIT 0x80000u /* 512 KiB: a larger request gets its own run */
#define GROW_FIRST_PAGES 16u
#define GROW_DOUBLINGS 4u /* 16 pages doubled 4 times is the largest arena, 256 pages */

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

static void push(Cons32Buddy *heap, Block *block, uint32_t order, uint32_t arena)
{
    Block **head = (Block **)&heap->free_blocks[order - MIN_ORDER];

    block->tag = order | FREE;
    block->arena = arena;
    block->next = *head;
    block->prev = NULL;
    if (*head != NULL) {
        (*head)->prev = block;
    }
    *head = block;
}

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

/* Frees each root of arena slot, or with take set unlinks each, which must then be free whole. */
static void walk_roots(Cons32Buddy *heap, uint32_t slot, int take)
{
    const Cons32BuddyArena *arena = &heap->arenas[slot];
    uint32_t at = arena->base;
    uint32_t remaining = arena->pages;

    while (remaining > 0) {
        uint32_t pages = root_pages(remaining);

        if (take) {
            unlink_block(heap, (Block *)at, root_order(pages));
        } else {
            push(heap, (Block *)at, root_order(pages), slot);
        }
        at += pages * PAGE_BYTES;
        remaining -= pages;
    }
}

/* The base and order of the root of arena that holds address. */
static uint32_t find_root(const Cons32BuddyArena *arena, uint32_t address, uint32_t *order)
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

void cons32_buddy_create(Cons32Buddy *heap, void *base, uint32_t pages, Cons32BuddyGrow grow,
                         Cons32BuddyGive give)
{
    memset(heap->free_blocks, 0, sizeof heap->free_blocks);
    memset(&heap->arenas[0], 0, sizeof heap->arenas[0]);
    heap->slots = 1;
    heap->grown = 0;
    heap->large = 0;
    heap->grow = grow;
    heap->give = give;
    if (pages != 0) {
        heap->arenas[0].base = (uint32_t)base;
        heap->arenas[0].pages = pages;
        walk_roots(heap, 0, 0);
    }
}

/* An empty arena slot other than the first, below slots or the next one, or 0 when every one is
 * in use. */
static uint32_t empty_slot(const Cons32Buddy *heap)
{
    uint32_t slot;

    for (slot = 1; slot < heap->slots; slot++) {
        if (heap->arenas[slot].pages == 0) {
            return slot;
        }
    }
    return slot < CONS32_BUDDY_ARENAS ? slot : 0;
}

/* Takes a run of pages from grow into an empty slot and returns the slot, or 0 for none. */
static uint32_t take_run(Cons32Buddy *heap, uint32_t pages, uint32_t large)
{
    uint32_t slot = empty_slot(heap);
    uint32_t base;

    if (heap->grow == NULL || slot == 0) {
        return 0;
    }
    base = heap->grow(pages);
    if (base == 0) {
        return 0;
    }
    heap->arenas[slot].base = base;
    heap->arenas[slot].pages = pages;
    heap->arenas[slot].used = large ? pages * PAGE_BYTES : 0;
    heap->arenas[slot].large = large;
    if (slot == heap->slots) {
        heap->slots++;
    }
    return slot;
}

/* A new arena that holds a block of order: the next size in the doubling, or larger. */
static int grow_arena(Cons32Buddy *heap, uint32_t order)
{
    uint32_t pages = GROW_FIRST_PAGES << GROW_DOUBLINGS;
    uint32_t need = order > PAGE_ORDER ? 1u << (order - PAGE_ORDER) : 1u;
    uint32_t slot;

    if (heap->grown < GROW_DOUBLINGS) {
        pages = GROW_FIRST_PAGES << heap->grown;
    }
    slot = take_run(heap, need > pages ? need : pages, 0);
    if (slot == 0) {
        return 0;
    }
    walk_roots(heap, slot, 0);
    heap->grown++;
    return 1;
}

/* Takes the smallest free block of order or above and splits it down to order. */
static Block *take_block(Cons32Buddy *heap, uint32_t order)
{
    uint32_t k = order;
    Block *block;

    while (k <= MAX_ORDER && heap->free_blocks[k - MIN_ORDER] == NULL) {
        k++;
    }
    if (k > MAX_ORDER) {
        return NULL;
    }
    block = (Block *)heap->free_blocks[k - MIN_ORDER];
    unlink_block(heap, block, k);
    while (k > order) {
        k--;
        push(heap, (Block *)((char *)block + (1u << k)), k, block->arena);
    }
    block->tag = order;
    heap->arenas[block->arena].used += 1u << order;
    return block;
}

static void *alloc_large(Cons32Buddy *heap, size_t size)
{
    uint32_t pages = (uint32_t)size / PAGE_BYTES + ((uint32_t)size % PAGE_BYTES != 0);
    uint32_t slot = take_run(heap, pages, 1);

    if (slot == 0) {
        return NULL;
    }
    heap->large++;
    return (void *)heap->arenas[slot].base;
}

void *cons32_buddy_alloc(Cons32Buddy *heap, size_t size)
{
    uint32_t order = MIN_ORDER;
    Block *block;

    if (size > LARGE_LIMIT) {
        return alloc_large(heap, size);
    }
    while ((1u << order) < (uint32_t)size + HEADER) {
        order++;
    }
    block = take_block(heap, order);
    if (block == NULL && grow_arena(heap, order)) {
        block = take_block(heap, order);
    }
    return block == NULL ? NULL : (char *)block + HEADER;
}

/* The slot of the large run at ptr, or 0 when ptr is a block. */
static uint32_t large_slot(const Cons32Buddy *heap, const void *ptr)
{
    uint32_t slot;

    for (slot = 1; heap->large != 0 && slot < heap->slots; slot++) {
        if (heap->arenas[slot].large && heap->arenas[slot].base == (uint32_t)ptr) {
            return slot;
        }
    }
    return 0;
}

/* Gives back the run in slot, whose blocks are all free. */
static void release(Cons32Buddy *heap, uint32_t slot)
{
    Cons32BuddyArena *arena = &heap->arenas[slot];

    if (arena->large) {
        heap->large--;
    } else {
        walk_roots(heap, slot, 1);
        heap->grown--;
    }
    if (heap->give != NULL) {
        heap->give(arena->base);
    }
    memset(arena, 0, sizeof *arena);
}

/* Returns block to the free lists, merged with its free buddies. */
static void merge(Cons32Buddy *heap, Block *block)
{
    uint32_t order = block->tag;
    uint32_t slot = block->arena;
    uint32_t address = (uint32_t)block;
    uint32_t top;
    uint32_t root = find_root(&heap->arenas[slot], address, &top);

    while (order < top) {
        uint32_t other = root + ((address - root) ^ (1u << order));

        if (((Block *)other)->tag != (order | FREE)) {
            break;
        }
        unlink_block(heap, (Block *)other, order);
        if (other < address) {
            address = other;
        }
        order++;
    }
    push(heap, (Block *)address, order, slot);
}

void cons32_buddy_free(Cons32Buddy *heap, void *ptr)
{
    uint32_t slot = large_slot(heap, ptr);
    Block *block;

    if (ptr == NULL) {
        return;
    }
    if (slot != 0) {
        release(heap, slot);
        return;
    }
    block = (Block *)((char *)ptr - HEADER);
    slot = block->arena;
    heap->arenas[slot].used -= 1u << block->tag;
    merge(heap, block);
    if (slot != 0 && heap->arenas[slot].used == 0) {
        release(heap, slot);
    }
}

void *cons32_buddy_calloc(Cons32Buddy *heap, size_t count, size_t size)
{
    void *p;

    if (size != 0 && count > 0xFFFFFFFFu / size) {
        return NULL;
    }
    p = cons32_buddy_alloc(heap, count * size);
    if (p != NULL) {
        memset(p, 0, count * size);
    }
    return p;
}

void *cons32_buddy_realloc(Cons32Buddy *heap, void *ptr, size_t size)
{
    uint32_t slot;
    uint32_t have;
    void *fresh;

    if (ptr == NULL) {
        return cons32_buddy_alloc(heap, size);
    }
    if (size == 0) {
        cons32_buddy_free(heap, ptr);
        return NULL;
    }
    slot = large_slot(heap, ptr);
    if (slot != 0) {
        have = heap->arenas[slot].pages * PAGE_BYTES;
    } else {
        have = (1u << ((Block *)((char *)ptr - HEADER))->tag) - HEADER;
    }
    if (size <= have) {
        return ptr;
    }
    fresh = cons32_buddy_alloc(heap, size);
    if (fresh != NULL) {
        memcpy(fresh, ptr, have);
        cons32_buddy_free(heap, ptr);
    }
    return fresh;
}

void cons32_buddy_usage(const Cons32Buddy *heap, uint32_t *total, uint32_t *used)
{
    uint32_t slot;

    *total = 0;
    *used = 0;
    for (slot = 0; slot < heap->slots; slot++) {
        *total += heap->arenas[slot].pages * PAGE_BYTES;
        *used += heap->arenas[slot].used;
    }
}
