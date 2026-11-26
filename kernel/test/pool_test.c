#include "test.h"

/* PagesAlloc and PagesFree (spec/abi/kernel-v1.md#page-pool). The pool is empty when each test
 * starts and ends. */

static uint32_t page(uint32_t index)
{
    return PAGE_POOL_START + index * PAGE_SIZE;
}

/* The lowest run that fits is taken, even past a lower hole that is too small. */
bool test_pages_lowest_run(void)
{
    uint32_t a = PagesAlloc(1);
    uint32_t b = PagesAlloc(3);
    uint32_t c;
    uint32_t d;
    bool ok;

    PagesFree(a, 1);
    c = PagesAlloc(2);
    d = PagesAlloc(1);
    ok = a == page(0) && b == page(1) && c == page(4) && d == page(0);
    PagesFree(b, 3);
    PagesFree(c, 2);
    PagesFree(d, 1);
    return ok;
}

/* The whole pool can be taken once. After that, and for sizes that never fit, the result is 0. */
bool test_pages_exhaustion(void)
{
    uint32_t all = PagesAlloc(PAGE_COUNT);
    bool ok = all == page(0) && PagesAlloc(1) == 0;

    PagesFree(all, PAGE_COUNT);
    return ok && PagesAlloc(0) == 0 && PagesAlloc(PAGE_COUNT + 1) == 0;
}

/* Freed pages can be taken again at the same address. */
bool test_pages_free_realloc(void)
{
    uint32_t first = PagesAlloc(PAGE_COUNT);
    uint32_t again;

    PagesFree(first, PAGE_COUNT);
    again = PagesAlloc(PAGE_COUNT);
    PagesFree(again, PAGE_COUNT);
    return first == page(0) && again == page(0);
}

/* Freeing pages in the middle of a full pool makes exactly that run available. */
bool test_pages_free_middle(void)
{
    uint32_t all = PagesAlloc(PAGE_COUNT);
    uint32_t too_big;
    uint32_t fits;

    PagesFree(page(10), 3);
    too_big = PagesAlloc(4);
    fits = PagesAlloc(3);
    PagesFree(all, PAGE_COUNT);
    return all == page(0) && too_big == 0 && fits == page(10);
}
