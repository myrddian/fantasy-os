#include "buddy.h"

#include <stdlib.h>
#include <string.h>

/* A binary buddy heap over runs of pages (spec/abi/kernel-v2.md#task-heaps, ADR 0016): its arenas
 * and the cons32_buddy_ calls. buddy_blocks.c owns the blocks, roots and free lists.
 *
 * An allocation takes the smallest free block that fits its size and the 8-byte header, split in
 * halves down to the order it needs. A freed block merges with its buddy while that is free and
 * of the same order, up to the root. When nothing fits, the heap grows by an arena twice the size
 * of the one before, from 16 pages up to 256, the number of grown arenas held setting the size. A
 * request over 512 KiB is a run of exactly its pages, with no header, found by its base. An arena
 * other than the first goes back through give once its last block is freed.
 *
 * Misuse is seen where the heap's own state would be harmed: freeing or resizing a pointer that is
 * neither a live block nor a large run, a second free, or free lists whose links leave the
 * arenas. It changes nothing and is reported through bad, which may not return. Use after free and
 * writes past a block corrupt only the heap's memory, and are not seen. */

#define LARGE_LIMIT 0x80000u /* 512 KiB: a larger request gets its own run */
#define GROW_FIRST_PAGES 16u
#define GROW_DOUBLINGS 4u /* 16 pages doubled 4 times is the largest arena, 256 pages */

void buddy_misuse(Cons32Buddy *heap)
{
    if (heap->bad != NULL) {
        heap->bad();
    }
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
    heap->bad = NULL;
    if (pages != 0) {
        heap->arenas[0].base = (uint32_t)base;
        heap->arenas[0].pages = pages;
        buddy_add_roots(heap, 0);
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
    buddy_add_roots(heap, slot);
    heap->grown++;
    return 1;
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
    block = buddy_take_block(heap, order);
    if (block == NULL && grow_arena(heap, order)) {
        block = buddy_take_block(heap, order);
    }
    return block == NULL ? NULL : (char *)block + HEADER;
}

/* The slot of the large run at ptr, or 0 when ptr is none. */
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

/* The slot of the arena that holds the live block whose payload is at ptr, or NO_SLOT: the block
 * lies in an arena, its tag is an order in use that its root can hold, it sits at a multiple of
 * its size in that root, and the arena counts at least its bytes in use. */
static uint32_t live_slot(const Cons32Buddy *heap, const void *ptr)
{
    uint32_t address = (uint32_t)ptr - HEADER;
    uint32_t slot = buddy_slot_of(heap, address);
    uint32_t order;
    uint32_t top;
    uint32_t root;

    if (slot == NO_SLOT) {
        return NO_SLOT;
    }
    order = ((const Block *)address)->tag;
    root = buddy_find_root(&heap->arenas[slot], address, &top);
    if (order < MIN_ORDER || order > top || (address - root) % (1u << order) != 0 ||
        heap->arenas[slot].used < (1u << order)) {
        return NO_SLOT;
    }
    return slot;
}

/* Gives back the run in slot, whose blocks are all free. */
static void release(Cons32Buddy *heap, uint32_t slot)
{
    Cons32BuddyArena *arena = &heap->arenas[slot];

    if (arena->large) {
        heap->large--;
    } else if (buddy_take_roots(heap, slot)) {
        heap->grown--;
    } else {
        return;
    }
    if (heap->give != NULL) {
        heap->give(arena->base);
    }
    memset(arena, 0, sizeof *arena);
}

void cons32_buddy_free(Cons32Buddy *heap, void *ptr)
{
    Block *block;
    uint32_t slot;

    if (ptr == NULL) {
        return;
    }
    slot = large_slot(heap, ptr);
    if (slot != 0) {
        release(heap, slot);
        return;
    }
    slot = live_slot(heap, ptr);
    if (slot == NO_SLOT) {
        buddy_misuse(heap);
        return;
    }
    block = (Block *)((char *)ptr - HEADER);
    heap->arenas[slot].used -= 1u << block->tag;
    buddy_merge(heap, block, slot);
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
    } else if (live_slot(heap, ptr) != NO_SLOT) {
        have = (1u << ((Block *)((char *)ptr - HEADER))->tag) - HEADER;
    } else {
        buddy_misuse(heap);
        return NULL;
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
