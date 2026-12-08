/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// vi's insert mode, entered with i, a or o and left with Escape. Printable characters and tab go in
// before the cursor, Return splits the line there, and Backspace takes out the character before
// the cursor or, at column 0, joins the line to the one before. Escape returns to normal mode one
// column to the left. The whole session is one change for undo. Key events are no part of insert
// mode, so the arrow keys do nothing in it.
#ifndef VI_INSERT_HC
#define VI_INSERT_HC

#include "buffer.HC"
#include "view.HC"
#include "undo.HC"

#define INSERT_ESCAPE 0x1B
#define INSERT_CHAR 7 // the type of a character event, the event's bits 31:24

static U32 InsertLine; // the cursor when the session began, which undo puts back
static U32 InsertCol;
static Bool InsertStarted; // whether the session has recorded its first change

// Records a part of the session's change, which replaces lines first to first + count - 1.
static U0 InsertRecord(U32 first, U32 count)
{
    UndoRecord(first, count, InsertLine, InsertCol, InsertStarted);
    InsertStarted = true;
}

// Replaces the remove bytes at col of line at with the length bytes at text, which may be another
// line's, and may be NULL when length is 0. normal mode's x uses it too. Returns false, changing
// nothing, for no memory.
static Bool InsertSplice(U32 at, U32 col, U32 remove, const U8 *text, U32 length)
{
    U32 old;
    U8 *line = BufLine(at, &old);
    U32 size = old - remove + length;
    U8 *out = malloc(size > 0 ? size : 1);
    Bool ok;

    if (out == NULL) {
        return false;
    }
    memcpy(out, line, col); // BufLine gives "" for an empty line, never NULL
    if (length > 0) {
        memcpy(out + col, text, length);
    }
    memcpy(out + col + length, line + col + remove, old - col - remove);
    ok = BufSetLine(at, out, size);
    free(out);
    return ok;
}

// Says that a change failed for no memory, which left the buffer as it was.
static U0 InsertNoSpace()
{
    ViewSay(ErrorText(KERR_NO_SPACE));
}

// A printable character or tab, put in before the cursor.
static U0 InsertChar(U8 c)
{
    InsertRecord(Buf.line, 1);
    if (!InsertSplice(Buf.line, Buf.col, 0, &c, 1)) {
        InsertNoSpace();
        return;
    }
    Buf.col++;
}

// Return: the bytes from the cursor on become a new line after the cursor's, and the cursor goes
// to its start. When the second step fails, taking the new line out again leaves the buffer, and
// whether it has unsaved changes, as they were.
static U0 InsertReturn()
{
    U32 length;
    U8 *text = BufLine(Buf.line, &length);
    Bool changed = Buf.changed;

    InsertRecord(Buf.line, 1);
    if (!BufInsertLine(Buf.line + 1, text + Buf.col, length - Buf.col)) {
        InsertNoSpace();
        return;
    }
    if (!BufSetLine(Buf.line, text, Buf.col)) {
        BufDeleteLine(Buf.line + 1);
        Buf.changed = changed;
        InsertNoSpace();
        return;
    }
    Buf.line++;
    Buf.col = 0;
}

// Backspace: takes out the byte before the cursor, or at column 0 puts the line on the end of the
// one before it. At the start of the file it does nothing.
static U0 InsertBackspace()
{
    U32 length;
    U32 before;
    U8 *text;

    if (Buf.col > 0) {
        InsertRecord(Buf.line, 1);
        if (!InsertSplice(Buf.line, Buf.col - 1, 1, "", 0)) {
            InsertNoSpace();
            return;
        }
        Buf.col--;
        return;
    }
    if (Buf.line == 0) {
        return;
    }
    InsertRecord(Buf.line - 1, 2);
    text = BufLine(Buf.line, &length);
    BufLine(Buf.line - 1, &before);
    if (!InsertSplice(Buf.line - 1, before, 0, text, length)) {
        InsertNoSpace();
        return;
    }
    BufDeleteLine(Buf.line);
    Buf.line--;
    Buf.col = before;
}

// Begins a session: i at the cursor, a after it and o on a new line below. Returns false when o
// could not make the line.
static Bool InsertBegin(U32 how)
{
    U32 length;

    InsertLine = Buf.line;
    InsertCol = Buf.col;
    InsertStarted = false;
    BufLine(Buf.line, &length);
    if (how == 'a' && length > 0) {
        Buf.col++;
    }
    if (how == 'o') {
        InsertRecord(Buf.line + 1, 0);
        if (!BufInsertLine(Buf.line + 1, "", 0)) {
            InsertNoSpace();
            return false;
        }
        Buf.line++;
        Buf.col = 0;
    }
    return true;
}

// Runs insert mode, entered with how, which is i, a or o, until Escape.
static U0 InsertRun(U32 how)
{
    if (!InsertBegin(how)) {
        return;
    }
    ViewMode = VI_INSERT;
    ViewDraw();
    for (;;) {
        I32 event = GetEvent();
        U32 c = event & 0x1FFFFF;

        if (event >> 24 != INSERT_CHAR) {
            continue;
        }
        ViewMessage[0] = 0;
        if (c == INSERT_ESCAPE) {
            break;
        }
        if (c == '\r' || c == '\n') {
            InsertReturn();
        } else if (c == '\b' || c == 0x7F) {
            InsertBackspace();
        } else if (c == '\t' || (c >= ' ' && c <= '~')) {
            InsertChar(c);
        }
        ViewDraw();
    }
    ViewMode = VI_NORMAL;
    if (Buf.col > 0) {
        Buf.col--;
    }
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
