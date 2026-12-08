/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// A library object for main.c: function pointers in .data to its own and another object's
// .text, a .bss array and a .data word that holds an address into it with an addend.
int bump(void);

static int step(void)
{
    return 1000;
}

int (*ops[2])(void) = { bump, step };
int scratch[8];
int *third = &scratch[3];

int table_sum(void)
{
    int sum = 0;
    int i;

    for (i = 0; i < 2; i++) {
        sum += ops[i]();
    }
    return sum;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
