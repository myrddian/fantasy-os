/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x7EA0
// A backedge carries old through a block that also exits. The outgoing copy for the exit
// must preserve the other successor's argument even when no operation reads it in that block.

int one = 1;

static int passed(int i, int n)
{
    int old = 0;
    int result;

    goto header;
back:
    result = old;
    if (i > n)
        goto end;
header:
    old = i;
    i += 3;
    if (i == -5) {
        result = 7;
        goto end;
    }
    goto back;
end:
    return result * 100 + i;
}

static int passed_again(int i, int n)
{
    int old = 0;
    int result = 0;

    goto header;
back:
    if (i > n) {
        result = old;
        goto end;
    }
    if (i == -7) {
        result = i;
        goto end;
    }
header:
    old = i;
    i += 3;
    goto back;
end:
    return result * 100 + i;
}

int main(void)
{
    return passed(one, 10 * one) * 31 + passed_again(one, 10 * one);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
