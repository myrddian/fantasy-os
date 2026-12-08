/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_BUDDY_INTERNAL_H
#define CONS32_BUDDY_INTERNAL_H

/* The buddy heap's internals, shared by buddy_blocks.c (blocks, roots and free lists) and
 * buddy.c (arenas and the cons32_buddy_ calls). Programs use cons32.h. */

#include <stdint.h>

#include "cons32.h"

/* A free block holds the links of its free list. A block has no header: its order is in its
 * arena's side table. */
typedef struct Block {
    struct Block *next;
    struct Block *prev;
} Block;

/* A side-table entry, one byte for each 16-byte granule of an arena's roots: 0 when no block
 * starts there, or the order of the block that does, with LIVE set while it is allocated. */
#define LIVE 0x80u
#define MIN_ORDER 4u
#define MIN_BLOCK (1u << MIN_ORDER)
#define MAX_ORDER (MIN_ORDER + CONS32_BUDDY_ORDERS - 1u)
#define PAGE_ORDER 12u
#define PAGE_BYTES (1u << PAGE_ORDER)
#define TABLE_SPAN 16u /* pages of roots whose entries one table page holds */
#define MAX_ROOT_PAGES (1u << (MAX_ORDER - PAGE_ORDER))
#define NO_SLOT CONS32_BUDDY_ARENAS

/* buddy.c: reports misuse through the heap's bad callback, when it has one. */
void buddy_misuse(Cons32Buddy *heap);

/* buddy_blocks.c */
uint32_t buddy_roots(const Cons32BuddyArena *arena);
uint8_t *buddy_entry(const Cons32BuddyArena *arena, uint32_t address);
uint32_t buddy_slot_of(const Cons32Buddy *heap, uint32_t address);
int buddy_fits(const Cons32BuddyArena *arena, uint32_t address, uint32_t order);
int buddy_heads_ok(const Cons32Buddy *heap); /* every free-list head NULL or in an arena */
void buddy_add_roots(Cons32Buddy *heap, uint32_t slot);
int buddy_take_roots(Cons32Buddy *heap, uint32_t slot);
Block *buddy_take_block(Cons32Buddy *heap, uint32_t order, int *bad);
int buddy_merge(Cons32Buddy *heap, uint32_t address, uint32_t slot, uint32_t order);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
