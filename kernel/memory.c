#include "kernel.h"

#include <string.h>

#include "cons32.h"

/* The system heap and the page pool (spec/abi/kernel-v2.md#page-pool).
 *
 * The system heap is the 1 MiB that the boot stage leaves after the kernel's BSS, from
 * __heap_start to __heap_end, and the runtime's allocator manages it. The page pool is every
 * 4 KiB page from POOL_START up to the kernel, one bit per page in page_map, set while the page is
 * allocated. The map has room for the pool of a 256 MiB RAM. Code blocks and file buffers take the
 * lowest free run that fits and heaps the highest, so the two grow toward each other. */

extern char __heap_start[];
extern char __heap_end[];

#define MAP_WORDS (POOL_PAGE_CAPACITY / 32u)

static uint32_t page_map[MAP_WORDS];
static uint32_t page_count;

void memory_heap_init(void)
{
    cons32_heap_init(__heap_start, __heap_end);
}

void memory_pool_init(void)
{
    memset(page_map, 0, sizeof page_map);
    page_count = (POOL_END - POOL_START) / PAGE_SIZE;
}

/* The pool's size in pages. */
uint32_t pool_pages(void)
{
    return page_count;
}

/* The map is scanned a word at a time where it can be: a page operation costs thousands of clocks
 * when done bit by bit, and the pool has thousands of pages. Page i is bit i & 31 of word i >> 5. */

/* The first page at or after index that is used, or free when used is false, or page_count. A
 * word with no such page is skipped whole. */
static uint32_t next_page(uint32_t index, bool used)
{
    while (index < page_count) {
        uint32_t word = used ? page_map[index >> 5] : ~page_map[index >> 5];

        word >>= index & 31u;
        if (word == 0) {
            index = ((index >> 5) + 1u) << 5;
            continue;
        }
        while ((word & 1u) == 0) {
            word >>= 1;
            index++;
        }
        return index < page_count ? index : page_count;
    }
    return page_count;
}

/* The bits of n pages from page first within its word, n at most what the word holds. */
static uint32_t word_mask(uint32_t first, uint32_t n)
{
    uint32_t bits = n == 32u ? 0xFFFFFFFFu : (1u << n) - 1u;

    return bits << (first & 31u);
}

/* The pages of the run first..first + n - 1 that lie in first's word. */
static uint32_t in_word(uint32_t first, uint32_t n)
{
    uint32_t room = 32u - (first & 31u);

    return n < room ? n : room;
}

static void mark_pages(uint32_t first, uint32_t n, bool used)
{
    while (n > 0) {
        uint32_t k = in_word(first, n);
        uint32_t mask = word_mask(first, k);

        if (used) {
            page_map[first >> 5] |= mask;
        } else {
            page_map[first >> 5] &= ~mask;
        }
        first += k;
        n -= k;
    }
}

/* Whether every page of the run is allocated. */
static bool all_used(uint32_t first, uint32_t n)
{
    while (n > 0) {
        uint32_t k = in_word(first, n);
        uint32_t mask = word_mask(first, k);

        if ((page_map[first >> 5] & mask) != mask) {
            return false;
        }
        first += k;
        n -= k;
    }
    return true;
}

static uint32_t take(uint32_t first, uint32_t n)
{
    mark_pages(first, n, true);
    return POOL_START + first * PAGE_SIZE;
}

/* Takes the lowest run of free pages that holds pages and returns its address, or 0 when none
 * does. */
uint32_t pool_take_low(uint32_t pages)
{
    uint32_t start = next_page(0, false);

    if (pages == 0 || pages > page_count) {
        return 0;
    }
    while (start < page_count) {
        uint32_t end = next_page(start, true);

        if (end - start >= pages) {
            return take(start, pages);
        }
        start = next_page(end, false);
    }
    return 0;
}

/* Takes the top pages of the highest free run that holds them and returns their address, or 0
 * when none does. */
uint32_t pool_take_high(uint32_t pages)
{
    uint32_t start = next_page(0, false);
    uint32_t best_end = 0;

    if (pages == 0 || pages > page_count) {
        return 0;
    }
    while (start < page_count) {
        uint32_t end = next_page(start, true);

        if (end - start >= pages) {
            best_end = end;
        }
        start = next_page(end, false);
    }
    return best_end == 0 ? 0 : take(best_end - pages, pages);
}

/* A heap's pages, from the high end. */
uint32_t PagesAlloc(uint32_t n)
{
    return pool_take_high(n);
}

/* Returns n pages from base to the pool. Only the kernel frees pages, so a range outside the
 * pool, or one with a page that is not allocated, as a second free of the same pages would be,
 * is a kernel bug. */
void PagesFree(uint32_t base, uint32_t n)
{
    uint32_t first = (base - POOL_START) / PAGE_SIZE;

    if (base < POOL_START || base % PAGE_SIZE != 0 || n == 0 || first >= page_count ||
        n > page_count - first) {
        Panic("PagesFree: range outside the page pool");
    }
    if (!all_used(first, n)) {
        Panic("PagesFree: page not allocated");
    }
    mark_pages(first, n, false);
}

/* The pages of the longest free run, 0 when every page is allocated. */
uint32_t pool_largest_run(void)
{
    uint32_t start = next_page(0, false);
    uint32_t largest = 0;

    while (start < page_count) {
        uint32_t end = next_page(start, true);

        if (end - start > largest) {
            largest = end - start;
        }
        start = next_page(end, false);
    }
    return largest;
}

/* The number of allocated pages, for MemInfo and for tests that check the pool is as it was. */
uint32_t memory_pages_used(void)
{
    uint32_t used = 0;
    uint32_t i;

    for (i = 0; i < (page_count + 31u) >> 5; i++) {
        uint32_t word = page_map[i];

        if (word == 0xFFFFFFFFu) {
            used += 32u;
            continue;
        }
        for (; word != 0; word &= word - 1u) {
            used++;
        }
    }
    return used;
}

/* Copies the pool's size, use, largest free run and code pages and the system heap's size and
 * use into out and returns 0, or -4 for an out that is NULL or not in RAM. The counts are taken
 * under the lock, so they are consistent with each other, and copied to the caller without it. */
int32_t MemInfo(KMemInfo *out)
{
    KMemInfo info;

    if (out == NULL || fs_check_buffer(out, sizeof *out) != 0) {
        return KERR_INVALID;
    }
    info.pool_pages_total = page_count;
    kernel_lock();
    info.pool_pages_used = memory_pages_used();
    info.pool_largest_free_run = pool_largest_run();
    info.code_pages_used = load_code_pages() + heap_code_pages();
    cons32_heap_usage(NULL, &info.heap_bytes_total, &info.heap_bytes_used);
    kernel_unlock();
    memcpy(out, &info, sizeof info);
    return 0;
}
