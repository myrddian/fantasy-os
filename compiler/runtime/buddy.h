#ifndef CONS32_BUDDY_INTERNAL_H
#define CONS32_BUDDY_INTERNAL_H

/* The buddy heap's internals, shared by buddy_blocks.c (blocks, roots and free lists) and
 * buddy.c (arenas and the cons32_buddy_ calls). Programs use cons32.h. */

#include <stdint.h>

#include "cons32.h"

/* A block's 8-byte header, then while it is free the links of its free list. The tag is the
 * order, with FREE set while the block is free; the second word is 0. Nothing in a header is
 * trusted: the slot of a block is always found from its address. */
typedef struct Block {
    uint32_t tag;
    uint32_t spare;
    struct Block *next;
    struct Block *prev;
} Block;

#define HEADER 8u
#define FREE 0x100u
#define MIN_ORDER 4u
#define MIN_BLOCK (1u << MIN_ORDER)
#define MAX_ORDER (MIN_ORDER + CONS32_BUDDY_ORDERS - 1u)
#define PAGE_ORDER 12u
#define PAGE_BYTES (1u << PAGE_ORDER)
#define MAX_ROOT_PAGES (1u << (MAX_ORDER - PAGE_ORDER))
#define NO_SLOT CONS32_BUDDY_ARENAS

/* buddy.c: reports misuse through the heap's bad callback, when it has one. */
void buddy_misuse(Cons32Buddy *heap);

/* buddy_blocks.c */
uint32_t buddy_slot_of(const Cons32Buddy *heap, uint32_t address);
uint32_t buddy_find_root(const Cons32BuddyArena *arena, uint32_t address, uint32_t *order);
void buddy_add_roots(Cons32Buddy *heap, uint32_t slot);
int buddy_take_roots(Cons32Buddy *heap, uint32_t slot);
Block *buddy_take_block(Cons32Buddy *heap, uint32_t order);
void buddy_merge(Cons32Buddy *heap, Block *block, uint32_t slot);

#endif
