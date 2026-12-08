/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x2A
// The startup passes argc 0 and a null argv, and an object's elflink stub argc 0 and an argv of
// one null entry: either way 40 + 0 + 1 * 2 = 42.
int main(int argc, char **argv)
{
    return 40 + argc + (argv == 0 || argv[argc] == 0) * 2;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
