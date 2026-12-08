/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "arena.h"

#include "buffer.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define CHUNK_BYTES 65536u
#define ALIGNMENT 8u

struct ArenaChunk {
    ArenaChunk *next;
    size_t used;
    size_t capacity;
};

/* The payload starts at the first multiple of ALIGNMENT past the header. */
#define HEADER_BYTES ((sizeof(ArenaChunk) + ALIGNMENT - 1u) / ALIGNMENT * ALIGNMENT)

static ArenaChunk *new_chunk(Arena *a, size_t capacity)
{
    ArenaChunk *chunk = malloc(HEADER_BYTES + capacity);

    if (chunk == NULL) {
        buf_out_of_memory();
        return NULL;
    }
    chunk->used = 0;
    chunk->capacity = capacity;
    chunk->next = a->head;
    a->head = chunk;
    return chunk;
}

void arena_init(Arena *a)
{
    a->head = NULL;
}

void *arena_alloc(Arena *a, size_t size)
{
    ArenaChunk *chunk = a->head;
    size_t rounded;
    void *result;

    if (size > SIZE_MAX - ALIGNMENT - HEADER_BYTES) {
        buf_out_of_memory();
        return NULL;
    }
    rounded = (size + ALIGNMENT - 1u) / ALIGNMENT * ALIGNMENT;
    if (chunk == NULL || chunk->capacity - chunk->used < rounded) {
        chunk = new_chunk(a, rounded > CHUNK_BYTES ? rounded : CHUNK_BYTES);
    }
    result = (char *)chunk + HEADER_BYTES + chunk->used;
    chunk->used += rounded;
    memset(result, 0, rounded);
    return result;
}

size_t arena_used(const Arena *a)
{
    const ArenaChunk *chunk;
    size_t bytes = 0;

    for (chunk = a->head; chunk != NULL; chunk = chunk->next) {
        bytes += chunk->used;
    }
    return bytes;
}

void arena_free(Arena *a)
{
    while (a->head != NULL) {
        ArenaChunk *next = a->head->next;

        free(a->head);
        a->head = next;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
