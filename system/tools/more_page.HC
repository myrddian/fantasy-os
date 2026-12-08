/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// more's page: the file's line index, the rows its lines wrap into and the drawn screen. The top
// of the page is a row, segment seg of line line, where segment k of a line holds its bytes from
// k times the width on. The last screen row is the status line.
#ifndef MORE_PAGE_HC
#define MORE_PAGE_HC

#include "tool.HC"

#define MORE_PATTERN_MAX 64
#define MORE_TEXT 0x07   // light gray on black, the console's own colours
#define MORE_STATUS 0x70 // black on light gray
#define MORE_STATUS_MAX 300 // a status line before it is cut: a 255-byte name and two numbers

class Pager {
    const U8 *name; // the FILE operand, as given
    U8 *text;
    U32 *starts; // line i is the bytes from starts[i] to starts[i + 1] - 1, without its newline
    U32 count;
    U32 width;
    U32 rows; // the page's rows, the screen's less the status line
    U32 line;
    U32 seg;
    U8 *message; // shown in place of the position until the next key, or NULL
    U8 pattern[MORE_PATTERN_MAX + 1]; // the last search, or empty
};

// Indexes the size bytes of p->text into lines. A newline ends a line, and the file's last
// newline starts no line after it, so an empty file has none. Returns false for no memory.
static Bool MoreIndex(class Pager *p, U32 size)
{
    U32 limit = size > 0 && p->text[size - 1] == '\n' ? size - 1 : size;
    U32 n = 0;
    U32 i;

    p->count = size > 0;
    for (i = 0; i < limit; i++) {
        p->count += p->text[i] == '\n';
    }
    p->starts = malloc((p->count + 1) * sizeof(U32));
    if (p->starts == NULL) {
        return false;
    }
    if (p->count > 0) {
        p->starts[n++] = 0;
    }
    for (i = 0; i < limit; i++) {
        if (p->text[i] == '\n') {
            p->starts[n++] = i + 1;
        }
    }
    p->starts[n] = limit + 1;
    return true;
}

static U32 MoreLength(class Pager *p, U32 line)
{
    return p->starts[line + 1] - 1 - p->starts[line];
}

// The rows line takes: one for an empty line.
static U32 MoreSegments(class Pager *p, U32 line)
{
    U32 length = MoreLength(p, line);

    return length == 0 ? 1 : (length + p->width - 1) / p->width;
}

// Moves the row at *line, *seg to the next row. Returns false, moving nothing, at the last row.
static Bool MoreForward(class Pager *p, U32 *line, U32 *seg)
{
    if (*seg + 1 < MoreSegments(p, *line)) {
        *seg += 1;
        return true;
    }
    if (*line + 1 < p->count) {
        *line += 1;
        *seg = 0;
        return true;
    }
    return false;
}

// Moves the row at *line, *seg to the one before. Returns false, moving nothing, at the first.
static Bool MoreBack(class Pager *p, U32 *line, U32 *seg)
{
    if (*seg > 0) {
        *seg -= 1;
        return true;
    }
    if (*line > 0) {
        *line -= 1;
        *seg = MoreSegments(p, *line) - 1;
        return true;
    }
    return false;
}

// Whether the page shows the file's last row, so no row follows it.
static Bool MoreAtEnd(class Pager *p)
{
    U32 line = p->line;
    U32 seg = p->seg;
    U32 i;

    if (p->count == 0) {
        return true;
    }
    for (i = 0; i < p->rows; i++) {
        if (!MoreForward(p, &line, &seg)) {
            return true;
        }
    }
    return false;
}

// Writes the length bytes at bytes on row y, as they are, then blanks to the width.
static U0 MoreRow(class Pager *p, U32 y, const U8 *bytes, U32 length, U8 attr)
{
    U32 x;

    for (x = 0; x < p->width; x++) {
        ConPutAt(x, y, x < length ? bytes[x] : ' ', attr);
    }
}

// Draws text on the status line, cut at the width, with the cursor after it.
static U0 MoreStatus(class Pager *p, const U8 *text)
{
    U32 length = strlen(text);

    if (length > p->width - 1) {
        length = p->width - 1;
    }
    MoreRow(p, p->rows, text, length, MORE_STATUS);
    ConGoto(length, p->rows);
}

// Appends text to the status at out, which has room for MORE_STATUS_MAX bytes and a NUL.
static U0 MoreAppend(U8 *out, const U8 *text)
{
    U32 at = strlen(out);
    U32 length = strlen(text);

    if (at + length > MORE_STATUS_MAX) {
        length = MORE_STATUS_MAX - at;
    }
    memcpy(out + at, text, length);
    out[at + length] = 0;
}

static U0 MoreAppendNumber(U8 *out, U32 value)
{
    U8 digits[11];
    U32 at = sizeof(digits) - 1;

    digits[at] = 0;
    do {
        digits[--at] = '0' + value % 10;
        value /= 10;
    } while (value > 0);
    MoreAppend(out, digits + at);
}

// Draws the status line: FILE  LINE/TOTAL, where LINE is the last line on the page, with (END)
// after it when the page reaches the end; or the message in its place.
static U0 MorePosition(class Pager *p, U32 last, Bool end)
{
    U8 status[MORE_STATUS_MAX + 1];

    if (p->message != NULL) {
        MoreStatus(p, p->message);
        return;
    }
    status[0] = 0;
    MoreAppend(status, p->name);
    MoreAppend(status, "  ");
    MoreAppendNumber(status, last);
    MoreAppend(status, "/");
    MoreAppendNumber(status, p->count);
    if (end) {
        MoreAppend(status, " (END)");
    }
    MoreStatus(p, status);
}

// Draws the page from its top row and the status line.
static U0 MoreDraw(class Pager *p)
{
    U32 line = p->line;
    U32 seg = p->seg;
    Bool rows_left = p->count > 0;
    U32 last = 0;
    U32 y;

    for (y = 0; y < p->rows; y++) {
        U32 skip = seg * p->width;

        if (rows_left) {
            MoreRow(p, y, p->text + p->starts[line] + skip, MoreLength(p, line) - skip, MORE_TEXT);
            last = line + 1;
            rows_left = MoreForward(p, &line, &seg);
        } else {
            MoreRow(p, y, "", 0, MORE_TEXT);
        }
    }
    MorePosition(p, last, !rows_left);
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
