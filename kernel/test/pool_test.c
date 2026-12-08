/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

/* The page pool (spec/abi/kernel-v2.md#page-pool): pool_take_low, pool_take_high, which
 * PagesAlloc is, PagesFree and pool_largest_run. The pool is empty when each test starts and
 * ends. */

static uint32_t page(uint32_t index)
{
    return POOL_START + index * PAGE_SIZE;
}

/* The lowest run that fits is taken, even past a lower hole that is too small. */
bool test_pages_lowest_run(void)
{
    uint32_t a = pool_take_low(1);
    uint32_t b = pool_take_low(3);
    uint32_t c;
    uint32_t d;
    bool ok;

    PagesFree(a, 1);
    c = pool_take_low(2);
    d = pool_take_low(1);
    ok = a == page(0) && b == page(1) && c == page(4) && d == page(0);
    PagesFree(b, 3);
    PagesFree(c, 2);
    PagesFree(d, 1);
    return ok;
}

/* A heap run is the top of the highest run that fits, even below a higher hole that is too
 * small. */
bool test_pages_highest_run(void)
{
    uint32_t top = pool_pages();
    uint32_t a = PagesAlloc(1);
    uint32_t b = PagesAlloc(3);
    uint32_t c;
    uint32_t d;
    bool ok;

    PagesFree(a, 1);
    c = PagesAlloc(2);
    d = pool_take_high(1);
    ok = a == page(top - 1u) && b == page(top - 4u) && c == page(top - 6u) && d == page(top - 1u);
    PagesFree(b, 3);
    PagesFree(c, 2);
    PagesFree(d, 1);
    return ok && POOL_START + top * PAGE_SIZE == POOL_END;
}

/* The whole pool can be taken once. After that, and for sizes that never fit, the result is 0. */
bool test_pages_exhaustion(void)
{
    uint32_t count = pool_pages();
    uint32_t all = PagesAlloc(count);
    bool ok = all == page(0) && PagesAlloc(1) == 0 && pool_take_low(1) == 0;

    PagesFree(all, count);
    ok = ok && PagesAlloc(0) == 0 && PagesAlloc(count + 1u) == 0;
    return ok && pool_take_low(0) == 0 && pool_take_low(count + 1u) == 0;
}

/* Freed pages can be taken again at the same address. */
bool test_pages_free_realloc(void)
{
    uint32_t count = pool_pages();
    uint32_t first = pool_take_low(count);
    uint32_t again;

    PagesFree(first, count);
    again = PagesAlloc(count);
    PagesFree(again, count);
    return first == page(0) && again == page(0);
}

/* Freeing pages in the middle of a full pool makes exactly that run available. */
bool test_pages_free_middle(void)
{
    uint32_t count = pool_pages();
    uint32_t all = PagesAlloc(count);
    uint32_t too_big;
    uint32_t fits;

    PagesFree(page(10), 3);
    too_big = PagesAlloc(4);
    fits = PagesAlloc(3);
    PagesFree(all, count);
    return all == page(0) && too_big == 0 && fits == page(10);
}

/* Whether a run of pages can be taken, leaving the pool as it was. */
static bool fits(uint32_t pages)
{
    uint32_t base = pool_take_low(pages);

    if (base != 0) {
        PagesFree(base, pages);
    }
    return base != 0;
}

/* The largest free run is the longest run that can be taken: with holes of 3, 7 and 5 pages in
 * a full pool it is 7, MemInfo reports it, and it is 0 in a full pool and the pool's size in an
 * empty one. */
bool test_pages_largest_run(void)
{
    uint32_t count = pool_pages();
    uint32_t all = pool_take_low(count);
    KMemInfo info;
    bool ok = all == page(0) && pool_largest_run() == 0;

    PagesFree(page(10), 3);
    PagesFree(page(100), 7);
    PagesFree(page(count - 5u), 5);
    ok = ok && pool_largest_run() == 7 && fits(7) && !fits(8);
    ok = ok && MemInfo(&info) == 0 && info.pool_largest_free_run == 7;
    ok = ok && pool_take_high(7) == page(100) && pool_largest_run() == 5;
    PagesFree(page(100), 7);
    PagesFree(page(0), 10);
    PagesFree(page(13), 87);
    PagesFree(page(107), count - 112u);
    return ok && pool_largest_run() == count && memory_pages_used() == 0;
}

/* Runs across the map's words and the summaries' words (a summary word covers 1,024 pages): in a
 * full pool, holes that cross page 1,024 and start on a word give the same runs as a bit-by-bit
 * scan would, and freeing them all leaves the pool empty. */
bool test_pages_summary_words(void)
{
    uint32_t count = pool_pages();
    uint32_t all;
    bool ok;

    if (count < 2200u) {
        return true; /* a pool too small to cross a summary word: nothing to check */
    }
    all = pool_take_low(count);
    ok = all == page(0) && pool_largest_run() == 0;
    PagesFree(page(1000), 100);
    PagesFree(page(2048), 64);
    PagesFree(page(2140), 30);
    ok = ok && pool_largest_run() == 100 && fits(100) && !fits(101);
    ok = ok && pool_take_high(30) == page(2140) && pool_take_high(64) == page(2048);
    ok = ok && pool_take_high(64) == page(1036) && pool_take_low(36) == page(1000);
    ok = ok && pool_largest_run() == 0 && memory_pages_used() == count;
    PagesFree(page(0), count);
    return ok && pool_largest_run() == count && memory_pages_used() == 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
