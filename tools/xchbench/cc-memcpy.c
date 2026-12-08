/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

/* The word loop of the runtime's memcpy (compiler/runtime/string.c), copied, for cons32cc to
 * compile: COUNT aligned words, as memcpy-today.s32. Built with COUNT 20 and 220. */
#include <stddef.h>
#include <stdint.h>

static uint32_t source[220];
static uint32_t target[220];

static int word_aligned(const void *a, const void *b, size_t n)
{
    return (((unsigned)a | (unsigned)b) & 3u) == 0 && n >= 4u;
}

static void *copy(void *dst, const void *src, size_t n)
{
    unsigned char *d = dst;
    const unsigned char *s = src;

    if (word_aligned(dst, src, n)) {
        unsigned *dw = dst;
        const unsigned *sw = src;

        for (; n >= 4u; n -= 4u) {
            *dw++ = *sw++;
        }
        d = (unsigned char *)dw;
        s = (const unsigned char *)sw;
    }
    while (n-- > 0) {
        *d++ = *s++;
    }
    return dst;
}

int _start(void)
{
    return copy(target, source, 4u * COUNT) == target;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
