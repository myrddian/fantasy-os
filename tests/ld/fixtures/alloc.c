/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x600D
// The C library's heap (tests/ld/libc.sh): malloc, calloc, realloc and free of the library that
// ld links in, over the first run that fake_kernel.c gives.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

uint32_t fake_first_run(void);

static int in_first_run(const void *p)
{
    uint32_t base = fake_first_run();

    return (uint32_t)p >= base && (uint32_t)p < base + 16u * 4096u;
}

int main(void)
{
    char *a = malloc(100);
    char *b = calloc(10, 4);
    int i;

    if (a == NULL || b == NULL || a == b || !in_first_run(a) || !in_first_run(b)) {
        return 1;
    }
    for (i = 0; i < 40; i++) {
        if (b[i] != 0) {
            return 2;
        }
    }
    memset(a, 7, 100);
    a = realloc(a, 5000);
    if (a == NULL || a[99] != 7 || !in_first_run(a)) {
        return 3;
    }
    free(b);
    free(a);
    return 0x600D;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
