/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// vi's undo, one level. Every change to the buffer calls UndoRecord just before it touches the
// lines, and the record keeps a copy of the lines the change is about to replace and the cursor
// from before it. u swaps the lines back in, and keeps the ones it took out, so a second u does
// the change again. The record names the lines it replaced by where they start and how many now
// stand in their place; as every change records first, the buffer changes in no line outside them
// until the next record, so that count follows the buffer's line count.
#ifndef VI_UNDO_HC
#define VI_UNDO_HC

#include "buffer.HC"
#include "view.HC"

class ViUndo {
    Bool valid; // whether there is a change to undo
    class ViLine *lines; // the lines u puts back, never NULL while valid; their text BufOwnsText
    U32 count;
    U32 first; // where they go
    U32 span; // the lines that stand in their place, when the buffer had mark lines
    U32 mark;
    U32 line; // the cursor u puts back
    U32 col;
};

static class ViUndo Undo;

// The lines that now stand in place of the record's.
static U32 UndoSpan()
{
    return Undo.span + BufCount() - Undo.mark;
}

// Frees count lines at lines that the record kept.
static U0 UndoFreeLines(class ViLine *lines, U32 count)
{
    U32 i;

    for (i = 0; i < count; i++) {
        if (BufOwnsText(lines[i].text)) {
            free(lines[i].text);
        }
    }
}

// Drops the record, so that u does nothing until the next change.
static U0 UndoDrop()
{
    if (Undo.valid) {
        UndoFreeLines(Undo.lines, Undo.count);
        free(Undo.lines);
    }
    Undo.valid = false;
    Undo.lines = NULL;
    Undo.count = 0;
}

// Copies the count lines from line first on into into. Returns false, copying none, for no memory.
static Bool UndoCopy(class ViLine *into, U32 first, U32 count)
{
    U32 i;

    for (i = 0; i < count; i++) {
        U32 length;
        U8 *text = BufLine(first + i, &length);
        Bool ok;

        into[i].text = BufCopy(text, length, &ok);
        into[i].length = length;
        if (!ok) {
            UndoFreeLines(into, i);
            return false;
        }
    }
    return true;
}

// Room for count lines, at least one so that it is never NULL, or NULL for no memory.
static class ViLine *UndoLines(U32 count)
{
    return malloc((count > 0 ? count : 1) * sizeof(class ViLine));
}

// Begins a record of its own for the count lines from first on.
static U0 UndoBegin(U32 first, U32 count, U32 line, U32 col)
{
    UndoDrop();
    Undo.lines = UndoLines(count);
    if (Undo.lines == NULL) {
        return;
    }
    if (!UndoCopy(Undo.lines, first, count)) {
        free(Undo.lines);
        Undo.lines = NULL;
        return;
    }
    Undo.valid = true;
    Undo.count = count;
    Undo.first = first;
    Undo.span = count;
    Undo.mark = BufCount();
    Undo.line = line;
    Undo.col = col;
}

// Widens the record to take in the count lines from first on as well: the lines between them and
// the record's own are still the buffer's from before the change, and the record keeps a copy.
static U0 UndoWiden(U32 first, U32 count)
{
    U32 span = UndoSpan();
    U32 start = first < Undo.first ? first : Undo.first;
    U32 end = first + count > Undo.first + span ? first + count : Undo.first + span;
    U32 before = Undo.first - start;
    U32 after = end - Undo.first - span;
    class ViLine *lines;

    if (before == 0 && after == 0) {
        return;
    }
    lines = UndoLines(Undo.count + before + after);
    if (lines == NULL || !UndoCopy(lines, start, before)) {
        free(lines);
        UndoDrop();
        return;
    }
    if (!UndoCopy(lines + before + Undo.count, Undo.first + span, after)) {
        UndoFreeLines(lines, before);
        free(lines);
        UndoDrop();
        return;
    }
    memcpy(lines + before, Undo.lines, Undo.count * sizeof(class ViLine));
    free(Undo.lines);
    Undo.lines = lines;
    Undo.count += before + after;
    Undo.first = start;
    Undo.span = end - start;
    Undo.mark = BufCount();
}

// Records a change about to be made, which replaces lines first to first + count - 1, numbered as
// the buffer is at this call, with lines of its own: count 0 is a change that only puts lines
// before first, or after the last when first is the count. line and col are the cursor that undo
// puts back, the one from before the whole change.
//
// more is false for a change of its own, which ends the change before it. It is true for a further
// part of the change the last call with more false began: an insert session, from i, a or o to
// Escape, is one change, so its first edit calls with more false and each later one with more
// true. The lines a further part names are numbered as the buffer is at that call, after the
// earlier parts moved them, and may reach outside the lines named before, as a Backspace at column
// 0 joins the line above. A change that then fails for no memory leaves its record, which restores
// the lines as they are. With no memory for the record, u does nothing until the next change.
static U0 UndoRecord(U32 first, U32 count, U32 line, U32 col, Bool more)
{
    if (!more) {
        UndoBegin(first, count, line, col);
    } else if (Undo.valid) {
        UndoWiden(first, count);
    }
}

// Makes room in the buffer for total lines. Returns false for no memory.
static Bool UndoRoom(U32 total)
{
    class ViLine *lines;

    if (total <= Buf.cap) {
        return true;
    }
    lines = realloc(Buf.lines, total * sizeof(class ViLine));
    if (lines == NULL) {
        return false;
    }
    Buf.lines = lines;
    Buf.cap = total;
    return true;
}

// Puts the record's cursor back and keeps the one from now for the next u.
static U0 UndoSwapCursor()
{
    U32 line = Buf.line;
    U32 col = Buf.col;

    Buf.line = Undo.line;
    Buf.col = Undo.col;
    Undo.line = line;
    Undo.col = col;
}

// u: puts the record's lines back in place of those that stand there and keeps those, so the next
// u puts them back again, and does the same with the cursor, which the caller clamps. The screen is
// drawn again whole, as the lines put back may be more than the cursor's. With no record it does
// nothing.
static U0 UndoToggle()
{
    U32 span;
    U32 total;
    class ViLine *taken;

    if (!Undo.valid) {
        return;
    }
    span = UndoSpan();
    total = BufCount() - span + Undo.count;
    taken = UndoLines(span);
    if (taken == NULL || !UndoRoom(total)) {
        free(taken);
        ViewSay(ErrorText(KERR_NO_SPACE));
        return;
    }
    memcpy(taken, Buf.lines + Undo.first, span * sizeof(class ViLine));
    memmove(Buf.lines + Undo.first + Undo.count, Buf.lines + Undo.first + span,
            (Buf.count - Undo.first - span) * sizeof(class ViLine));
    memcpy(Buf.lines + Undo.first, Undo.lines, Undo.count * sizeof(class ViLine));
    Buf.count = total;
    free(Undo.lines);
    Undo.lines = taken;
    Undo.span = Undo.count;
    Undo.count = span;
    Undo.mark = total;
    UndoSwapCursor();
    Buf.changed = true;
    Buf.edits++;
    ViewShown = false;
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
