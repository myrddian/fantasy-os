/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Text colours for the panes (GUI plan G2 Task 2): the ink tables that text_pane.HC draws cells
// with. A text attribute's foreground (bits 3:0) and background (bits 7:4) go through the
// theme's textmap to palette indices. The contrast rule: when both give the same colour on the
// screen (the same RRGGBB, as Workstation's textmap makes of blue on black), the ink becomes the
// theme's normal text ink, textmap[7] (attribute 07's foreground), or when that is the background
// colour too, its normal paper, textmap[0], then title_text, then title, then the first palette
// entry that differs. The cursor cell keeps its glyph, with the theme's cursor colour behind it
// and the cell's own background colour as ink, or its ink when that matches the cursor colour.

#define PANE_ATTRS 256

static U32 pane_ink[PANE_ATTRS];    // attribute to a glyph cell with no glyph
static U32 pane_cursor[PANE_ATTRS]; // the same for the cursor cell
static U32 pane_body;               // a cell's background field in the body colour (border.HC)
static U32 pane_inks;               // counts TextPaneInks calls, so a pane sees new tables

static Bool SameColour(class Theme *t, I32 a, I32 b)
{
    return t->palette[a] == t->palette[b];
}

// An ink that shows on background bg, by the contrast rule above.
static I32 Contrast(class Theme *t, I32 bg)
{
    U8 inks[4] = { t->textmap[7], t->textmap[0], t->title_text, t->title };
    I32 i;

    for (i = 0; i < 4; i++) {
        if (!SameColour(t, inks[i], bg)) {
            return inks[i];
        }
    }
    for (i = 0; i < THEME_COLOURS; i++) {
        if (!SameColour(t, i, bg)) {
            return i;
        }
    }
    return bg;
}

// The ink and cursor tables for theme t, one entry per attribute. Call it when the theme changes.
static U0 TextPaneInks(class Theme *t)
{
    I32 a;
    I32 fg;
    I32 bg;
    I32 ink;

    pane_inks++;
    pane_body = gfx_glyph_cell(0, 0, t->body, 0);
    for (a = 0; a < PANE_ATTRS; a++) {
        fg = t->textmap[a & 15];
        bg = t->textmap[(a >> 4) & 15];
        if (SameColour(t, fg, bg)) {
            fg = Contrast(t, bg);
        }
        pane_ink[a] = gfx_glyph_cell(0, fg, bg, 0);
        ink = SameColour(t, bg, t->cursor) ? fg : bg;
        if (SameColour(t, ink, t->cursor)) {
            ink = Contrast(t, t->cursor);
        }
        pane_cursor[a] = gfx_glyph_cell(0, ink, t->cursor, 0);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
