/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

/* Every statement kind. */
int sum_to(int n)
{
    int total = 0;
    int i;

    for (i = 1; i <= n; i++) {
        total += i;
    }
    for (int j = 0; j < 3; ++j) {
        if (j == 1) {
            continue;
        }
        total -= j;
    }
    while (total > 1000) {
        total /= 2;
    }
    do {
        total++;
    } while (total < 0);
    for (;;) {
        break;
    }
    return total;
}

int classify(int c)
{
    int result = 0;

    switch (c) {
    case 'a':
    case 'e':
        result = 1;
        break;
    case 'z' - 1:
        result = 2;
        /* fall through */
    default:
        result += 3;
        break;
    case -1:
        return -1;
    }
    switch (c) {
        int inside;
    case 0:
        inside = 1;
        result += inside;
    }
    switch ((unsigned char)c) case 7: result = 7;
    return result;
}

int jumps(int n)
{
    int count = 0;

top:
    count++;
    if (count < n)
        goto top;
    else if (count > 100)
        goto done;
    while (n-- > 0) {
        if (n == 3)
            break;
        ;
    }
done:
    return count;
}

void nothing(void)
{
    return;
}

int expressions(int a, unsigned b, char *p, int *q)
{
    int x = a;
    long l = 1;
    char c = 'x';
    _Bool ok = p;
    int arr[3];
    int *end = q + 3;

    x += 2; x -= 1; x *= 3; x /= 2; x %= 5;
    x <<= 1; x >>= 1; x &= 7; x |= 8; x ^= 1;
    p += 1; p -= 1; q++; --q;
    c++; ok--; ok = !ok;
    x = a < b ? a : (int)b;
    x = (a, b, x);
    x = end - q;
    x = p != 0 && q == 0 || !p;
    x = sizeof(int) + sizeof x + sizeof(arr) / sizeof arr[0];
    x = -x + ~x + +x;
    l = l * x + (long)b;
    arr[0] = 1;
    0[arr] = 2;
    *(arr + 1) = *arr;
    p = (char *)q;
    q = (void *)0;
    q = 0;
    x = q ? *q : x;
    x = p == (void *)q;
    return x + (int)l + c + ok + (p < (char *)end);
}

const char *function_name(void)
{
    return __func__;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
