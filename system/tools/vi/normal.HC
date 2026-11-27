// vi's normal-mode motions. In normal mode the cursor sits on a byte of its line, or at column 0
// of an empty one. A line move keeps the column of the last key that was not a line move,
// clamped to the line. A word is a run of letters, digits and _, or a run of other bytes that are
// not blank; the end of a line counts as a blank, and an empty line is a word of its own.
#ifndef VI_NORMAL_HC
#define VI_NORMAL_HC

#include "buffer.HC"

#define CLASS_BLANK 0
#define CLASS_WORD 1
#define CLASS_OTHER 2

static U32 NormalWant; // the column line moves keep
static Bool NormalVertical; // whether the last motion was a line move, so NormalWant holds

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

#endif
