/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

/* One program of two files: external objects and functions are shared, static ones are not,
 * and struct types with the same tag and members in different files are compatible. */
// with: units/multi_file_b.c
struct point { int x, y; };
struct node { struct node *next; struct point at; };

extern struct node head;
int shared_counter = 1;
struct point origin(void);
static int helper(void) { return 1; }
extern int b_only;

int use_b(void)
{
    struct point p = origin();
    struct node *n = head.next;

    p = head.at;
    return p.x + n->at.y + helper() + b_only;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
