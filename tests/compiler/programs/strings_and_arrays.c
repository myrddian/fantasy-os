/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0xCB978420
// Strings and arrays (C99 6.4.4.4, 6.4.5, 6.7.8, 6.3.2.1): literal sizes and escapes, adjacent
// literal concatenation, char array initialization from literals (with and without room for the
// terminator), character constants of a signed char, static and automatic array initializers,
// multidimensional arrays, decay of array parameters, and the string.h functions on bytes above
// 0x7F. Expected values are derived by hand beside each check.
// There are 66 checks, all matching: (31^66 - 1) / 30 mod 2^32 = 0xCB978420 (check.h).
#include "check.h"

#include <string.h>

static int g_nums[6] = {1, 2, [4] = 5};
static const char *const g_names[] = {"zero", "one", "two"};
static char g_grid[2][3] = {"ab", "cd"};
static int g_m[2][3] = {{1, 2, 3}, {4, 5, 6}};
static char g_buf[16];

static int id(int x)
{
    return x;
}

/* h = h * 31 + byte, over the bytes before the terminator. */
static unsigned hash(const char *s)
{
    unsigned h = 0;

    while (*s != 0) {
        h = h * 31u + (unsigned char)*s++;
    }
    return h;
}

static unsigned param_size(int a[10])
{
    return sizeof a;
}

static void reverse(char *s)
{
    char *e = s + strlen(s);

    while (s < --e) {
        char t = *s;

        *s++ = *e;
        *e = t;
    }
}

static void literals(void)
{
    const char *s = "abcdef" + 2;

    check(sizeof("abc"), 4);
    check("abc"[1], 'b');
    check(sizeof("\x41\101\n\0z"), 6);
    check("\x41\101\n\0z"[1], 'A');
    check("\x41\101\n\0z"[2], 10);
    check("\x41\101\n\0z"[3], 0);
    check("\x41\101\n\0z"[4], 'z');
    check(sizeof("ab" "cd"), 5);
    check(("ab" "cd")[2], 'c');
    check("\xff"[0], -1);
    check((unsigned char)"\xff"[0], 255);
    check(*s, 'c');
    check(s[-1], 'b');
    check(strlen(s), 4);
    check(hash("CONS"), 2074417); /* ((67 * 31 + 79) * 31 + 78) * 31 + 83 */
}

static void char_constants(void)
{
    check('\0', 0);
    check('\'', 39);
    check('\\', 92);
    check('\x7f', 127);
    check('\377', -1);  /* the value of a char with bits FF, converted to int */
    check('\200', -128);
    check(sizeof 'a', 4);
    check('a' + 1, 98);
}

static void char_arrays(void)
{
    char hello[] = "hello";
    char hi[8] = "hi";
    char abc[3] = "abc";
    char buf[12];

    check(sizeof hello, 6);
    hello[0] = 'j';
    check(hash(hello), 101009364); /* "jello": 106 101 108 108 111 */
    check(hello[5], 0);
    check(hi[2] + hi[7], 0);
    check(sizeof abc, 3);
    check(abc[2], 'c');
    strcpy(buf, "ab");
    strcat(buf, "cde");
    check(strlen(buf), 5);
    reverse(buf);
    check(strcmp(buf, "edcba"), 0);
    reverse(hi);
    check(hi[0] * 256 + hi[1], 0x6968); /* "ih" */
}

/* string.h compares bytes as unsigned char (7.21.4). */
static void comparisons(void)
{
    check(strcmp("abc", "abd") < 0, 1);
    check(strcmp("abd", "abc") > 0, 1);
    check(strcmp("ab", "abc") < 0, 1);
    check(strcmp("\x80", "\x01") > 0, 1);
    check(memcmp("\xfe", "\x7f", 1) > 0, 1);
    check(strncmp("abcx", "abcy", 3), 0);
    check(*strchr("hello", 'l'), 'l');
    check(strchr("hello", 'z') == NULL, 1);
    memset(g_buf, 0x7E, 4);
    check(g_buf[3], 0x7E);
    check(g_buf[4], 0);
    memcpy(g_buf + 1, "\x81\x82", 2);
    check(g_buf[2], -126); /* 0x82 - 0x100 */
    check((unsigned char)g_buf[1], 0x81);
}

static void static_arrays(void)
{
    int *p = &g_m[0][0];
    int k;
    int h = 0;

    check(g_nums[1], 2);
    check(g_nums[3], 0);
    check(g_nums[4], 5);
    check(g_nums[5], 0);
    check(sizeof g_nums / sizeof g_nums[0], 6);
    check(g_names[2][1], 'w');
    check(strlen(g_names[0]), 4);
    check(sizeof g_names, 12);
    check(g_grid[1][1], 'd');
    check(g_grid[0][2], 0);
    check(p[5], 6);
    check(g_m[1][0], 4);
    for (k = 0; k < 6; k++) {
        h = h * 10 + p[k];
    }
    check(h, 123456);
    check(param_size(g_nums), 4);
    check(sizeof g_m[1], 12);
}

static void auto_arrays(void)
{
    int a[5] = {id(9), id(8)};
    char m[2][4] = {{'a'}, "xyz"};
    int counts[3] = {0};
    const char *t = "Mixed Case 42";
    int k;

    check(a[0] * 10 + a[1], 98);
    check(a[2] + a[3] + a[4], 0);
    check(m[0][0], 'a');
    check(m[0][1] + m[0][3], 0);
    check(m[1][2], 'z');
    check(m[1][3], 0);
    for (k = 0; t[k] != 0; k++) {
        if (t[k] >= 'a' && t[k] <= 'z') {
            counts[0]++;
        } else if (t[k] >= 'A' && t[k] <= 'Z') {
            counts[1]++;
        } else {
            counts[2]++;
        }
    }
    check(counts[0] * 100 + counts[1] * 10 + counts[2], 724); /* ixedase, MC, two spaces and 42 */
}

int main(void)
{
    literals();
    char_constants();
    char_arrays();
    comparisons();
    static_arrays();
    auto_arrays();
    return (int)check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
