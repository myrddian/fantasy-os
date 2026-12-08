/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// vi's search: /TEXT and Return looks forward from the cursor for the literal TEXT, with the
// tools' matcher (match.HC), and n looks again for the last TEXT. A search wraps at the end of the
// file to its start, and ends at the cursor, so a match at the cursor alone is found only after
// the whole file. The cursor moves to the first byte of the match, or stays and the status line
// says not found.
#ifndef VI_SEARCH_HC
#define VI_SEARCH_HC

#include "buffer.HC"
#include "view.HC"
#include "ex.HC"
#include "../match.HC"

static U8 SearchText[EX_MAX + 1]; // the last TEXT, empty before the first search

// The first column from col on, up to last, where line at holds the TEXT, or VIEW_NONE.
static U32 SearchLine(U32 at, U32 col, U32 last)
{
    U32 length;
    U8 *text = BufLine(at, &length);
    U32 size = strlen(SearchText);

    for (; col <= last && col + size <= length; col++) {
        if (MatchHolds(text + col, size, SearchText, size, false)) {
            return col;
        }
    }
    return VIEW_NONE;
}

// Looks for the TEXT after the cursor, on to the end of the file and then from its start back to
// the cursor, and moves the cursor to it.
static U0 SearchNext()
{
    U32 count = BufCount();
    U32 k;

    if (SearchText[0] == 0) {
        return;
    }
    for (k = 0; k <= count; k++) {
        U32 at = (Buf.line + k) % count;
        U32 from = k == 0 ? Buf.col + 1 : 0;
        U32 last = k == count ? Buf.col : VIEW_NONE;
        U32 col = SearchLine(at, from, last);

        if (col != VIEW_NONE) {
            Buf.line = at;
            Buf.col = col;
            return;
        }
    }
    ViewSay("not found");
}

// / reads a TEXT and looks for it, where an empty one is the last TEXT again, and n looks for the
// last TEXT again.
static U0 SearchKey(U32 c)
{
    U8 text[EX_MAX + 1];

    if (c == '/') {
        if (!ExRead('/', text)) {
            return;
        }
        if (text[0] != 0) {
            strcpy(SearchText, text);
        }
    }
    SearchNext();
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
