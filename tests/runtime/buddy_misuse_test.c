/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <stdlib.h>
#include <string.h>

#include "buddy_test.h"

/* Misuse of the buddy heap (spec/abi/kernel-v2.md#task-heaps): a free or realloc of what is
 * neither a live block nor a large run is reported through the bad callback and changes nothing,
 * neither the heap's state nor its first arena, side table and free-list links included. */

#define ARENA_PAGES 16u

static Cons32Buddy saved_heap;
static char saved_arena[ARENA_PAGES * PAGE];

static void save(const char *first)
{
    memcpy(&saved_heap, &heap, sizeof heap);
    memcpy(saved_arena, first, sizeof saved_arena);
}

static int unchanged(const char *first)
{
    return memcmp(&saved_heap, &heap, sizeof heap) == 0 &&
           memcmp(saved_arena, first, sizeof saved_arena) == 0;
}

/* A second free of a large run, a forged pointer, one into the side table and one at a free
 * root. */
int misuse(void)
{
    char *first = fresh(ARENA_PAGES);
    char *big;

    heap.bad = &test_bad;
    bad_count = 0;
    big = cons32_buddy_alloc(&heap, LARGE);
    cons32_buddy_free(&heap, big);
    save(first);
    cons32_buddy_free(&heap, big);
    CHECK(bad_count == 1u && give_count == 1u && heap.large == 0 && unchanged(first));
    cons32_buddy_free(&heap, (void *)0x12345678u);
    cons32_buddy_free(&heap, first + 100);
    CHECK(cons32_buddy_realloc(&heap, first + PAGE, 10) == NULL);
    CHECK(bad_count == 4u && used_bytes() == 0 && unchanged(first));
    free(first);
    return 0;
}

/* A free in the middle of a live block, a second free of a block, and a second free of a block
 * that has merged with its buddy. */
int misuse_blocks(void)
{
    char *first = fresh(ARENA_PAGES);
    char *a;
    char *b;

    heap.bad = &test_bad;
    bad_count = 0;
    a = cons32_buddy_alloc(&heap, 20);
    b = cons32_buddy_alloc(&heap, 20);
    CHECK(a != NULL && b == a + 32);
    save(first);
    cons32_buddy_free(&heap, a + 16);
    CHECK(cons32_buddy_realloc(&heap, b + 16, 100) == NULL);
    CHECK(bad_count == 2u && used_bytes() == 64u && unchanged(first));
    cons32_buddy_free(&heap, a);
    save(first);
    cons32_buddy_free(&heap, a);
    CHECK(bad_count == 3u && used_bytes() == 32u && unchanged(first));
    cons32_buddy_free(&heap, b);
    save(first);
    cons32_buddy_free(&heap, b);
    cons32_buddy_free(&heap, a);
    CHECK(bad_count == 5u && used_bytes() == 0 && unchanged(first));
    free(first);
    return 0;
}

/* The side-table entry of the granule at p in the first arena of a fresh 16-page heap. */
static unsigned char *entry_of(char *first, const char *p)
{
    return (unsigned char *)first + (uint32_t)(p - (first + PAGE)) / 16u;
}

/* Free-list links that a stray write sent outside every arena: a head that an allocation would
 * take, one that a grown arena's roots would go onto, one that a freed block would merge onto,
 * and a free block's next. Each is misuse, and nothing is written or taken. */
int misuse_links(void)
{
    char *first = fresh(ARENA_PAGES);
    char *a;

    heap.bad = &test_bad;
    bad_count = 0;
    heap.free_blocks[0] = (void *)0x10u; /* order 4, which no block is on */
    save(first);
    CHECK(cons32_buddy_alloc(&heap, 16) == NULL && bad_count == 1u && unchanged(first));
    CHECK(cons32_buddy_alloc(&heap, 65536u) == NULL && bad_count == 2u && grow_count == 0);
    CHECK(unchanged(first));
    heap.free_blocks[0] = NULL;
    a = cons32_buddy_alloc(&heap, 20); /* from the 4 KiB root, with free buddies up to it */
    CHECK(a != NULL && heap.free_blocks[12u - 4u] == NULL);
    heap.free_blocks[12u - 4u] = (void *)0x10u;
    save(first);
    cons32_buddy_free(&heap, a);
    CHECK(bad_count == 3u && used_bytes() == 32u && unchanged(first));
    heap.free_blocks[12u - 4u] = NULL;
    *(void **)(a + 32) = (void *)0x10u; /* the next of a's free buddy, the head of order 5 */
    save(first);
    CHECK(cons32_buddy_alloc(&heap, 20) == NULL && bad_count == 4u && unchanged(first));
    free(first);
    return 0;
}

/* Side-table entries that a stray write forged: orders below 4 and above the root's, a live entry
 * at a granule where a block of its order cannot start, and one of a block larger than the bytes
 * its arena counts in use. Each is misuse, and nothing changes. */
int misuse_orders(void)
{
    char *first = fresh(ARENA_PAGES);
    char *a;

    heap.bad = &test_bad;
    bad_count = 0;
    grow_fails = 1;
    a = cons32_buddy_alloc(&heap, 20);
    CHECK(a == first + 15u * PAGE && *entry_of(first, a) == (0x80u | 5u));
    *entry_of(first, a) = 0x80u | 30u;
    save(first);
    cons32_buddy_free(&heap, a);
    CHECK(cons32_buddy_realloc(&heap, a, 100) == NULL && bad_count == 2u && unchanged(first));
    *entry_of(first, a) = 0x80u | 3u;
    save(first);
    cons32_buddy_free(&heap, a);
    CHECK(bad_count == 3u && unchanged(first));
    *entry_of(first, a) = 0x80u | 5u;
    *entry_of(first, a + 16) = 0x80u | 5u;
    *entry_of(first, a + 2048) = 0x80u | 11u;
    save(first);
    cons32_buddy_free(&heap, a + 16);
    cons32_buddy_free(&heap, a + 2048);
    CHECK(bad_count == 5u && used_bytes() == 32u && unchanged(first));
    cons32_buddy_free(&heap, a);
    CHECK(bad_count == 5u && used_bytes() == 0);
    free(first);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
