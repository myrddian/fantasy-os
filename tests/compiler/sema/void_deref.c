/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

/* *p on a void * is valid when its value is not used as a value (C99 6.5.3.2). */
void *v;
const volatile void *cv;

void *touch(void)
{
    (void)*v;
    *v;
    (void)*cv;
    return &*v;
}

const volatile void *same = &*(const volatile void *)0;

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
