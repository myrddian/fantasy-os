/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>
#include <stdlib.h>
#include <string.h>

/* SHARE, linked with --export ShareGrow, waits while another program spawns ShareGrow
 * (spec/abi/kernel-v2.md#page-runs). The spawned task runs in SHARE's code, so SHARE owns it and
 * its page runs. It mallocs 600 KiB from SHARE's C library heap, a PagesTake run, and sleeps past
 * the end of the program that spawned it. Then its TaskMem must still report SHARE's first run,
 * and a run of the same size that it takes must not land on the piece, whose words it checks.
 * It ends with 0, or with 2 when malloc failed, 3 when TaskMem differs, 4 when PagesTake failed
 * and 5 when a word differs. SHARE exits 0 once the task is done. */

#define PIECE_BYTES (600u * 1024u)
#define PIECE_PAGES 150u
#define PIECE_WORDS (PIECE_BYTES / 4u)
#define STRIDE 256u
#define OUTLIVE_MS 100u

static volatile int done;
static int32_t share_id;

static uint32_t pattern(uint32_t i)
{
    return i * 2654435761u + 0x5157u;
}

static int intact(const uint32_t *p)
{
    uint32_t i;

    for (i = 0; i < PIECE_WORDS; i += STRIDE) {
        if (p[i] != pattern(i)) {
            return 0;
        }
    }
    return 1;
}

static int32_t grow(void)
{
    KTaskMem mine;
    KTaskMem share;
    uint32_t *p = malloc(PIECE_BYTES);
    uint32_t i;
    uint32_t run;

    if (p == NULL) {
        return 2;
    }
    for (i = 0; i < PIECE_WORDS; i += STRIDE) {
        p[i] = pattern(i);
    }
    TaskSleep(OUTLIVE_MS);
    if (TaskMem(TaskId(), &mine) != 0 || TaskMem(share_id, &share) != 0 ||
        mine.heap_base != share.heap_base || mine.heap_pages != share.heap_pages) {
        return 3;
    }
    run = PagesTake(PIECE_PAGES);
    if (run == 0) {
        return 4;
    }
    memset((void *)run, 0, PIECE_PAGES * 4096u);
    if (!intact(p)) {
        return 5;
    }
    PagesGive(run);
    free(p);
    return 0;
}

void ShareGrow(void)
{
    int32_t code = grow();

    done = 1;
    TaskExit(code);
}

int main(void)
{
    share_id = TaskId();
    while (!done) {
        TaskSleep(10);
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
