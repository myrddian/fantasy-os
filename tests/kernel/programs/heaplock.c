/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>
#include <stdlib.h>

/* The C library's heap lock (spec/abi/kernel-v2.md#program-lock). Two threads of this program
 * share its heap and each malloc and free BLOCKS blocks of mixed sizes, while the timer preempts
 * them in turn. Each keeps SLOTS blocks live: a block it allocates replaces a random slot's block,
 * which it checks and frees first, and at the end it checks and frees the rest. Every word of a
 * block holds the block's own tag plus the word's index, so two blocks that overlap, or a heap
 * that hands out a live block, show as a word that differs. Without the lock the threads' heap
 * calls interleave and are expected to corrupt the heap, though not on every run. Exits 0, or the
 * first failing thread's number times 16 plus its exit code: 1 when a block differs, 2 when a
 * malloc failed and -1 when the library's misuse check aborted it or it trapped. Exits 3 when a
 * thread did not start. */

#define BLOCKS 1000u /* each thread's, fewer than 2,000 to keep make test-kernel under 60 s */
#define SLOTS 64u
#define THREADS 2u
#define SMALL_WORDS 64u   /* most blocks are 4 to 256 bytes */
#define LARGE_WORDS 1024u /* and one in LARGE_ONE_IN is 4 to 8 KiB, so the heap grows and shrinks */
#define LARGE_ONE_IN 32u

typedef struct Churn {
    uint32_t seed;
    uint32_t *block[SLOTS];
    uint32_t words[SLOTS];
    uint32_t tag[SLOTS];
} Churn;

static Churn churns[THREADS];

static uint32_t next_random(uint32_t *seed)
{
    *seed = *seed * 1103515245u + 12345u;
    return *seed >> 8;
}

static uint32_t block_words(uint32_t *seed)
{
    uint32_t r = next_random(seed);

    if (r % LARGE_ONE_IN == 0u) {
        return LARGE_WORDS + r / LARGE_ONE_IN % LARGE_WORDS;
    }
    return 1u + r / LARGE_ONE_IN % SMALL_WORDS;
}

/* Checks and frees slot s's block. Returns whether every word held its tag plus its index. */
static int release(Churn *c, uint32_t s)
{
    uint32_t *p = c->block[s];
    uint32_t i;
    int ok = 1;

    for (i = 0; i < c->words[s]; i++) {
        if (p[i] != c->tag[s] + i) {
            ok = 0;
        }
    }
    free(p);
    c->block[s] = NULL;
    return ok;
}

/* Allocates slot s a block of the next random size and fills it from tag. */
static int take(Churn *c, uint32_t s, uint32_t tag)
{
    uint32_t words = block_words(&c->seed);
    uint32_t *p = malloc(words * 4u);
    uint32_t i;

    if (p == NULL) {
        return 0;
    }
    for (i = 0; i < words; i++) {
        p[i] = tag + i;
    }
    c->block[s] = p;
    c->words[s] = words;
    c->tag[s] = tag;
    return 1;
}

static int32_t churn(uint32_t thread)
{
    Churn *c = &churns[thread];
    uint32_t n;
    uint32_t s;

    c->seed = 0x5EED0000u + thread;
    for (n = 0; n < BLOCKS; n++) {
        s = next_random(&c->seed) % SLOTS;
        if (c->block[s] != NULL && !release(c, s)) {
            return 1;
        }
        if (!take(c, s, thread << 16 | n)) {
            return 2;
        }
    }
    for (s = 0; s < SLOTS; s++) {
        if (c->block[s] != NULL && !release(c, s)) {
            return 1;
        }
    }
    return 0;
}

static void churn_0(void)
{
    TaskExit(churn(0));
}

static void churn_1(void)
{
    TaskExit(churn(1));
}

int main(void)
{
    int32_t a = TaskSpawnFn(&churn_0, "CHURN0", TASK_INTERACTIVE, 1);
    int32_t b = TaskSpawnFn(&churn_1, "CHURN1", TASK_INTERACTIVE, 1);
    int32_t code_a;
    int32_t code_b;

    if (a <= 0 || b <= 0) {
        return 3;
    }
    code_a = TaskWait(a);
    code_b = TaskWait(b);
    if (code_a != 0) {
        return code_a;
    }
    if (code_b != 0) {
        return 16 + code_b;
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
