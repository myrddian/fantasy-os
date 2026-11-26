#include "kernel.h"

#include <string.h>

#include "cons32.h"

/* The system heap and the page pool (spec/abi/kernel-v1.md#memory-map).
 *
 * The system heap runs from the end of the kernel's BSS up to the info block, and the runtime's
 * allocator manages it. The page pool is 1,024 pages of 4 KiB at 00800000, one bit per page in
 * page_map, set while the page is allocated. */

extern char __heap_start[];

#define MAP_WORDS (PAGE_COUNT / 32u)

static uint32_t page_map[MAP_WORDS];

void memory_heap_init(void)
{
    cons32_heap_init(__heap_start, (void *)SYSTEM_HEAP_END);
}

/* Runs once the console works, so a kernel image too large for its heap can say so. */
void memory_pool_init(void)
{
    if ((uint32_t)__heap_start > SYSTEM_HEAP_END - SYSTEM_HEAP_MIN) {
        Panic((uint8_t *)"the kernel image leaves no room for the system heap");
    }
    memset(page_map, 0, sizeof page_map);
}

static bool page_used(uint32_t index)
{
    return (page_map[index / 32u] >> (index % 32u) & 1u) != 0;
}

static void mark_pages(uint32_t first, uint32_t n, bool used)
{
    uint32_t i;

    for (i = first; i < first + n; i++) {
        uint32_t bit = 1u << (i % 32u);

        if (used) {
            page_map[i / 32u] |= bit;
        } else {
            page_map[i / 32u] &= ~bit;
        }
    }
}

/* Takes the lowest run of n free pages and returns its address, or 0 when none is long enough. */
uint32_t PagesAlloc(uint32_t n)
{
    uint32_t run = 0;
    uint32_t i;

    if (n == 0 || n > PAGE_COUNT) {
        return 0;
    }
    for (i = 0; i < PAGE_COUNT; i++) {
        run = page_used(i) ? 0 : run + 1;
        if (run == n) {
            uint32_t first = i + 1 - n;

            mark_pages(first, n, true);
            return PAGE_POOL_START + first * PAGE_SIZE;
        }
    }
    return 0;
}

/* Returns n pages from base to the pool. Only the kernel frees pages, so a range outside the
 * pool is a kernel bug. */
void PagesFree(uint32_t base, uint32_t n)
{
    uint32_t first = (base - PAGE_POOL_START) / PAGE_SIZE;

    if (base < PAGE_POOL_START || base % PAGE_SIZE != 0 || n == 0 || first >= PAGE_COUNT ||
        n > PAGE_COUNT - first) {
        Panic((uint8_t *)"PagesFree: range outside the page pool");
    }
    mark_pages(first, n, false);
}
