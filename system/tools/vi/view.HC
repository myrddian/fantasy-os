/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// vi's screen: rows 0 to rows - 1 show the buffer from its top row and the last row is the status
// line. A line takes as many rows as its cells need, at least one, where a tab spans the cells to
// the next multiple of 8 and every other byte one cell, shown as itself from 20 to 7E and as ?
// otherwise. A row past the last line shows ~. The top of the screen is segment ViewTopSeg of line
// ViewTop, where segment k of a line holds its cells from k times the width on.
#ifndef VI_VIEW_HC
#define VI_VIEW_HC

#include "buffer.HC"

#define VIEW_TEXT 0x07   // light gray on black, the console's own colours
#define VIEW_STATUS 0x70 // black on light gray
#define VIEW_STATUS_MAX 300 // a status line before it is cut: a 255-byte name and the position
#define VIEW_TAB 8
#define VIEW_NONE 0xFFFFFFFF
#define VI_NORMAL 0
#define VI_INSERT 1

static U32 ViewWidth;
static U32 ViewRows; // the rows that show the buffer, the screen's less the status line
static U32 ViewTop;
static U32 ViewTopSeg;
static U32 ViewMode; // VI_NORMAL or VI_INSERT, for the status line
static U8 ViewMessage[VIEW_STATUS_MAX + 1]; // shown on the status line until the next key, or empty
// What the text rows show, once drawn: the top, the buffer after its edits and the extra row.
static Bool ViewShown;
static U32 ViewShownTop;
static U32 ViewShownTopSeg;
static U32 ViewShownEdits;
static U32 ViewShownExtra; // the line with the cursor's extra row, or VIEW_NONE
static U32 ViewShownLine; // the cursor's line, the rows it took and the buffer's line count
static U32 ViewShownRows;
static U32 ViewShownCount;

static U0 ViewInit()
{
    I32 width;
    I32 height;

    ConSize(&width, &height);
    ViewWidth = width;
    ViewRows = height - 1;
}

// The cell that byte i of a line starts at, after the cells of the bytes before it.
static U32 ViewCell(const U8 *text, U32 i)
{
    U32 cell = 0;
    U32 k;

    for (k = 0; k < i; k++) {
        cell += text[k] == '\t' ? VIEW_TAB - cell % VIEW_TAB : 1;
    }
    return cell;
}

// Whether the cursor sits past the last cell of its line at the start of a row of its own, as it
// may in insert mode, so the line takes one more row.
static Bool ViewExtraRow()
{
    U32 length;
    U8 *text = BufLine(Buf.line, &length);
    U32 cells = ViewCell(text, length);

    return cells > 0 && cells % ViewWidth == 0 && ViewCell(text, Buf.col) == cells;
}

// The rows line at takes: one at least, and one more for the cursor's extra row.
static U32 ViewSegments(U32 at)
{
    U32 length;
    U8 *text = BufLine(at, &length);
    U32 cells = ViewCell(text, length);
    U32 segs = cells == 0 ? 1 : (cells + ViewWidth - 1) / ViewWidth;

    return at == Buf.line && ViewExtraRow() ? segs + 1 : segs;
}

// The segment of its line that the cursor is on.
static U32 ViewCursorSeg()
{
    U32 length;
    U8 *text = BufLine(Buf.line, &length);

    return ViewCell(text, Buf.col) / ViewWidth;
}

// The rows from the top of the screen to the cursor's row: 0 when it is the top row.
static U32 ViewRowsToCursor()
{
    U32 rows = ViewCursorSeg() - ViewTopSeg;
    U32 at;

    for (at = ViewTop; at < Buf.line; at++) {
        rows += ViewSegments(at);
    }
    return rows;
}

// Moves the top so that the cursor's row is on the screen: up to the cursor's line when the
// cursor is above it, else down a line at a time until the cursor's row fits.
static U0 ViewScroll()
{
    if (Buf.line < ViewTop || (Buf.line == ViewTop && ViewCursorSeg() < ViewTopSeg)) {
        ViewTop = Buf.line;
        ViewTopSeg = 0;
    }
    if (Buf.line - ViewTop > ViewRows) {
        ViewTop = Buf.line - ViewRows; // a line takes a row at least, so the lines skipped are off
        ViewTopSeg = 0;
    }
    while (ViewRowsToCursor() >= ViewRows) {
        if (ViewTop < Buf.line) {
            ViewTop++;
            ViewTopSeg = 0;
        } else {
            ViewTopSeg++;
        }
    }
}

// Draws cell number cell of a line whose segment seg is on row y, when it is on the screen.
static U0 ViewPut(U32 cell, U32 seg, U32 y, U8 ch)
{
    U32 row = cell / ViewWidth;

    if (row >= seg && y + row - seg < ViewRows) {
        ConPutAt(cell % ViewWidth, y + row - seg, ch, VIEW_TEXT);
    }
}

// Draws line at from its segment seg on, from row y. Returns the row after the last it drew.
static U32 ViewLine(U32 at, U32 seg, U32 y)
{
    U32 length;
    U8 *text = BufLine(at, &length);
    U32 end = (seg + ViewRows) * ViewWidth; // no cell from here on reaches the screen
    U32 segs = ViewSegments(at);
    U32 cell = 0;
    U32 i;

    for (i = 0; i < length && cell < end; i++) {
        U8 c = text[i];
        U32 span = c == '\t' ? VIEW_TAB - cell % VIEW_TAB : 1;

        for (; span > 0; span--) {
            ViewPut(cell++, seg, y, c == '\t' ? ' ' : c >= ' ' && c <= '~' ? c : '?');
        }
    }
    for (; cell < segs * ViewWidth && cell < end; cell++) {
        ViewPut(cell, seg, y, ' ');
    }
    return y + segs - seg;
}

// Writes text, cut at the width, on the status line and blanks the rest of it.
static U0 ViewStatusText(const U8 *text)
{
    U32 length = strlen(text);
    U32 x;

    for (x = 0; x < ViewWidth; x++) {
        ConPutAt(x, ViewRows, x < length ? text[x] : ' ', VIEW_STATUS);
    }
}

// Appends text to the status at out, which has room for VIEW_STATUS_MAX bytes and a NUL.
static U0 ViewAppend(U8 *out, const U8 *text)
{
    U32 at = strlen(out);
    U32 length = strlen(text);

    if (at + length > VIEW_STATUS_MAX) {
        length = VIEW_STATUS_MAX - at;
    }
    memcpy(out + at, text, length);
    out[at + length] = 0;
}

static U0 ViewAppendNumber(U8 *out, U32 value)
{
    U8 digits[11];
    U32 at = sizeof(digits) - 1;

    digits[at] = 0;
    do {
        digits[--at] = '0' + value % 10;
        value /= 10;
    } while (value > 0);
    ViewAppend(out, digits + at);
}

// Shows text on the status line until the next key.
static U0 ViewSay(const U8 *text)
{
    ViewMessage[0] = 0;
    ViewAppend(ViewMessage, text);
}

// The status line: the message, -- INSERT -- in insert mode, else NAME [+] LINE,COL.
static U0 ViewStatus()
{
    U8 status[VIEW_STATUS_MAX + 1];

    status[0] = 0;
    if (ViewMessage[0] != 0) {
        ViewAppend(status, ViewMessage);
    } else if (ViewMode == VI_INSERT) {
        ViewAppend(status, "-- INSERT --");
    } else {
        if (Buf.name[0] != 0) {
            ViewAppend(status, ToolBase(Buf.name));
        } else {
            ViewAppend(status, "[No Name]");
        }
        ViewAppend(status, Buf.changed ? " [+] " : " ");
        ViewAppendNumber(status, Buf.line + 1);
        ViewAppend(status, ",");
        ViewAppendNumber(status, Buf.col + 1);
    }
    ViewStatusText(status);
}

// Draws a row past the last line: ~ in column 0, then blanks.
static U0 ViewTilde(U32 y)
{
    U32 x;

    for (x = 0; x < ViewWidth; x++) {
        ConPutAt(x, y, x == 0 ? '~' : ' ', VIEW_TEXT);
    }
}

// Draws the text rows from the top, then ~ on each row past the last line.
static U0 ViewText()
{
    U32 at;
    U32 y = ViewLine(ViewTop, ViewTopSeg, 0);

    for (at = ViewTop + 1; at < BufCount() && y < ViewRows; at++) {
        y = ViewLine(at, 0, y);
    }
    for (; y < ViewRows; y++) {
        ViewTilde(y);
    }
}

// Whether the one change since the text rows were drawn was to the cursor's line alone, which
// still takes the rows it took, rows, on a screen with the same top. A change that keeps the line
// count and the cursor's line is one to that line: x, dd on the only line, and in insert mode a
// character or a Backspace within the line.
static Bool ViewLineOnly(U32 rows)
{
    return ViewShown && ViewShownTop == ViewTop && ViewShownTopSeg == ViewTopSeg &&
           ViewShownEdits + 1 == Buf.edits && ViewShownLine == Buf.line &&
           ViewShownCount == BufCount() && ViewShownRows == rows;
}

// Redraws the screen, scrolled to show the cursor, then the status line, and puts the cursor on
// its cell. The text rows are drawn again only when the top, the buffer or the cursor's extra row
// changed since they were drawn, because a full screen costs a ConPutAt for each of 2,320 cells,
// and after a change to the cursor's line alone only that line is drawn again.
static U0 ViewDraw()
{
    U32 extra;
    U32 rows;
    U32 seg;
    U32 length;
    U8 *text;

    ViewScroll();
    extra = ViewExtraRow() ? Buf.line : VIEW_NONE;
    rows = ViewSegments(Buf.line);
    if (ViewLineOnly(rows)) {
        seg = Buf.line == ViewTop ? ViewTopSeg : 0;
        ViewLine(Buf.line, seg, ViewRowsToCursor() - (ViewCursorSeg() - seg));
    } else if (!ViewShown || ViewShownTop != ViewTop || ViewShownTopSeg != ViewTopSeg ||
               ViewShownEdits != Buf.edits || ViewShownExtra != extra) {
        ViewText();
    }
    ViewShown = true;
    ViewShownTop = ViewTop;
    ViewShownTopSeg = ViewTopSeg;
    ViewShownEdits = Buf.edits;
    ViewShownExtra = extra;
    ViewShownLine = Buf.line;
    ViewShownRows = rows;
    ViewShownCount = BufCount();
    ViewStatus();
    text = BufLine(Buf.line, &length);
    ConGoto(ViewCell(text, Buf.col) % ViewWidth, ViewRowsToCursor());
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
