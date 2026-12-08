/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// vi's normal mode: the motions, the edits x, dd, yy and p, u, and i, a and o, which enter insert
// mode. In normal mode the cursor sits on a byte of its line, or at column 0 of an empty one. A
// line move keeps the column of the last key that was not a line move, clamped to the line. A word
// is a run of letters, digits and _, or a run of other bytes that are not blank; the end of a line
// counts as a blank, and an empty line is a word of its own.
#ifndef VI_NORMAL_HC
#define VI_NORMAL_HC

#include "buffer.HC"
#include "view.HC"
#include "undo.HC"
#include "insert.HC"

#define CLASS_BLANK 0
#define CLASS_WORD 1
#define CLASS_OTHER 2

static U32 NormalWant; // the column line moves keep
static Bool NormalVertical; // whether the last motion was a line move, so NormalWant holds
static U32 NormalPending; // d or y after its first press, waiting for the second, else 0
// The yank register: the line dd or yy took, which p puts. It owns its bytes, NULL when empty.
static U8 *NormalRegister;
static U32 NormalRegisterLength;
static Bool NormalYanked; // whether the register holds a line yet

// The last column the cursor may take on line at: its last byte, or 0 when it is empty.
static U32 NormalLast(U32 at)
{
    U32 length;

    BufLine(at, &length);
    return length == 0 ? 0 : length - 1;
}

// Puts the cursor back on its line after a change: on a line that exists and a byte of it.
static U0 NormalClamp()
{
    if (Buf.line >= BufCount()) {
        Buf.line = BufCount() - 1;
    }
    if (Buf.col > NormalLast(Buf.line)) {
        Buf.col = NormalLast(Buf.line);
    }
}

// The class of byte col of line at, where a col past the end is the end of the line, a blank.
static U32 NormalClass(U32 at, U32 col)
{
    U32 length;
    U8 *text = BufLine(at, &length);
    U8 c;

    if (col >= length) {
        return CLASS_BLANK;
    }
    c = text[col];
    if (c == ' ' || c == '\t') {
        return CLASS_BLANK;
    }
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_') {
        return CLASS_WORD;
    }
    return CLASS_OTHER;
}

// w: the start of the next word, or the file's last byte when no word follows.
static U0 NormalWordForward()
{
    U32 line = Buf.line;
    U32 col = Buf.col;
    U32 kind = NormalClass(line, col);
    U32 length;

    BufLine(line, &length);
    while (kind != CLASS_BLANK && col < length && NormalClass(line, col) == kind) {
        col++;
    }
    for (;;) {
        if (col >= length) {
            if (line + 1 >= BufCount()) {
                Buf.line = line;
                Buf.col = NormalLast(line);
                return;
            }
            line++;
            col = 0;
            BufLine(line, &length);
            if (length == 0) {
                break;
            }
        } else if (NormalClass(line, col) == CLASS_BLANK) {
            col++;
        } else {
            break;
        }
    }
    Buf.line = line;
    Buf.col = col;
}

// Moves *line, *col one byte back, onto the end of the line before at column 0. Returns false,
// moving nothing, at the start of the file.
static Bool NormalBack(U32 *line, U32 *col)
{
    if (*col > 0) {
        *col -= 1;
        return true;
    }
    if (*line == 0) {
        return false;
    }
    *line -= 1;
    BufLine(*line, col);
    return true;
}

// b: the start of the word before the cursor, or the start of the file when none is.
static U0 NormalWordBack()
{
    U32 line = Buf.line;
    U32 col = Buf.col;
    U32 length;
    U32 kind;

    if (!NormalBack(&line, &col)) {
        return;
    }
    while (NormalClass(line, col) == CLASS_BLANK) {
        BufLine(line, &length);
        if (length == 0 || !NormalBack(&line, &col)) {
            break;
        }
    }
    kind = NormalClass(line, col);
    while (kind != CLASS_BLANK && col > 0 && NormalClass(line, col - 1) == kind) {
        col--;
    }
    Buf.line = line;
    Buf.col = col;
}

// j and k: one line down or up, at the kept column.
static U0 NormalLine(I32 delta)
{
    if (!NormalVertical) {
        NormalWant = Buf.col;
    }
    if (delta > 0 && Buf.line + 1 < BufCount()) {
        Buf.line++;
    } else if (delta < 0 && Buf.line > 0) {
        Buf.line--;
    }
    Buf.col = NormalWant;
    NormalClamp();
}

// Acts on a motion key. Returns false for a key that is no motion, which moves nothing.
static Bool NormalMotion(U32 c)
{
    Bool vertical = c == 'j' || c == 'k';

    if (c == 'h' && Buf.col > 0) {
        Buf.col--;
    } else if (c == 'l' && Buf.col < NormalLast(Buf.line)) {
        Buf.col++;
    } else if (vertical) {
        NormalLine(c == 'j' ? 1 : -1);
    } else if (c == '0') {
        Buf.col = 0;
    } else if (c == '$') {
        Buf.col = NormalLast(Buf.line);
    } else if (c == 'w') {
        NormalWordForward();
    } else if (c == 'b') {
        NormalWordBack();
    } else if (c != 'h' && c != 'l') {
        return false;
    }
    NormalVertical = vertical;
    return true;
}

// Puts the cursor on the first byte of its line that is not blank, as vi does after dd and p.
static U0 NormalToIndent()
{
    NormalClamp();
    Buf.col = 0;
    while (Buf.col < NormalLast(Buf.line) && NormalClass(Buf.line, Buf.col) == CLASS_BLANK) {
        Buf.col++;
    }
}

// x: deletes the byte under the cursor. On an empty line it does nothing.
static U0 NormalDeleteChar()
{
    U32 length;

    BufLine(Buf.line, &length);
    if (length == 0) {
        return;
    }
    UndoRecord(Buf.line, 1, Buf.line, Buf.col, false);
    if (!InsertSplice(Buf.line, Buf.col, 1, "", 0)) {
        InsertNoSpace();
        return;
    }
    NormalClamp();
}

// yy, and the first half of dd: copies the cursor's line into the register. Returns false, the
// register as it was, for no memory.
static Bool NormalYank()
{
    U32 length;
    U8 *text = BufLine(Buf.line, &length);
    Bool ok;
    U8 *copy = BufCopy(text, length, &ok);

    if (!ok) {
        InsertNoSpace();
        return false;
    }
    free(NormalRegister);
    NormalRegister = copy;
    NormalRegisterLength = length;
    NormalYanked = true;
    return true;
}

// dd: moves the cursor's line into the register. The only line is emptied instead, and an empty
// buffer, one empty line, stays as it is, as does the register.
static U0 NormalDeleteLine()
{
    U32 length;

    BufLine(Buf.line, &length);
    if ((BufCount() == 1 && length == 0) || !NormalYank()) {
        return;
    }
    UndoRecord(Buf.line, 1, Buf.line, Buf.col, false);
    BufDeleteLine(Buf.line);
    NormalToIndent();
}

// p: puts the register's line below the cursor's and moves to it. With nothing yanked yet it
// does nothing.
static U0 NormalPut()
{
    if (!NormalYanked) {
        return;
    }
    UndoRecord(Buf.line + 1, 0, Buf.line, Buf.col, false);
    if (!BufInsertLine(Buf.line + 1, NormalRegister, NormalRegisterLength)) {
        InsertNoSpace();
        return;
    }
    Buf.line++;
    NormalToIndent();
}

// Acts on an edit key: x, dd, yy, p and u, or i, a and o, which run insert mode until Escape. A
// first d or y waits for the second, and any other key after it cancels it and does nothing more.
// Returns false for a key that is no edit, which changes nothing.
static Bool NormalEdit(U32 c)
{
    U32 pending = NormalPending;

    NormalPending = 0;
    if (pending == 'd' && c == 'd') {
        NormalDeleteLine();
    } else if (pending == 'y' && c == 'y') {
        NormalYank();
    } else if (pending != 0) {
        return true;
    } else if (c == 'd' || c == 'y') {
        NormalPending = c;
    } else if (c == 'x') {
        NormalDeleteChar();
    } else if (c == 'p') {
        NormalPut();
    } else if (c == 'u') {
        UndoToggle();
        NormalClamp();
    } else if (c == 'i' || c == 'a' || c == 'o') {
        InsertRun(c);
    } else {
        return false;
    }
    return true;
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
