// Text panes' cell renderer (GUI plan G2 Task 2, ADR 0028 Amendment 1 section A2). Each draw
// compares the console's cells (ConCells) with the pane's shadow row by row and writes only the
// rows that changed, one gfx_glyph_cells call a row, in the colours of pane_ink.HC. When the
// console has scrolled by k rows, the shadow, a ring of rows, turns by k and every row is written
// again from its glyph words: LIBGFX has no glyph-map-to-map move (gfx_copy_bytes needs a RAM
// source), and a MOVEW from RAM costs what a map-to-map MOVEW would (ADR 0028 A7). Only the rows
// that are new are converted. The cells along the pane's left, right and bottom edges are
// transparent where their background is the body colour, so the border that look.HC draws on the
// raster under them (border.HC) shows through their clear glyph pixels. Every shadow row keeps
// its first and last cells so, which a scroll leaves true, and the bottom row is made so as it is
// written.

#define PANE_GRID_MAX (PANE_COLUMNS_MAX * PANE_ROWS_MAX * 2)
#define PANE_CELL_BG 0x0FF00000u    // a glyph cell's background field
#define PANE_CELL_CLEAR 0x10000000u // its transparent bit

static U8 pane_now[PANE_GRID_MAX]; // the console's cells as read this draw
static Bool pane_written[PANE_ROWS_MAX];
static U32 pane_bottom[PANE_COLUMNS_MAX]; // the bottom row as written

// Whether bytes of a and b are equal, a word at a time where both are word-aligned. Cells are two
// bytes, so rows of an odd width start on half words.
static Bool RowSame(U8 *a, U8 *b, I32 bytes)
{
    U32 *x;
    U32 *y;
    U16 *u = (U16 *)a;
    U16 *v = (U16 *)b;
    I32 n;

    if ((((U32)a | (U32)b) & 3) == 0) {
        x = (U32 *)a;
        y = (U32 *)b;
        for (n = bytes >> 4; n > 0; n--) {
            if (x[0] != y[0] || x[1] != y[1] || x[2] != y[2] || x[3] != y[3]) {
                return false;
            }
            x += 4;
            y += 4;
        }
        for (n = (bytes >> 2) & 3; n > 0; n--) {
            if (*x++ != *y++) {
                return false;
            }
        }
        u = (U16 *)x;
        v = (U16 *)y;
        bytes &= 3;
    }
    for (n = bytes >> 1; n > 0; n--) {
        if (*u++ != *v++) {
            return false;
        }
    }
    return true;
}

// A cell on the pane's edge: transparent when its background is the body colour.
static U32 PaneEdge(U32 word)
{
    return (word & PANE_CELL_BG) == pane_body ? word | PANE_CELL_CLEAR : word;
}

// The shadow is a ring of rows, so a scroll moves no memory: logical row r of the pane is the
// shadow's row (top + r) modulo rows, and a scroll by k adds k to top.
static I32 ShadowRow(class Pane *p, I32 r)
{
    r += p->top;
    return r < p->rows ? r : r - p->rows;
}

// Takes row r of the cells read into the shadow and converts it to glyph words, two cells (one
// word, little-endian: glyph, attribute, glyph, attribute) at a time where the row is aligned.
static U0 RowTake(class Pane *p, I32 r)
{
    I32 bytes = p->columns * 2;
    I32 row = ShadowRow(p, r);
    U8 *cell = pane_now + r * bytes;
    U32 *word = p->words + row * p->columns;
    U32 *pairs = word + (((U32)cell & 3) == 0 ? p->columns & ~1 : 0);
    U32 *end = word + p->columns;
    U32 *pair = (U32 *)cell;
    U32 v;

    memcpy(p->cells + row * bytes, cell, bytes);
    while (word < pairs) {
        v = *pair++;
        *word++ = (v & 0xFF) | pane_ink[(v >> 8) & 0xFF];
        *word++ = ((v >> 16) & 0xFF) | pane_ink[v >> 24];
    }
    for (cell = (U8 *)pair; word < end; cell += 2) {
        *word++ = cell[0] | pane_ink[cell[1]];
    }
    word -= p->columns;
    word[0] = PaneEdge(word[0]);
    word[p->columns - 1] = PaneEdge(word[p->columns - 1]);
}

// The words of row r as written: the bottom row's all made edge cells.
static U32 *RowWords(class Pane *p, I32 r)
{
    U32 *words = p->words + ShadowRow(p, r) * p->columns;
    I32 i;

    if (r != p->rows - 1) {
        return words;
    }
    for (i = 0; i < p->columns; i++) {
        pane_bottom[i] = PaneEdge(words[i]);
    }
    return pane_bottom;
}

static U0 RowWrite(class Pane *p, I32 r)
{
    gfx_glyph_cells(p->x / GUI_CELL_W, p->y / GUI_CELL_H + 1 + r, RowWords(p, r), p->columns);
    pane_written[r] = true;
}

static Bool RowKept(class Pane *p, I32 r, I32 row)
{
    I32 bytes = p->columns * 2;

    return RowSame(pane_now + r * bytes, p->cells + ShadowRow(p, row) * bytes, bytes);
}

// How many rows the console scrolled since the shadow: the least k from 1 at which the new first
// two rows are the shadow's rows k and k + 1, or 0 when the first row is unchanged or none fits.
static I32 PaneShift(class Pane *p)
{
    I32 k;

    if (RowKept(p, 0, 0)) {
        return 0;
    }
    for (k = 1; k < p->rows; k++) {
        if (RowKept(p, 0, k) && (k + 1 >= p->rows || RowKept(p, 1, k + 1))) {
            return k;
        }
    }
    return 0;
}

// Writes the rows that differ from the shadow, after turning the shadow by any scroll. A turned
// shadow's last k rows are stale, so they are always taken, and its other rows were drawn k map
// rows lower than they now belong, so they are all written again.
static U0 PaneRows(class Pane *p, Bool force)
{
    I32 k = force ? 0 : PaneShift(p);
    I32 r;

    p->top = ShadowRow(p, k);
    for (r = 0; r < p->rows; r++) {
        pane_written[r] = false;
        if (force || r >= p->rows - k || !RowKept(p, r, r)) {
            RowTake(p, r);
            RowWrite(p, r);
        } else if (k > 0) {
            RowWrite(p, r);
        }
    }
}

// Draws the cursor at x, y, and puts back the cell it leaves unless its row was just written.
static U0 PaneCursor(class Pane *p, I32 x, I32 y)
{
    I32 left = p->x / GUI_CELL_W;
    I32 top = p->y / GUI_CELL_H + 1;
    U8 *cell;
    U32 word;
    Bool moved;

    if (x < 0 || x >= p->columns || y < 0 || y >= p->rows) {
        x = -1;
        y = -1;
    }
    moved = x != p->cursor_x || y != p->cursor_y;
    if (p->cursor_y >= 0 && !pane_written[p->cursor_y] && moved) {
        gfx_glyph_cells(left + p->cursor_x, top + p->cursor_y,
                        RowWords(p, p->cursor_y) + p->cursor_x, 1);
    }
    if (y >= 0 && (pane_written[y] || moved)) {
        cell = pane_now + (y * p->columns + x) * 2;
        word = cell[0] | pane_cursor[cell[1]];
        gfx_glyph_cells(left + x, top + y, &word, 1);
    }
    p->cursor_x = x;
    p->cursor_y = y;
}

// Draws what changed in the pane since its last draw onto the glyph plane, or all of it for force.
// The change counter is read before the cells, so a write during the copy is seen next draw. A
// console that is gone, or not the size the pane made, keeps its last output on the screen. The
// counter is taken even then, so a console that is gone is not copied again every frame, while
// a resize, which moves the counter, is.
static U0 TextPaneDraw(class Pane *p, class Theme *t, I32 force)
{
    I32 size = p->columns * p->rows * 2;
    U32 changed;
    I32 x = -1;
    I32 y = -1;

    if (force || p->title_dirty) {
        PaneTitle(p, t);
    }
    changed = ConChanged(p->console);
    if ((!force && changed == p->changed) || p->cells == NULL) {
        return;
    }
    p->changed = changed;
    if (ConCells(p->console, pane_now, size) != size) {
        return;
    }
    ConCursor(p->console, &x, &y);
    PaneRows(p, force != 0);
    PaneCursor(p, x, y);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
