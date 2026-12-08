/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>
#include <stdlib.h>
#include <string.h>

/* Page runs belong to the program (spec/abi/kernel-v2.md#page-runs). A thread mallocs 600 KiB,
 * over 512 KiB, so the C library takes a PagesTake run of its own for it, writes it and ends. The
 * run must outlive the thread: the main task takes a run of the same size, which must not land
 * on it, clears that run, and checks the thread's words, then frees the piece. The thread's
 * TaskMem must report the program's first heap run. Exits 0, or 1 when the thread did not end
 * with 0, 2 when its malloc failed, 3 when its TaskMem differed, 4 when PagesTake failed and 5
 * when a word differs. */

#define PIECE_BYTES (600u * 1024u)
#define PIECE_PAGES 150u
#define PIECE_WORDS (PIECE_BYTES / 4u)
#define STRIDE 256u

static uint32_t *volatile piece;
static volatile int same_mem;
static int32_t program_id;

static uint32_t pattern(uint32_t i)
{
    return i * 2654435761u + 0x1234u;
}

static void grow(void)
{
    KTaskMem mine;
    KTaskMem program;
    uint32_t *p = malloc(PIECE_BYTES);
    uint32_t i;

    if (p == NULL) {
        return;
    }
    for (i = 0; i < PIECE_WORDS; i += STRIDE) {
        p[i] = pattern(i);
    }
    p[PIECE_WORDS - 1u] = pattern(PIECE_WORDS - 1u);
    same_mem = TaskMem(TaskId(), &mine) == 0 && TaskMem(program_id, &program) == 0 &&
               mine.heap_base == program.heap_base && mine.heap_pages == program.heap_pages;
    piece = p;
}

static int intact(void)
{
    uint32_t i;

    for (i = 0; i < PIECE_WORDS; i += STRIDE) {
        if (piece[i] != pattern(i)) {
            return 0;
        }
    }
    return piece[PIECE_WORDS - 1u] == pattern(PIECE_WORDS - 1u);
}

int main(void)
{
    uint32_t run;

    program_id = TaskId();
    if (TaskWait(TaskSpawnFn(&grow, "GROWER", TASK_INTERACTIVE, 1)) != 0) {
        return 1;
    }
    if (piece == NULL) {
        return 2;
    }
    if (!same_mem) {
        return 3;
    }
    run = PagesTake(PIECE_PAGES);
    if (run == 0) {
        return 4;
    }
    memset((void *)run, 0, PIECE_PAGES * 4096u);
    if (!intact()) {
        return 5;
    }
    PagesGive(run);
    free(piece);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
