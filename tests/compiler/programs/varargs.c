/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x48
// screen: x=72 [ab]
// sum(5, 1..5) = 15, sum(0) = 0, sum(3, 100, -50, 7) = 57, total 72 = 0x48.
// say forwards its variadic arguments to cons32_vprint through a va_list: "x=72 [ab]".
#include <cons32.h>
#include <stdarg.h>

static int sum(int n, ...)
{
    va_list ap;
    int total = 0;

    va_start(ap, n);
    while (n-- > 0) {
        total += va_arg(ap, int);
    }
    va_end(ap);
    return total;
}

static void say(const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    cons32_vprint(fmt, ap);
    va_end(ap);
}

int main(void)
{
    int total = sum(5, 1, 2, 3, 4, 5) + sum(0) + sum(3, 100, -50, 7);

    say("x=%d [%s]", total, "ab");
    return total;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
