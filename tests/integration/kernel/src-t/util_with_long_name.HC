/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// /SRC/T/util_with_long_name.HC, a library object with a name too long for 8.3 (FAT v2).
// answer.h is found through -I INC.
#include "answer.h"

U0 Greet(U8 *name)
{
    "Hello from %s, linked on CONS-32\n", name;
}

I32 Twice(I32 x)
{
    return x * UTIL_FACTOR;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
