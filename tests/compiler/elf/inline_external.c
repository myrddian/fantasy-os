/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

/* external_step can call back into recursive_step from another object. */
extern int external_step(int n);

__always_inline int recursive_step(int n)
{
    return n > 0 ? external_step(n - 1) : 3;
}

int driver(int n)
{
    return recursive_step(n);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
