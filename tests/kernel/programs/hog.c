/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>
#include <stdint.h>

/* HOG K, for the out-of-memory session of kernel/cc_ld.sh: with PagesTake it takes the top pages of
 * the pool's largest free run, all but K of them, and sleeps, printing nothing, until it ends, when
 * the run returns to the pool. With growing heaps (spec/abi/kernel-v2.md#task-heaps) a program
 * runs out of memory only when the pool does. Returns 1 for a missing or bad K and 2 when
 * PagesTake fails. */

static uint32_t decimal(const char *s)
{
    uint32_t n = 0;

    while (*s >= '0' && *s <= '9') {
        n = n * 10u + (uint32_t)(*s - '0');
        s++;
    }
    return *s == 0 ? n : 0xFFFFFFFFu;
}

int main(int argc, char **argv)
{
    KMemInfo info;
    uint32_t keep;

    if (argc != 2 || (keep = decimal(argv[1])) == 0xFFFFFFFFu || MemInfo(&info) != 0) {
        return 1;
    }
    if (info.pool_largest_free_run > keep && PagesTake(info.pool_largest_free_run - keep) == 0) {
        return 2;
    }
    for (;;) {
        TaskSleep(1000);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
