#ifndef CONS32_BUDDY_TEST_H
#define CONS32_BUDDY_TEST_H

/* What buddy_test.c, the heap's calls, and buddy_misuse_test.c, its misuse, share. */

#include <stdint.h>

#include "cons32.h"

#define PAGE 4096u
#define LARGE (600u * 1024u)
#define MAX_CALLS 16u

#define CHECK(cond)                                                                            \
    do {                                                                                       \
        if (!(cond)) {                                                                         \
            Print("FAIL line %d\n", __LINE__);                                                 \
            return __LINE__;                                                                   \
        }                                                                                      \
    } while (0)

/* A free block's payload: its free-list links (compiler/runtime/buddy.h). */
typedef struct BlockLinks {
    void *next;
    void *prev;
} BlockLinks;

/* The heap under test, and what its callbacks saw: the pages of each grow, the base of each give
 * and the count of misuse reports. grow gives nothing while grow_fails is set. */
extern Cons32Buddy heap;
extern uint32_t grow_count;
extern uint32_t give_count;
extern uint32_t bad_count;
extern int grow_fails;

uint32_t test_grow(uint32_t pages);
void test_give(uint32_t base);
void test_bad(void);
void *fresh(uint32_t pages);
uint32_t used_bytes(void);

/* buddy_misuse_test.c */
int misuse(void);
int misuse_split(void);
int misuse_stale_head(void);

#endif
