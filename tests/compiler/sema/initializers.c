/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

/* Initializers: designators, brace elision, strings and compound literals. */
struct point { int x, y; };
struct rect { struct point a, b; int tag; };

int sparse[] = { [5] = 1, [2] = 7, 8 };
_Static_assert(sizeof sparse == 24, "highest designated index sets the length");
int elided[2][3] = { 1, 2, 3, 4 };
int braced[][2] = { { 1, 2 }, { 3 }, 4, 5 };
_Static_assert(sizeof braced == 24, "three rows");
struct rect r1 = { { 1, 2 }, { 3, 4 }, 5 };
struct rect r2 = { 1, 2, 3, 4, 5 };
struct rect r3 = { .b = { .y = 9 }, .a.x = 1, 2, .tag = 6 };
struct rect r4 = { .b.x = 1, 2, 3 };
char text[] = "abc";
_Static_assert(sizeof text == 4, "string sets the length");
char exact[3] = "abc";
char padded[8] = { "hi" };
unsigned char bytes[4] = "ab";
const char *words[] = { "a", "bc", 0 };
struct point *origin = &(struct point){ 0, 0 };
int *ints = (int[]){ 1, 2, 3 };
int scalar_braces = { 4 };
struct point points[] = { [1].y = 2, [0] = { 1 } };
_Static_assert(sizeof points == 16, "two points");
int *address = &sparse[3];
char *offset_string = "xyz" + 1;
unsigned long cast_address = (unsigned long)&r1;
union { int i; char c; } u1 = { .c = 1 };

int locals(int n)
{
    struct point p = { .y = n, .x = n + 1 };
    struct point q = p;
    int a[4] = { n, [3] = n * 2 };
    char s[] = "local";
    struct rect r = { p, q, n };
    int len = (int)sizeof s;
    static int calls = 1;
    struct point *cp = &(struct point){ n, n };

    calls++;
    p = (struct point){ .x = 1 };
    return p.x + q.y + a[3] + len + r.tag + cp->x + ((int[]){ 4, 5 })[1];
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
