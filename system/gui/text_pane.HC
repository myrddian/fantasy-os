/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Text panes' cell renderer (GUI plan G2 Task 2, ADR 0028 Amendment 1 sections A2 and A7). Each draw
// reads only the console's rows written since the last one, with ConRows, straight into the
// pane's shadow, which keeps the console's ring order: shadow row g is grid row g, which holds
// console row (g - top) modulo rows. The rows read are converted to glyph words in the colours of
// pane_ink.HC. When the ring's top has moved by k, the console scrolled by k, so the pane's kept
// rows are moved up k map rows with gfx_glyph_move, map to map, and only the rows read are
// written, runs of them with one gfx_glyph_rows each. The cells along the pane's left, right and
// bottom edges are transparent where their background is the body colour, so the border that
// look.HC draws on the raster under them (border.HC) shows through their clear glyph pixels.
// Every shadow row keeps its first and last cells so, which a move leaves true, and the bottom
// row is made so as it is written; the row a move takes off the bottom is written again.

#define PANE_CELL_BG 0x0FF00000u    // a glyph cell's background field
#define PANE_CELL_CLEAR 0x10000000u // its transparent bit

static Bool pane_written[PANE_ROWS_MAX];
static Bool pane_wanted[PANE_ROWS_MAX];
static U32 pane_bottom[PANE_COLUMNS_MAX]; // the bottom row as written
static ConRowsInfo pane_read;             // what the last ConRows read

// A cell on the pane's edge: transparent when its background is the body colour.
static U32 PaneEdge(U32 word)
{
    return (word & PANE_CELL_BG) == pane_body ? word | PANE_CELL_CLEAR : word;
}

// The shadow is the console's ring, so logical row r of the pane is the shadow's row (top + r)
// modulo rows.
static I32 ShadowRow(class Pane *p, I32 r)
{
    r += p->top;
    return r < p->rows ? r : r - p->rows;
}

// Converts shadow row g to glyph words, two cells (one word, little-endian: glyph, attribute,
// glyph, attribute) at a time where the row is aligned, and makes its first and last cells edges.
static U0 RowTake(class Pane *p, I32 g)
{
    U8 *cell = p->cells + g * p->columns * 2;
    U32 *word = p->words + g * p->columns;
    U32 *pairs = word + (((U32)cell & 3) == 0 ? p->columns & ~1 : 0);
    U32 *end = word + p->columns;
    U32 *pair = (U32 *)cell;
    U32 *ink = pane_ink;
    U32 v;

    while (word < pairs) {
        v = *pair++;
        word[0] = (v & 0xFF) | ink[(v >> 8) & 0xFF];
        word[1] = ((v >> 16) & 0xFF) | ink[v >> 24];
        word += 2;
    }
    for (cell = (U8 *)pair; word < end; cell += 2) {
        *word++ = cell[0] | ink[cell[1]];
    }
    word -= p->columns;
    word[0] = PaneEdge(word[0]);
    word[p->columns - 1] = PaneEdge(word[p->columns - 1]);
}

// The words of row r as written: the bottom row's all made edge cells.
static U32 *RowWords(class Pane *p, I32 r)
{
    U32 *words = p->words + ShadowRow(p, r) * p->columns;
    U32 body = pane_body;
    U32 v;
    I32 i;

    if (r != p->rows - 1) {
        return words;
    }
    for (i = 0; i < p->columns; i++) {
        v = words[i];
        pane_bottom[i] = (v & PANE_CELL_BG) == body ? v | PANE_CELL_CLEAR : v;
    }
    return pane_bottom;
}

// Writes the wanted rows from r: a run of them whose shadow rows follow on, without the bottom
// row, by one gfx_glyph_rows, or the bottom row alone. Returns the row after those written.
static I32 RowsWrite(class Pane *p, I32 r)
{
    I32 left = p->x / GUI_CELL_W;
    I32 top = p->y / GUI_CELL_H + 1;
    I32 g = ShadowRow(p, r);
    I32 n = 1;

    if (r == p->rows - 1) {
        gfx_glyph_cells(left, top + r, RowWords(p, r), p->columns);
        pane_written[r] = true;
        return r + 1;
    }
    while (r + n < p->rows - 1 && pane_wanted[r + n] && g + n < p->rows) {
        n++;
    }
    gfx_glyph_rows(left, top + r, p->words + g * p->columns, p->columns, p->columns, n);
    for (g = r; g < r + n; g++) {
        pane_written[g] = true;
    }
    return r + n;
}

// Moves the pane's kept rows up k map rows after a scroll by k, and the drawn cursor with them.
static U0 RowsMove(class Pane *p, I32 k)
{
    I32 left = p->x / GUI_CELL_W;
    I32 top = p->y / GUI_CELL_H + 1;

    gfx_glyph_move(left, top, left, top + k, p->columns, p->rows - k);
    p->cursor_y -= k;
    if (p->cursor_y < 0) {
        p->cursor_x = -1;
        p->cursor_y = -1;
    }
}

// Writes the rows ConRows read, after moving the kept rows by any scroll, or every row for force.
// A scroll by k shows as the ring's top moving by k. The rows it blanked were read, since a blank
// counts as a write; the row that was the bottom one is written again, as it was drawn all edge
// cells. Rows read are converted, and every row when fresh, for a shadow whose words were made
// with other ink tables or not at all; a forced draw otherwise writes the words it has.
static U0 PaneRows(class Pane *p, Bool force, Bool fresh)
{
    I32 k = force ? 0 : pane_read.top - p->top;
    I32 rows = p->rows;
    I32 kept;
    I32 r;
    I32 g;
    Bool read;

    k = k < 0 ? k + rows : k;
    kept = rows - k;
    p->top = pane_read.top;
    if (k > 0) {
        RowsMove(p, k);
    }
    for (r = 0, g = p->top; r < rows; r++) {
        read = (pane_read.rows[g >> 5] >> (g & 31)) & 1;
        pane_written[r] = false;
        pane_wanted[r] = force || read || r >= kept || (k > 0 && r == kept - 1);
        if (read || fresh) {
            RowTake(p, g);
        }
        if (++g == rows) {
            g = 0;
        }
    }
    for (r = 0; r < rows;) {
        r = pane_wanted[r] ? RowsWrite(p, r) : r + 1;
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
        cell = p->cells + (ShadowRow(p, y) * p->columns + x) * 2;
        word = cell[0] | pane_cursor[cell[1]];
        gfx_glyph_cells(left + x, top + y, &word, 1);
    }
    p->cursor_x = x;
    p->cursor_y = y;
}

// Draws what changed in the pane since its last draw onto the glyph plane, or all of it for force.
// ConRows reads the change counter before the rows, so a write during the copy is read next draw.
// A shadow made fresh by new ink tables, a new size or a failed read reads every row.
// A console that is gone, or not the size the pane made, keeps its last output on the screen. The
// counter is taken even then, so a console that is gone is not copied again every frame, while
// a resize, which moves the counter, is.
static U0 TextPaneDraw(class Pane *p, class Theme *t, I32 force)
{
    I32 size = p->columns * p->rows * 2;
    U32 changed;
    I32 x = -1;
    I32 y = -1;
    Bool fresh;

    if (force || p->title_dirty) {
        PaneTitle(p, t);
    }
    changed = ConChanged(p->console);
    if ((!force && changed == p->changed && p->inks == pane_inks) || p->cells == NULL) {
        return;
    }
    fresh = p->inks != pane_inks;
    pane_read.since = p->changed;
    pane_read.all = fresh;
    if (ConRows(p->console, p->cells, size, &pane_read) != size) {
        p->changed = changed;
        p->inks = 0;
        return;
    }
    p->changed = pane_read.since;
    p->inks = pane_inks;
    ConCursor(p->console, &x, &y);
    PaneRows(p, force || fresh, fresh);
    PaneCursor(p, x, y);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
