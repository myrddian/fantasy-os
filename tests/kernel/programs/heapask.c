/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <stdlib.h>

/* BIGHEAP with a heap request (spec/abi/kernel-v1.md#programs): it asks for 600 pages, so its
 * 2,000,000-byte malloc works under TaskRun's default heap. Returns 0 when it works and 1 when
 * malloc fails. */

#define BIG 2000000u

unsigned int __cc_heap_pages = 600;

int main(void)
{
    char *p = malloc(BIG);

    if (p == NULL) {
        return 1;
    }
    p[0] = 1;
    p[BIG - 1u] = 2;
    if (p[0] + p[BIG - 1u] != 3) {
        return 2;
    }
    free(p);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
