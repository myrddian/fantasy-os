#include <stdlib.h>
#include <string.h>

#include "cons32.h"

/* First-fit allocator with immediate coalescing, on the heap [start, end). Every block starts
 * with an 8-byte header and a payload that is a multiple of 8, so payloads are 8-aligned.
 *
 *   size: the whole block in bytes, header included, with bit 0 set while it is in use
 *   prev: the whole size of the block below it, or 0 for the first block
 *
 * Blocks tile [start, top). Memory from top to end has never been handed out. Allocation walks
 * the blocks from the start and takes the first free one that fits, splitting off a remainder of
 * at least 16 bytes. A fit that fails first tries to grow a free last block into the untouched
 * memory, then cuts a new block at top. A free joins both of its free neighbours, and a free
 * block that reaches top returns to the untouched memory. There are no size classes, so an
 * allocation costs a walk over every block below the first fit.
 *
 * Misuse is not detected: freeing a pointer that was not returned by this allocator, freeing
 * twice (the first free may have merged the block into a neighbour, so the second one changes
 * sizes that now belong to another block), or using a block after free is undefined and
 * corrupts the heap. */

typedef struct Block {
    uint32_t size;
    uint32_t prev;
} Block;

#define HEADER 8u
#define MIN_BLOCK 16u
#define IN_USE 1u

static char *heap_start;
static char *heap_top;
static char *heap_end;
static char *search_start; /* no block below this address is free */
static Block *last_block;  /* the block that ends at heap_top, or NULL */

static uint32_t block_size(const Block *b)
{
    return b->size & ~IN_USE;
}

static Block *block_next(Block *b)
{
    return (Block *)((char *)b + block_size(b));
}

static Block *block_prev(Block *b)
{
    return b->prev == 0 ? NULL : (Block *)((char *)b - b->prev);
}

void cons32_heap_init(void *start, void *end)
{
    heap_start = (char *)(((uintptr_t)start + 7u) & ~7u);
    heap_top = heap_start;
    search_start = heap_start;
    last_block = NULL;
    heap_end = (char *)end;
}

/* Sets the size of a block and the prev field of the block above it, when there is one. */
static void set_block(Block *b, uint32_t size, uint32_t flag)
{
    b->size = size | flag;
    if ((char *)b + size < heap_top) {
        block_next(b)->prev = size;
    }
}

/* Marks the first part of a free block as used, and frees the remainder as a separate block. */
static void take(Block *b, uint32_t need)
{
    uint32_t total = block_size(b);

    if (total - need >= MIN_BLOCK) {
        Block *rest = (Block *)((char *)b + need);

        rest->prev = need;
        set_block(rest, total - need, 0);
        set_block(b, need, IN_USE);
    } else {
        b->size = total | IN_USE;
    }
}

/* First fit from search_start, below which no block is free. The walk is written out without
 * helper calls, because the compiler does not inline and a call costs about 70 clocks. While
 * every block passed so far is in use, search_start moves up past it. */
static Block *find_fit(uint32_t need)
{
    char *p = search_start;
    int all_used = 1;
    uint32_t size;

    while (p < heap_top) {
        size = ((Block *)p)->size;
        if ((size & IN_USE) == 0) {
            if (size >= need) {
                return (Block *)p;
            }
            all_used = 0;
        } else if (all_used) {
            search_start = p + (size & ~IN_USE);
        }
        p += size & ~IN_USE;
    }
    return NULL;
}

/* A new block, or a free last block grown, out of the untouched memory. */
static Block *extend(uint32_t need)
{
    Block *last = last_block;
    uint32_t grow = need;
    Block *b;

    if (last != NULL && (last->size & IN_USE) == 0) {
        grow = need - block_size(last);
    }
    if ((uint32_t)(heap_end - heap_top) < grow) {
        return NULL;
    }
    if (grow != need) {
        heap_top += grow;
        last->size += grow;
        return last;
    }
    b = (Block *)heap_top;
    b->prev = last == NULL ? 0 : block_size(last);
    b->size = need;
    heap_top += need;
    last_block = b;
    return b;
}

/* The block size for a payload, or 0 when no heap could hold it. */
static uint32_t block_need(size_t size)
{
    uint32_t need;

    if (size > (size_t)(heap_end - heap_start)) {
        return 0;
    }
    need = (((uint32_t)size + 7u) & ~7u) + HEADER;
    return need < MIN_BLOCK ? MIN_BLOCK : need;
}

void *malloc(size_t size)
{
    uint32_t need = block_need(size);
    Block *b;

    if (heap_start == NULL || need == 0) {
        return NULL;
    }
    b = find_fit(need);
    if (b == NULL) {
        b = extend(need);
    }
    if (b == NULL) {
        return NULL;
    }
    take(b, need);
    return (char *)b + HEADER;
}

void free(void *ptr)
{
    Block *b;
    Block *other;

    if (ptr == NULL) {
        return;
    }
    b = (Block *)((char *)ptr - HEADER);
    b->size &= ~IN_USE;
    other = block_prev(b);
    if (other != NULL && (other->size & IN_USE) == 0) {
        other->size += block_size(b);
        b = other;
    }
    other = block_next(b);
    if ((char *)other < heap_top && (other->size & IN_USE) == 0) {
        b->size += block_size(other);
    }
    if ((char *)b < search_start) {
        search_start = (char *)b;
    }
    if ((char *)b + block_size(b) == heap_top) {
        last_block = block_prev(b);
        heap_top = (char *)b;
    } else {
        set_block(b, block_size(b), 0);
    }
}

void *calloc(size_t count, size_t size)
{
    void *p;

    if (size != 0 && count > 0xFFFFFFFFu / size) {
        return NULL;
    }
    p = malloc(count * size);
    if (p != NULL) {
        memset(p, 0, count * size);
    }
    return p;
}

void *realloc(void *ptr, size_t size)
{
    Block *b;
    void *fresh;
    uint32_t have;

    if (ptr == NULL) {
        return malloc(size);
    }
    if (size == 0) {
        free(ptr);
        return NULL;
    }
    b = (Block *)((char *)ptr - HEADER);
    have = block_size(b) - HEADER;
    if (size <= have) {
        return ptr;
    }
    fresh = malloc(size);
    if (fresh != NULL) {
        memcpy(fresh, ptr, have);
        free(ptr);
    }
    return fresh;
}
