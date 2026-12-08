/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef TEXT_LINE_HC
#define TEXT_LINE_HC

#include "tool.HC"

// Prints the length bytes at line, which end at a NUL the file may hold: each run between NULs,
// and nothing for the NULs.
static U0 ToolPrintLine(U8 *line, U32 length)
{
    U8 *end = line + length;

    *end = 0;
    while (line < end) {
        "%s", line;
        line += strlen(line) + 1;
    }
    "\n";
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
