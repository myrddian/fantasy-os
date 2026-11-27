#include <stdlib.h>
#include <string.h>

#include "cons32.h"

/* Unit tests of the buddy heap, compiler/runtime/buddy.c (spec/abi/kernel-v2.md#task-heaps). The
 * program runs on the machine with the runtime's own heap, from which the grow callback takes
 * each run, and halts with 0 when every test passes or with the line of the first failed check. A
 * run need only be 8-aligned, because block addresses are computed from their root's base. */

#define PAGE 4096u
#define PIECE (65536u - 8u) /* the payload of a 64 KiB block */
#define LARGE (600u * 1024u)
#define MAX_CALLS 16u

#define CHECK(cond)                                                                            \
    do {                                                                                       \
        if (!(cond)) {                                                                         \
            Print("FAIL line %d\n", __LINE__);                                                 \
            return __LINE__;                                                                   \
        }                                                                                      \
    } while (0)

static uint32_t grow_pages[MAX_CALLS];
static uint32_t grow_count;
static uint32_t give_bases[MAX_CALLS];
static uint32_t give_count;
static int grow_fails;
static uint32_t bad_count;

static void test_bad(void)
{
    bad_count++;
}

static uint32_t test_grow(uint32_t pages)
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

static void test_give(uint32_t base)
{
    if (give_count < MAX_CALLS) {
        give_bases[give_count++] = base;
    }
    free((void *)base);
}

static Cons32Buddy heap;

/* A free block's payload: its free-list links (compiler/runtime/buddy.h). */
typedef struct BlockLinks {
    void *next;
    void *prev;
} BlockLinks;

/* A fresh heap of pages pages from the runtime's heap, growing through the test callbacks. */
static void *fresh(uint32_t pages)
{
    void *first = malloc(pages * PAGE);

    grow_count = 0;
    give_count = 0;
    grow_fails = 0;
    cons32_buddy_create(&heap, first, pages, &test_grow, &test_give);
    return first;
}

static uint32_t used_bytes(void)
{
    uint32_t total;
    uint32_t used;

    cons32_buddy_usage(&heap, &total, &used);
    return used;
}

static int small_blocks(void)
{
    void *first = fresh(16);
    uint32_t total;
    uint32_t used;
    char *a = cons32_buddy_alloc(&heap, 20);
    char *b = cons32_buddy_alloc(&heap, 20);
    char *whole;

    cons32_buddy_usage(&heap, &total, &used);
    CHECK(a != NULL && b != NULL && total == 16u * PAGE && used == 64u);
    CHECK(((uint32_t)a & 7u) == 0 && b == a + 32);
    cons32_buddy_free(&heap, a);
    CHECK(used_bytes() == 32u);
    cons32_buddy_free(&heap, b);
    CHECK(used_bytes() == 0);
    whole = cons32_buddy_alloc(&heap, PIECE);
    CHECK(whole == (char *)first + 8 && grow_count == 0);
    cons32_buddy_free(&heap, whole);
    free(first);
    return 0;
}

/* A 768-page arena is a 512-page root at its base and a 256-page root above it. */
static int two_roots(void)
{
    char *first = fresh(768);
    uint32_t order;

    for (order = 4; order <= 28; order++) {
        void *head = heap.free_blocks[order - 4u];

        if (order == 21u) {
            CHECK(head == first);
        } else if (order == 20u) {
            CHECK(head == first + 512u * PAGE);
        } else {
            CHECK(head == NULL);
        }
    }
    free(first);
    return 0;
}

/* 64 KiB blocks fill the first arena, then arenas of 16, 32, 64, 128 and 256 pages, then 256 at
 * a time. Freeing every block gives back each grown arena, never the first. */
static int growth(void)
{
    static char *pieces[64];
    static const uint32_t want[7] = { 16, 32, 64, 128, 256, 256, 256 };
    void *first = fresh(16);
    uint32_t i;

    for (i = 0; i < 64u; i++) {
        pieces[i] = cons32_buddy_alloc(&heap, PIECE);
        CHECK(pieces[i] != NULL);
        memset(pieces[i], (int)i, PIECE);
    }
    CHECK(grow_count == 7u && heap.grown == 7u);
    for (i = 0; i < 7u; i++) {
        CHECK(grow_pages[i] == want[i]);
    }
    for (i = 0; i < 64u; i++) {
        CHECK(pieces[i][0] == (char)i && pieces[i][PIECE - 1u] == (char)i);
        cons32_buddy_free(&heap, pieces[i]);
    }
    CHECK(give_count == 7u && heap.grown == 0 && used_bytes() == 0);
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
    void *first = fresh(1);
    void *small;

    grow_fails = 1;
    CHECK(cons32_buddy_alloc(&heap, PAGE) == NULL && cons32_buddy_alloc(&heap, LARGE) == NULL);
    small = cons32_buddy_alloc(&heap, 100);
    CHECK(small != NULL && cons32_buddy_calloc(&heap, 0x10000u, 0x10000u) == NULL);
    cons32_buddy_free(&heap, small);
    cons32_buddy_create(&heap, first, 1, NULL, NULL);
    CHECK(cons32_buddy_alloc(&heap, PAGE) == NULL && grow_count == 0);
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
    CHECK(cons32_buddy_realloc(&heap, p, 110) == p);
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

/* A free or realloc of what is neither a live block nor a large run is reported and changes
 * nothing: a second free of a large run, of a block and of a block that has merged, a forged
 * pointer and one into a free block. So is a free list whose link leaves the arenas. */
static int misuse(void)
{
    char *first = fresh(16);
    char *big;
    char *a;
    char *b;
    BlockLinks *c;

    heap.bad = &test_bad;
    bad_count = 0;
    big = cons32_buddy_alloc(&heap, LARGE);
    cons32_buddy_free(&heap, big);
    cons32_buddy_free(&heap, big);
    CHECK(bad_count == 1u && give_count == 1u && heap.large == 0 && used_bytes() == 0);
    cons32_buddy_free(&heap, (void *)0x12345678u);
    cons32_buddy_free(&heap, first + 100);
    CHECK(cons32_buddy_realloc(&heap, first + 4096, 10) == NULL && bad_count == 4u);
    a = cons32_buddy_alloc(&heap, 20);
    b = cons32_buddy_alloc(&heap, 20);
    cons32_buddy_free(&heap, a);
    cons32_buddy_free(&heap, a);
    CHECK(bad_count == 5u && used_bytes() == 32u);
    cons32_buddy_free(&heap, b);
    cons32_buddy_free(&heap, b);
    CHECK(bad_count == 6u && used_bytes() == 0);
    a = cons32_buddy_alloc(&heap, 20);
    c = (BlockLinks *)(a + 32); /* the payload of a's free buddy, which holds its links */
    c->next = (void *)0x10u;
    grow_fails = 1;
    CHECK(cons32_buddy_alloc(&heap, 20) == NULL && bad_count == 7u);
    free(first);
    return 0;
}

/* A free block's link rewritten to the last 16 bytes of the arena, where no 32 KiB block fits, is
 * misuse when an allocation would take the block and split what the link names. The page above
 * the arena stays as it was. */
static int misuse_split(void)
{
    char *run = malloc(17u * PAGE);
    BlockLinks *links;
    uint32_t i;

    memset(run + 16u * PAGE, 0x5A, PAGE);
    cons32_buddy_create(&heap, run, 16, &test_grow, &test_give);
    heap.bad = &test_bad;
    bad_count = 0;
    grow_fails = 1;
    CHECK(cons32_buddy_alloc(&heap, 20) != NULL);
    links = (BlockLinks *)(run + 32768u + 8u); /* the payload of the free 32 KiB block */
    links->next = run + 16u * PAGE - 16u;
    CHECK(cons32_buddy_alloc(&heap, 32768u - 8u) == NULL && bad_count == 1u);
    CHECK(cons32_buddy_alloc(&heap, 16384u - 8u) != NULL && bad_count == 1u);
    for (i = 0; i < PAGE; i++) {
        CHECK(run[16u * PAGE + i] == 0x5A);
    }
    free(run);
    return 0;
}

int main(void)
{
    int line = small_blocks();

    line = line != 0 ? line : two_roots();
    line = line != 0 ? line : growth();
    line = line != 0 ? line : large_run();
    line = line != 0 ? line : failed_growth();
    line = line != 0 ? line : realloc_keeps();
    line = line != 0 ? line : misuse();
    line = line != 0 ? line : misuse_split();
    if (line == 0) {
        Print("buddy: all tests passed\n");
    }
    return line;
}
