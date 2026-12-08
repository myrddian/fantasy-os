#ifndef CONS32_COMPILER_ARENA_H
#define CONS32_COMPILER_ARENA_H

#include <stddef.h>

/* A bump allocator. Memory is released all at once by arena_free. */

typedef struct ArenaChunk ArenaChunk;

typedef struct Arena {
    ArenaChunk *head;
} Arena;

void arena_init(Arena *a);

/* Returns zeroed memory aligned for any object, or aborts the compiler when it runs out. */
void *arena_alloc(Arena *a, size_t size);

/* The bytes allocated since arena_init or arena_free, which is the arena's peak. */
size_t arena_used(const Arena *a);

void arena_free(Arena *a);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
