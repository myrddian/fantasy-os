/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include <stdlib.h>
#include <string.h>

#include "cons32.h"

/* First-fit allocator with immediate coalescing, on a heap [start, end). Every block starts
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

/* Every heap's state is a Cons32Heap (cons32.h), so one allocator serves any number of heaps:
 * the program's own heap, which malloc and the other standard calls use, and the kernel's task
 * heaps. In a heap, search_start is an address below which no block is free, and last_block
 * the block that ends at top, or NULL. */
static Cons32Heap program_heap;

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

void cons32_heap_create(Cons32Heap *heap, void *start, void *end)
{
    heap->start = (char *)(((uintptr_t)start + 7u) & ~7u);
    heap->top = heap->start;
    heap->end = (char *)end;
    heap->search_start = heap->start;
    heap->last_block = NULL;
}

void cons32_heap_init(void *start, void *end)
{
    cons32_heap_create(&program_heap, start, end);
}

/* Sets the size of a block and the prev field of the block above it, when there is one. */
static void set_block(Cons32Heap *heap, Block *b, uint32_t size, uint32_t flag)
{
    b->size = size | flag;
    if ((char *)b + size < heap->top) {
        block_next(b)->prev = size;
    }
}

/* Marks the first part of a free block as used, and frees the remainder as a separate block. */
static void take(Cons32Heap *heap, Block *b, uint32_t need)
{
    uint32_t total = block_size(b);

    if (total - need >= MIN_BLOCK) {
        Block *rest = (Block *)((char *)b + need);

        rest->prev = need;
        set_block(heap, rest, total - need, 0);
        set_block(heap, b, need, IN_USE);
    } else {
        b->size = total | IN_USE;
    }
}

/* First fit from search_start, below which no block is free. The walk is written out without
 * helper calls, because the compiler does not inline and a call costs about 70 clocks. While
 * every block passed so far is in use, search_start moves up past it. */
static Block *find_fit(Cons32Heap *heap, uint32_t need)
{
    char *p = heap->search_start;
    char *top = heap->top;
    int all_used = 1;
    uint32_t size;

    while (p < top) {
        size = ((Block *)p)->size;
        if ((size & IN_USE) == 0) {
            if (size >= need) {
                return (Block *)p;
            }
            all_used = 0;
        } else if (all_used) {
            heap->search_start = p + (size & ~IN_USE);
        }
        p += size & ~IN_USE;
    }
    return NULL;
}

/* A new block, or a free last block grown, out of the untouched memory. */
static Block *extend(Cons32Heap *heap, uint32_t need)
{
    Block *last = (Block *)heap->last_block;
    uint32_t grow = need;
    Block *b;

    if (last != NULL && (last->size & IN_USE) == 0) {
        grow = need - block_size(last);
    }
    if ((uint32_t)(heap->end - heap->top) < grow) {
        return NULL;
    }
    if (grow != need) {
        heap->top += grow;
        last->size += grow;
        return last;
    }
    b = (Block *)heap->top;
    b->prev = last == NULL ? 0 : block_size(last);
    b->size = need;
    heap->top += need;
    heap->last_block = b;
    return b;
}

/* The block size for a payload, or 0 when no heap could hold it. */
static uint32_t block_need(const Cons32Heap *heap, size_t size)
{
    uint32_t need;

    if (size > (size_t)(heap->end - heap->start)) {
        return 0;
    }
    need = (((uint32_t)size + 7u) & ~7u) + HEADER;
    return need < MIN_BLOCK ? MIN_BLOCK : need;
}

void *cons32_heap_alloc(Cons32Heap *heap, size_t size)
{
    uint32_t need = block_need(heap, size);
    Block *b;

    if (heap->start == NULL || need == 0) {
        return NULL;
    }
    b = find_fit(heap, need);
    if (b == NULL) {
        b = extend(heap, need);
    }
    if (b == NULL) {
        return NULL;
    }
    take(heap, b, need);
    return (char *)b + HEADER;
}

void cons32_heap_free(Cons32Heap *heap, void *ptr)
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
    if ((char *)other < heap->top && (other->size & IN_USE) == 0) {
        b->size += block_size(other);
    }
    if ((char *)b < heap->search_start) {
        heap->search_start = (char *)b;
    }
    if ((char *)b + block_size(b) == heap->top) {
        heap->last_block = block_prev(b);
        heap->top = (char *)b;
    } else {
        set_block(heap, b, block_size(b), 0);
    }
}

void *cons32_heap_calloc(Cons32Heap *heap, size_t count, size_t size)
{
    void *p;

    if (size != 0 && count > 0xFFFFFFFFu / size) {
        return NULL;
    }
    p = cons32_heap_alloc(heap, count * size);
    if (p != NULL) {
        memset(p, 0, count * size);
    }
    return p;
}

void *cons32_heap_realloc(Cons32Heap *heap, void *ptr, size_t size)
{
    Block *b;
    void *fresh;
    uint32_t have;

    if (ptr == NULL) {
        return cons32_heap_alloc(heap, size);
    }
    if (size == 0) {
        cons32_heap_free(heap, ptr);
        return NULL;
    }
    b = (Block *)((char *)ptr - HEADER);
    have = block_size(b) - HEADER;
    if (size <= have) {
        return ptr;
    }
    fresh = cons32_heap_alloc(heap, size);
    if (fresh != NULL) {
        memcpy(fresh, ptr, have);
        cons32_heap_free(heap, ptr);
    }
    return fresh;
}

/* The walk covers [start, top), where the blocks tile the heap. */
void cons32_heap_usage(const Cons32Heap *heap, uint32_t *total, uint32_t *used)
{
    const char *p;
    uint32_t in_use = 0;

    if (heap == NULL) {
        heap = &program_heap;
    }
    for (p = heap->start; p < heap->top; p += block_size((const Block *)p)) {
        if ((((const Block *)p)->size & IN_USE) != 0) {
            in_use += block_size((const Block *)p);
        }
    }
    *total = (uint32_t)(heap->end - heap->start);
    *used = in_use;
}

/* The standard calls, on the program's own heap. */

void *malloc(size_t size)
{
    return cons32_heap_alloc(&program_heap, size);
}

void free(void *ptr)
{
    cons32_heap_free(&program_heap, ptr);
}

void *calloc(size_t count, size_t size)
{
    return cons32_heap_calloc(&program_heap, count, size);
}

void *realloc(void *ptr, size_t size)
{
    return cons32_heap_realloc(&program_heap, ptr, size);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
