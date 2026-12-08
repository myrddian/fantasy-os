/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>
#include <stdlib.h>

/* THRFILE's thread reads its own program file again and again into a buffer it mallocs, so the
 * buffer lies in the program's page runs (spec/abi/kernel-v2.md#page-runs). In managed mode
 * its buffer is a pinned pair run, and the program owns two dynamic code pages. It sleeps
 * until it is killed. A kill that comes while the thread is inside FileRead lets the call finish,
 * so the runs must stay out of the pool until the thread ends (kernel/test/grow_test.c). */

#define SELF "/BIN/TST/THRFILE"
#define PAGE_BYTES 4096u

static bool managed;

static uint8_t *read_buffer(uint32_t size)
{
    if (!managed) {
        return malloc(size);
    }
    uint32_t run = PagesTake((size + PAGE_BYTES - 1u) / PAGE_BYTES);

    if (run == 0 || PagesTakeCode(2) == 0 || PairArenaConfigure(run) != 0) {
        return NULL;
    }
    return (uint8_t *)run;
}

static void reader(void)
{
    int32_t size = FileSize(SELF);
    uint8_t *buffer = size > 0 ? read_buffer((uint32_t)size) : NULL;

    if (buffer == NULL) {
        TaskExit(2);
    }
    for (;;) {
        FileRead(SELF, buffer, (uint32_t)size);
    }
}

int main(int argc, char **argv)
{
    (void)argv;
    managed = argc == 2;
    TaskSpawnFn(&reader, "READER", TASK_BACKGROUND, 1);
    for (;;) {
        TaskSleep(1000);
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
