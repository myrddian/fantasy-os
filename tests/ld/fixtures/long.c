/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// A library object for pair.c with function names of 23 bytes, the kernel's export limit, and
// of 24 bytes, one over it, so --export of the second is an error.
int a_name_of_twenty_three_(void)
{
    return 23;
}

int a_name_of_twenty_four_by(void)
{
    return 24;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
