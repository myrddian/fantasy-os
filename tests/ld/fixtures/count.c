/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// A library object for main.c and pair.c. Its static counter and step have the same names as
// statics in main.c and table.c, and each object keeps its own.
static int counter = 10;

static int step(void)
{
    return 1;
}

int bump(void)
{
    counter += step();
    return counter;
}

int add(int a, int b)
{
    return a + b;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
