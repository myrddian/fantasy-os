/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>

/* Calls Twice, which EXPORT exports, through its shim. It returns 1 if the first call gives the
 * wrong answer. Otherwise it sleeps past EXPORT's exit, so the second call reaches the withdrawn
 * shim and the task ends with exit code -10. */

int Twice(int x);

int main(void)
{
    if (Twice(21) != 42) {
        return 1;
    }
    TaskSleep(600);
    Twice(1);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
