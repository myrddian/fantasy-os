/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x18
// Names used only inside sizeof need no definition (C99 6.9p5): 4 + 4 + 4 + 12 = 24.
extern int x;
extern int arr[];
int f(void);
static int g(void);

int main(void)
{
    return (int)(sizeof x + sizeof(f()) + sizeof arr[0] + sizeof(int[3]) + sizeof(g()) - 4);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
