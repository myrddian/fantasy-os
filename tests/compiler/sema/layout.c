/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

/* Struct and union layout on CONS-32: alignment is the largest member alignment. */
#define offsetof(type, member) ((unsigned)&((type *)0)->member)

struct ci { char c; int i; };
struct sc { short s; char c; };
struct mixed { char a; short b; char c; int d; char e; };
struct nested { char c; struct sc inner; char tail[3]; };
union u { char c[5]; int i; };
struct flex { int n; char data[]; };

_Static_assert(sizeof(struct ci) == 8, "char then int");
_Static_assert(offsetof(struct ci, i) == 4, "int is 4-aligned");
_Static_assert(sizeof(struct sc) == 4, "short then char");
_Static_assert(offsetof(struct mixed, b) == 2, "b");
_Static_assert(offsetof(struct mixed, c) == 4, "c");
_Static_assert(offsetof(struct mixed, d) == 8, "d");
_Static_assert(offsetof(struct mixed, e) == 12, "e");
_Static_assert(sizeof(struct mixed) == 16, "mixed");
_Static_assert(offsetof(struct nested, inner) == 2, "inner is 2-aligned");
_Static_assert(offsetof(struct nested, tail) == 6, "tail");
_Static_assert(sizeof(struct nested) == 10, "nested");
_Static_assert(sizeof(union u) == 8, "union rounds 5 up to 4-alignment");
_Static_assert(offsetof(struct flex, data) == 4, "flexible member");
_Static_assert(sizeof(struct flex) == 4, "flexible member adds nothing");
_Static_assert(sizeof(char) == 1 && sizeof(short) == 2 && sizeof(int) == 4, "widths");
_Static_assert(sizeof(long) == 4 && sizeof(void *) == 4 && sizeof(_Bool) == 1, "widths");
_Static_assert(sizeof(int (*)(void)) == 4 && sizeof(char[3][5]) == 15, "derived");
_Static_assert(sizeof(struct { char c; }) == 1, "single char");
_Static_assert(sizeof(enum { A, B }) == 4, "enum is int");

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
