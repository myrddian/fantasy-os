/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// The kernel calls that the C library makes, so that a program linked with it runs under
// elflink (tests/ld/libc.sh): task 3 with a first run of 16 pages in BSS and no further pages,
// and TaskExit as elflink's exit, which halts with the exit code as TOS. One task runs, so the
// heap lock only counts its depth, and an unlock without a lock or a 17th level exits with -4 as
// the kernel's.
#include <kernel.h>
#include <stdlib.h>

#define FIRST_PAGES 16u
#define PAGE 4096u

static char pool[(FIRST_PAGES + 1u) * PAGE];
static uint32_t lock_depth;

uint32_t fake_first_run(void)
{
    return ((uint32_t)pool + PAGE - 1u) & ~(PAGE - 1u);
}

int32_t TaskId(void)
{
    return 3;
}

int32_t TaskMem(int32_t id, KTaskMem *out)
{
    if (id != 3) {
        return -1;
    }
    out->heap_base = fake_first_run();
    out->heap_pages = FIRST_PAGES;
    out->code_base = 0;
    out->code_pages = 0;
    out->data_limit = 0;
    out->data_base = 0;
    out->return_limit = 0;
    out->return_base = 0;
    return 0;
}

uint32_t PagesTake(uint32_t pages)
{
    (void)pages;
    return 0;
}

void PagesGive(uint32_t base)
{
    (void)base;
    exit(-11);
}

void TaskExit(int32_t code)
{
    exit(code);
}

void ProgramLock(void)
{
    if (lock_depth == 16u) {
        exit(-4);
    }
    lock_depth++;
}

void ProgramUnlock(void)
{
    if (lock_depth == 0) {
        exit(-4);
    }
    lock_depth--;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
