/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// The chrome (GUI plan G2): the frame bar on row 0, the desktop under the panes, and the command
// line, the mouse-documentation line and the who line on rows 45 to 47. Text is glyph-plane
// cells built in a RAM row and written with gfx_glyph_cells. The raster under them is filled with
// the same colours, so the raster layer shows the chrome too, and the desktop's cells are
// transparent so its raster, and later the icons drawn there, show through.

#define CHROME_SPACE 32u
#define CHROME_TEXT_MAX GUI_COLUMNS

static U32 chrome_row[GUI_COLUMNS];

static U0 RowClear(U32 fg, U32 bg)
{
    U32 blank = gfx_glyph_cell(CHROME_SPACE, fg, bg, 0);
    I32 i;

    for (i = 0; i < GUI_COLUMNS; i++) {
        chrome_row[i] = blank;
    }
}

// Writes text from column x in fg on bg, uppercased when upper is set, clipped at the row's end.
// Returns the column after it.
static I32 RowText(I32 x, U8 *text, U32 fg, U32 bg, Bool upper)
{
    U8 c;

    while (*text && x < GUI_COLUMNS) {
        c = *text++;
        if (upper && c >= 'a' && c <= 'z') {
            c = c - 'a' + 'A';
        }
        chrome_row[x++] = gfx_glyph_cell(c, fg, bg, 0);
    }
    return x;
}

static U0 RowPut(I32 row)
{
    gfx_glyph_cells(0, row, chrome_row, GUI_COLUMNS);
}

// n in decimal at the end of out, which has room.
static U0 AppendDecimal(U8 *out, U32 n)
{
    U8 digits[12];
    I32 i = 0;

    do {
        digits[i++] = '0' + n % 10;
        n /= 10;
    } while (n != 0);
    out += strlen(out);
    while (i > 0) {
        *out++ = digits[--i];
    }
    *out = 0;
}

// The raster under the chrome: the bar, the desktop, the command line, then the two bars below.
static U0 ChromeRaster(class Theme *t)
{
    gfx_fill(0, 0, GUI_WIDTH, GUI_CELL_H, t->bar);
    gfx_fill(0, GUI_PANE_TOP * GUI_CELL_H, GUI_WIDTH, GUI_PANE_ROWS * GUI_CELL_H, t->desktop);
    gfx_fill(0, GUI_CMDLINE_ROW * GUI_CELL_H, GUI_WIDTH, GUI_CELL_H, t->cmdline);
    gfx_fill(0, GUI_DOC_ROW * GUI_CELL_H, GUI_WIDTH, 2 * GUI_CELL_H, t->bar);
}

// The frame bar's cell width in pixels: 16 while the large font shows (look.HC), else 8.
static I32 BarUnit(class GuiState *g)
{
    return g->large ? 2 * GUI_CELL_W : GUI_CELL_W;
}

// Frame i's icon on its button, which the frame bar shows only in the large font, or -1.
static I32 BarIcon(class GuiState *g, I32 i)
{
    return g->large ? IconOfFrame(&g->theme, &g->frames[i]) : -1;
}

// Frame i's button's width in bar cells: its icon, a blank, its name and a blank.
static I32 BarWidth(class GuiState *g, I32 i)
{
    return (BarIcon(g, i) >= 0 ? 1 : 0) + strlen(g->frames[i].name) + 2;
}

// Frame i's button's colours: light on dark, the shown frame's inverted.
static U0 BarColours(class GuiState *g, I32 i, U32 *fg, U32 *bg)
{
    *fg = i == g->frame ? g->theme.icon_back : g->theme.icon;
    *bg = i == g->frame ? g->theme.icon : g->theme.icon_back;
}

// The frame bar: a button for each frame. Cell 0 is left in the bar colour, and each button is
// its icon, whose cell is transparent over the raster that look.HC draws it on, then its name
// with a blank either side, then a gap. In the large font the cells are 16 x 16, so only the first
// 64 of the row show.
static U0 ChromeBar(class Theme *t, class GuiState *g)
{
    I32 x = 1;
    I32 i;
    U32 fg;
    U32 bg;

    RowClear(t->bar_text, t->bar);
    for (i = 0; i < g->frame_count && x < GUI_COLUMNS; i++) {
        BarColours(g, i, &fg, &bg);
        if (BarIcon(g, i) >= 0) {
            chrome_row[x++] = gfx_glyph_cell(CHROME_SPACE, fg, bg, 1);
        }
        x = RowText(x, " ", fg, bg, false);
        x = RowText(x, g->frames[i].name, fg, bg, t->upper);
        x = RowText(x, " ", fg, bg, false) + 1;
    }
    RowPut(GUI_BAR_ROW);
}

// The frame whose frame-bar button holds pixel column x, as ChromeBar lays them out, or -1.
static I32 ChromeBarFrame(class GuiState *g, I32 x)
{
    I32 left = 1;
    I32 right;
    I32 i;

    x /= BarUnit(g);
    for (i = 0; i < g->frame_count; i++) {
        right = left + BarWidth(g, i);
        if (x >= left && x < right) {
            return i;
        }
        left = right + 1;
    }
    return -1;
}

// Transparent blank cells over the desktop, so the raster shows.
static U0 ChromeDesktop()
{
    U32 clear = gfx_glyph_cell(CHROME_SPACE, 0, 0, 1);
    I32 i;
    I32 row;

    for (i = 0; i < GUI_COLUMNS; i++) {
        chrome_row[i] = clear;
    }
    for (row = GUI_PANE_TOP; row < GUI_PANE_TOP + GUI_PANE_ROWS; row++) {
        RowPut(row);
    }
}

// The who line's task: the focused pane's program while it runs, or 0 for none. When it changes the
// who line is redrawn; focus changes and the once-a-second checks call this.
static U0 WhoCheck(class GuiState *g)
{
    class Pane *p = g->focus >= 0 ? &g->panes[g->focus] : NULL;
    I32 task = p != NULL && p->used && !p->done && p->task > 0 ? p->task : 0;

    if (task != g->who_task) {
        g->who_task = task;
        g->dirty |= GUI_DIRTY_WHO;
    }
}

// The who line: user, theme, the focused pane's task or -, frame rate and free disk.
static U0 ChromeWho(class Theme *t, class GuiState *g)
{
    U8 text[CHROME_TEXT_MAX + 1];

    strcpy(text, " ");
    strcat(text, g->user);
    strcat(text, "  ");
    strcat(text, t->name);
    strcat(text, "  TASK ");
    if (g->who_task > 0) {
        AppendDecimal(text, g->who_task);
    } else {
        strcat(text, "-");
    }
    strcat(text, "  ");
    AppendDecimal(text, g->fps);
    strcat(text, " FPS  ");
    AppendDecimal(text, g->free_kib);
    strcat(text, "K FREE");
    RowClear(t->bar_text, t->bar);
    RowText(0, text, t->bar_text, t->bar, t->upper);
    RowPut(GUI_WHO_ROW);
}

// Draws the parts that g->dirty names and clears it, and the raster while g->raster_pages asks.
// The mouse-documentation line is doc.HC's.
static U0 ChromeDraw(class Theme *t, class GuiState *g)
{
    I32 i;

    if (g->dirty & (GUI_DIRTY_POINTER | GUI_DIRTY_BAR | GUI_DIRTY_DESKTOP)) {
        DocCheck(g);
    }
    if (g->dirty & GUI_DIRTY_PALETTE) {
        for (i = 0; i < THEME_COLOURS; i++) {
            gfx_palette_set(i, t->palette[i]);
        }
    }
    if (g->raster_pages > 0) {
        ChromeRaster(t);
    }
    if (g->dirty & GUI_DIRTY_BAR) {
        ChromeBar(t, g);
    }
    if (g->dirty & GUI_DIRTY_DESKTOP) {
        ChromeDesktop();
    }
    if (g->dirty & GUI_DIRTY_CMDLINE) {
        CmdlineDraw(t, g);
    }
    if (g->dirty & GUI_DIRTY_DOC) {
        DocDraw(t, g);
    }
    if (g->dirty & GUI_DIRTY_WHO) {
        ChromeWho(t, g);
    }
    g->dirty = 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
