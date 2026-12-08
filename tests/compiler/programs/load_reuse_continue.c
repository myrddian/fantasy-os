/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0xB

/* The unreachable inner loop leaves a label beside the live outer continue target.
 * Both post-loop addresses must use the updated index. */
static int values[8];

static int test(int idx, int count)
{
    int *before = values + (idx & 7);

    while (count-- > 0) {
        idx++;
        if (1) {
            continue;
        }
        while (count > 0) {
            count--;
        }
    }

    int *after = values + (idx & 7);
    int *again = values + (idx & 7);
    return (int)(before - values) * 100 + (int)(after - values) * 10 + (int)(again - values);
}

int main(void)
{
    return test(0, 1);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
