/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

/* The second file of multi_file.c. */
struct point { int x, y; };
struct node { struct node *next; struct point at; };

struct node head = { &head, { 1, 2 } };
extern int shared_counter;
static int helper(void) { return 2; }
int b_only = 3;

struct point origin(void)
{
    struct point p = { 0, 0 };

    shared_counter += helper();
    return p;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
