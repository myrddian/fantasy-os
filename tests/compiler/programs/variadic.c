/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x569D
// sum(4, 1, 2, 3, 4) = 10, sum(2, sum(2, 5, 6), 1) = 12, sum(0) = 0, a = 22.
// mixed("ipu", 1, (struct P){9, 2}, 3u): 1, then 1 * 10 + 9 - 2 = 17, then 173.
// 22 * 1000 + 173 + 0 = 22173 = 0x569D.
typedef __builtin_va_list va_list;
#define va_start(ap, last) __builtin_va_start(ap, last)
#define va_arg(ap, type) __builtin_va_arg(ap, type)
#define va_end(ap) __builtin_va_end(ap)

struct P {
    int x, y;
};

int sum(int n, ...)
{
    va_list ap;
    int s = 0;

    va_start(ap, n);
    while (n-- > 0) {
        s += va_arg(ap, int);
    }
    va_end(ap);
    return s;
}

int mixed(const char *fmt, ...)
{
    va_list ap;
    int r = 0;

    va_start(ap, fmt);
    for (; *fmt; fmt++) {
        if (*fmt == 'i') {
            r = r * 10 + va_arg(ap, int);
        } else if (*fmt == 'p') {
            struct P p = va_arg(ap, struct P);

            r = r * 10 + p.x - p.y;
        } else if (*fmt == 'u') {
            r = r * 10 + (int)va_arg(ap, unsigned);
        }
    }
    va_end(ap);
    return r;
}

int main(void)
{
    int a = sum(4, 1, 2, 3, 4) + sum(2, sum(2, 5, 6), 1);
    int b = sum(0);
    int c = mixed("ipu", 1, (struct P){ 9, 2 }, 3u);

    return a * 1000 + c + b;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
