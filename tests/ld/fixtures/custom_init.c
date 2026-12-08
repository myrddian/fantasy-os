/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 42
// A program-owned C library entry leaves the linked heap unavailable.
#include <stdlib.h>

void __cc_libc_init(void)
{
}

int main(void)
{
    int value = 0;

    if (malloc(16) != NULL || calloc(2, 16) != NULL || realloc(NULL, 32) != NULL) {
        return 1;
    }
    if (realloc(&value, 32) != NULL) {
        return 2;
    }
    free(&value);
    return 42;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
