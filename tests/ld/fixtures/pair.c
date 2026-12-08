/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x4BC
// The program object of a two-object program with count.c.
int bump(void);
int add(int a, int b);

static int counter = 1;

int main(void)
{
    counter = add(counter, bump());
    return counter * 100 + bump();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
