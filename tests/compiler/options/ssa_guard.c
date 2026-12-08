/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

typedef int (*Copy)(int *, const int *, int, char *);

int copy_part(int *dst, const int *src, int n, char *alive)
{
    int k = n > 1 ? n - 1 : n;

    *alive = 1;
    for (int i = 0; i < k; i++) {
        dst[i] = src[i];
    }
    return n - k;
}

static Copy copy = copy_part;

int slice(int *dst, const int *src, int n, char *alive)
{
    return copy(dst, src, n, alive);
}

/* Both outer and retry loops carry pointer arguments across calls. */
int transfer(int *dst, const int *src, unsigned words, int *refused)
{
    unsigned done = 0;
    char alive;

    while (done < words) {
        int n = words - done < 8 ? (int)(words - done) : 8;
        int left = slice(dst + done, src + done, n, &alive);

        for (int tries = 0; alive && left && tries < 4; tries++) {
            left = slice(dst + done + n - left, src + done + n - left, left, &alive);
        }
        if (!alive) {
            return 0;
        }
        *refused += left;
        done += n;
    }
    return 1;
}

int answer(void)
{
    return 42;
}

int main(void)
{
    int src[16];
    int dst[16];
    int refused = 0;

    for (int i = 0; i < 16; i++) {
        src[i] = i + 1;
        dst[i] = 0;
    }
    if (!transfer(dst, src, 16, &refused) || refused != 0) {
        return 1;
    }
    for (int i = 0; i < 16; i++) {
        if (src[i] != dst[i]) {
            return 2;
        }
    }
    return answer();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
