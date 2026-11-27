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
