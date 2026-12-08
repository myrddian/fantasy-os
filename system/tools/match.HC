/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// The tools' literal substring match (ADR 0015), shared by grep and more: no regular expressions,
// and a line may hold NULs. Static, as tool.HC's helpers are.
#ifndef MATCH_HC
#define MATCH_HC

#include "tool.HC"

static U32 MatchFold(U32 c, Bool fold)
{
    return fold && c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

// Whether the length bytes at line hold the pattern. fold ignores ASCII case.
static Bool MatchHolds(const U8 *line, U32 length, const U8 *pattern, U32 pattern_length, Bool fold)
{
    U32 start;
    U32 i;

    for (start = 0; start + pattern_length <= length; start++) {
        for (i = 0; i < pattern_length; i++) {
            if (MatchFold(line[start + i], fold) != MatchFold(pattern[i], fold)) {
                break;
            }
        }
        if (i == pattern_length) {
            return true;
        }
    }
    return false;
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
