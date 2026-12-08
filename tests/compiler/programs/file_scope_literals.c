/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x1CF0F61
// File-scope compound literals are static objects that only data refers to.
// gp: 10 * 10000 + 20 * 100 + 30 = 102030. sp: 3 * 10 + 4 = 34. (102030 - 102000) * 100 + 34
// = 3034. pp reaches a literal through another literal: 7, giving 30347. names[0][1] is 'i'
// (105), a string reached only through a literal: 30347105 = 0x1CF0F61.
struct P {
    int x, y;
};

int *gp = (int[]){ 10, 20, 30 };
struct P *sp = &(struct P){ 3, 4 };
int **pp = (int *[]){ (int[]){ 7 }, 0 };
char **names = (char *[]){ "hi" };

int main(void)
{
    int r = (gp[0] * 10000 + gp[1] * 100 + gp[2] - 102000) * 100 + sp->x * 10 + sp->y;

    r = r * 10 + **pp;
    return r * 1000 + names[0][1];
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
