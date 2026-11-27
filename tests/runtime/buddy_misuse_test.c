#include <stdlib.h>
#include <string.h>

#include "buddy_test.h"

/* Misuse of the buddy heap (spec/abi/kernel-v2.md#task-heaps): each case is reported through the
 * bad callback and writes nothing outside the heap's arenas and its state. */

/* A free or realloc of what is neither a live block nor a large run is reported and changes
 * nothing: a second free of a large run, of a block and of a block that has merged, a forged
 * pointer and one into a free block. So is a free list whose link leaves the arenas. */
int misuse(void)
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
int misuse_split(void)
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

/* The head of a free list given a prev, which only a block inside the list has. Taking it is
 * misuse, and the block that prev names, a live one, is not written. */
int misuse_stale_head(void)
{
    char *first = fresh(16);
    uint32_t *a = cons32_buddy_alloc(&heap, 20);
    BlockLinks *head = (BlockLinks *)(first + 32768u + 8u); /* the free 32 KiB block */

    heap.bad = &test_bad;
    bad_count = 0;
    grow_fails = 1;
    CHECK(a != NULL);
    a[0] = 0x600Du;
    a[1] = 0x600Du;
    head->prev = first; /* a 32 KiB block could start there, so the link itself fits */
    CHECK(cons32_buddy_alloc(&heap, 32768u - 8u) == NULL && bad_count == 1u);
    CHECK(a[0] == 0x600Du && a[1] == 0x600Du && heap.free_blocks[15u - 4u] == first + 32768u);
    free(first);
    return 0;
}
