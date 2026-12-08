/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <stdlib.h>
#include <string.h>

#include "buddy_test.h"

/* Unit tests of the buddy heap, compiler/runtime/buddy.c (spec/abi/kernel-v2.md#task-heaps). The
 * program runs on the machine with the runtime's own heap, from which the grow callback takes
 * each run, and halts with 0 when every test passes or with the line of the first failed check. A
 * run need only be 8-aligned, because block addresses are computed from their root's base, which
 * follows the arena's side table. */

static uint32_t grow_pages[MAX_CALLS];
static uint32_t give_bases[MAX_CALLS];
uint32_t grow_count;
uint32_t give_count;
uint32_t bad_count;
int grow_fails;
Cons32Buddy heap;

void test_bad(void)
{
    bad_count++;
}

uint32_t test_grow(uint32_t pages)
{
    void *run;

    if (grow_fails || grow_count == MAX_CALLS) {
        return 0;
    }
    run = malloc(pages * PAGE);
    if (run == NULL) {
        return 0;
    }
    grow_pages[grow_count++] = pages;
    return (uint32_t)run;
}

void test_give(uint32_t base)
{
    if (give_count < MAX_CALLS) {
        give_bases[give_count++] = base;
    }
    free((void *)base);
}

/* A fresh heap of pages pages from the runtime's heap, growing through the test callbacks. */
void *fresh(uint32_t pages)
{
    void *first = malloc(pages * PAGE);

    grow_count = 0;
    give_count = 0;
    grow_fails = 0;
    cons32_buddy_create(&heap, first, pages, &test_grow, &test_give);
    return first;
}

uint32_t used_bytes(void)
{
    uint32_t total;
    uint32_t used;

    cons32_buddy_usage(&heap, &total, &used);
    return used;
}

/* An arena's side table takes its first pages, one byte for each 16 bytes of its roots: a
 * 16-page arena is a 1-page table and roots of 8, 4, 2 and 1 pages. A block has no header, so 16
 * bytes take one 16-byte granule and 20 bytes a 32-byte block, from the smallest root. */
static int small_blocks(void)
{
    char *first = fresh(16);
    char *roots = first + PAGE;
    uint32_t total;
    uint32_t used;
    char *a = cons32_buddy_alloc(&heap, 20);
    char *b = cons32_buddy_alloc(&heap, 20);
    char *c = cons32_buddy_alloc(&heap, 16);
    char *whole;

    cons32_buddy_usage(&heap, &total, &used);
    CHECK(a == roots + 14u * PAGE && b == a + 32 && c == a + 64);
    CHECK(total == 16u * PAGE && used == 80u);
    cons32_buddy_free(&heap, a);
    CHECK(used_bytes() == 48u);
    cons32_buddy_free(&heap, b);
    cons32_buddy_free(&heap, c);
    CHECK(used_bytes() == 0);
    whole = cons32_buddy_alloc(&heap, 32768u);
    CHECK(whole == roots && used_bytes() == 32768u && grow_count == 0);
    cons32_buddy_free(&heap, whole);
    free(first);
    return 0;
}

/* An 816-page arena is a 48-page table, then a 512-page root and a 256-page root. */
static int two_roots(void)
{
    char *first = fresh(816);
    uint32_t order;

    for (order = 4; order <= 28; order++) {
        void *head = heap.free_blocks[order - 4u];

        if (order == 21u) {
            CHECK(head == first + 48u * PAGE);
        } else if (order == 20u) {
            CHECK(head == first + 560u * PAGE);
        } else {
            CHECK(head == NULL);
        }
    }
    free(first);
    return 0;
}

/* An arena of 1 MiB of roots holds exactly 16 blocks of 64 KiB, each 65,536 bytes above the one
 * before. */
static int exact_blocks(void)
{
    char *first = fresh(272);
    char *roots = first + 16u * PAGE;
    uint32_t i;

    grow_fails = 1;
    for (i = 0; i < 16u; i++) {
        CHECK(cons32_buddy_alloc(&heap, 65536u) == roots + i * 65536u);
    }
    CHECK(cons32_buddy_alloc(&heap, 16) == NULL && used_bytes() == 0x100000u);
    free(first);
    return 0;
}

/* 128 blocks of 64 KiB fill grown arenas of 16, 32, 64 and 128 pages of roots, then eight of 256
 * pages, each with its table. Freeing every block gives back each grown arena, never the first. */
static int growth(void)
{
    static char *pieces[128];
    static const uint32_t want[12] = { 17, 34, 68, 136, 272, 272, 272, 272, 272, 272, 272, 272 };
    void *first = fresh(16);
    uint32_t total;
    uint32_t used;
    uint32_t i;

    for (i = 0; i < 128u; i++) {
        pieces[i] = cons32_buddy_alloc(&heap, 65536u);
        CHECK(pieces[i] != NULL);
        pieces[i][0] = (char)i;
        pieces[i][65535] = (char)i;
    }
    CHECK(grow_count == 12u && heap.grown == 12u);
    for (i = 0; i < 12u; i++) {
        CHECK(grow_pages[i] == want[i]);
    }
    cons32_buddy_usage(&heap, &total, &used);
    CHECK(total == 2447u * PAGE && used == 128u * 65536u);
    for (i = 0; i < 128u; i++) {
        CHECK(pieces[i][0] == (char)i && pieces[i][65535] == (char)i);
        cons32_buddy_free(&heap, pieces[i]);
    }
    CHECK(give_count == 12u && heap.grown == 0 && used_bytes() == 0);
    for (i = 0; i < give_count; i++) {
        CHECK(give_bases[i] != (uint32_t)first);
    }
    free(first);
    return 0;
}

/* Over 512 KiB takes a run of exactly its pages, and free gives it back at once. */
static int large_run(void)
{
    void *first = fresh(16);
    uint32_t total;
    uint32_t used;
    char *big = cons32_buddy_alloc(&heap, LARGE);

    CHECK(big != NULL && grow_count == 1u && grow_pages[0] == 150u && heap.large == 1u);
    cons32_buddy_usage(&heap, &total, &used);
    CHECK(total == 166u * PAGE && used == 150u * PAGE);
    cons32_buddy_free(&heap, big);
    CHECK(give_count == 1u && give_bases[0] == (uint32_t)big && heap.large == 0);
    CHECK(used_bytes() == 0);
    free(first);
    return 0;
}

/* When grow gives nothing, a request that does not fit, large or not, gives NULL. */
static int failed_growth(void)
{
    char *first = fresh(2); /* a 1-page table and one 4 KiB root */
    void *small;

    grow_fails = 1;
    CHECK(cons32_buddy_alloc(&heap, PAGE + 1u) == NULL && cons32_buddy_alloc(&heap, LARGE) == NULL);
    small = cons32_buddy_alloc(&heap, 100);
    CHECK(small != NULL && cons32_buddy_calloc(&heap, 0x10000u, 0x10000u) == NULL);
    cons32_buddy_free(&heap, small);
    cons32_buddy_create(&heap, first, 2, NULL, NULL);
    CHECK(cons32_buddy_alloc(&heap, PAGE) == first + PAGE);
    CHECK(cons32_buddy_alloc(&heap, 16) == NULL && grow_count == 0);
    cons32_buddy_create(&heap, first, 1, NULL, NULL);
    CHECK(cons32_buddy_alloc(&heap, 16) == NULL && grow_count == 0);
    free(first);
    return 0;
}

static int realloc_keeps(void)
{
    void *first = fresh(16);
    unsigned char *p = cons32_buddy_calloc(&heap, 10, 10);
    uint32_t i;

    CHECK(p != NULL && p[0] == 0 && p[99] == 0);
    for (i = 0; i < 100u; i++) {
        p[i] = (unsigned char)i;
    }
    CHECK(cons32_buddy_realloc(&heap, p, 128) == p);
    p = cons32_buddy_realloc(&heap, p, 5000);
    CHECK(p != NULL && p[0] == 0 && p[99] == 99);
    p = cons32_buddy_realloc(&heap, p, LARGE);
    CHECK(p != NULL && heap.large == 1u && p[1] == 1 && p[99] == 99);
    p[LARGE - 1u] = 7;
    CHECK(cons32_buddy_realloc(&heap, p, LARGE - 1000u) == p);
    p = cons32_buddy_realloc(&heap, p, LARGE + PAGE);
    CHECK(p != NULL && p[98] == 98 && p[LARGE - 1u] == 7 && give_count == 1u);
    CHECK(cons32_buddy_realloc(&heap, p, 0) == NULL && heap.large == 0 && used_bytes() == 0);
    free(first);
    return 0;
}

static uint32_t lock_held;
static uint32_t lock_count;

static void test_lock(void)
{
    lock_held++;
    lock_count++;
}

static void test_unlock(void)
{
    lock_held--;
}

/* calloc takes the heap's lock once, realloc once in place and twice when it moves the block,
 * apart from its copy, and each gives it back (compiler/runtime/buddy_resize.c). */
static int resize_locks(void)
{
    void *first = fresh(16);
    unsigned char *p;

    heap.lock = &test_lock;
    heap.unlock = &test_unlock;
    lock_count = 0;
    p = cons32_buddy_calloc(&heap, 1, 100);
    CHECK(p != NULL && lock_count == 1u && lock_held == 0u);
    CHECK(cons32_buddy_realloc(&heap, p, 50) == p && lock_count == 2u && lock_held == 0u);
    p = cons32_buddy_realloc(&heap, p, 5000);
    CHECK(p != NULL && lock_count == 4u && lock_held == 0u);
    CHECK(cons32_buddy_realloc(&heap, p, 0) == NULL && lock_count == 5u && lock_held == 0u);
    CHECK(used_bytes() == 0);
    free(first);
    return 0;
}

int main(void)
{
    int line = small_blocks();

    line = line != 0 ? line : two_roots();
    line = line != 0 ? line : exact_blocks();
    line = line != 0 ? line : growth();
    line = line != 0 ? line : large_run();
    line = line != 0 ? line : failed_growth();
    line = line != 0 ? line : realloc_keeps();
    line = line != 0 ? line : resize_locks();
    line = line != 0 ? line : misuse();
    line = line != 0 ? line : misuse_blocks();
    line = line != 0 ? line : misuse_links();
    line = line != 0 ? line : misuse_orders();
    if (line == 0) {
        Print("buddy: all tests passed\n");
    }
    return line;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
