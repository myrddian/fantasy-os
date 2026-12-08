/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>
#include <stdlib.h>
#include <string.h>

/* XLIB, linked with --export XGrow --export XDrop, is a program whose exports allocate
 * (spec/abi/kernel-v2.md#page-runs). Its main mallocs 600 KiB, a PagesTake run of its heap. XUSE
 * then calls XGrow, which mallocs another 600 KiB in XUSE's task and keeps it, and XDrop, which
 * frees main's piece there. Both runs are XLIB's, whose code makes the page calls, so XUSE is not
 * ended for giving back a run it never took, and its end frees nothing of XLIB's. Once XUSE has
 * ended, main takes a run of the same size, which must not land on the kept piece, clears it and
 * checks the piece's words. Exits 0, or 1 when XUSE did not end with 0, 2 when a malloc failed,
 * 4 when PagesTake failed and 5 when a word differs. */

#define PIECE_BYTES (600u * 1024u)
#define PIECE_PAGES 150u
#define PIECE_WORDS (PIECE_BYTES / 4u)
#define STRIDE 256u

static uint32_t *volatile first;
static uint32_t *volatile kept;
static volatile int32_t user;

static uint32_t pattern(uint32_t i)
{
    return i * 2654435761u + 0x7a11u;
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

/* Called from XUSE's task: waits until main has its piece, so the heap is set up, then mallocs
 * and keeps a piece of its own. Returns 0, or 2 when the malloc failed. */
int XGrow(void)
{
    uint32_t *p;
    uint32_t i;

    while (first == NULL) {
        TaskSleep(10);
    }
    p = malloc(PIECE_BYTES);
    if (p == NULL) {
        return 2;
    }
    for (i = 0; i < PIECE_WORDS; i += STRIDE) {
        p[i] = pattern(i);
    }
    kept = p;
    return 0;
}

/* Called from XUSE's task: frees main's piece, whose run goes back with PagesGive. The caller is
 * recorded first, so main learns how it ended even if the free ended it. */
void XDrop(void)
{
    user = TaskId();
    free(first);
}

int main(void)
{
    uint32_t run;

    first = malloc(PIECE_BYTES);
    if (first == NULL) {
        return 2;
    }
    while (user == 0) {
        TaskSleep(10);
    }
    if (TaskWait(user) != 0) {
        return 1;
    }
    run = PagesTake(PIECE_PAGES);
    if (run == 0) {
        return 4;
    }
    memset((void *)run, 0, PIECE_PAGES * 4096u);
    if (!intact(kept)) {
        return 5;
    }
    PagesGive(run);
    free(kept);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
