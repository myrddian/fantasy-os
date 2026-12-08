/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Pane borders (GUI plan G2 Task 6, the GUI shell design section 2: 1-pixel or rounded borders by
// theme). A text pane's body, under its title strip, has a 1-pixel rule down its left and right
// edges and along its bottom, in the title colour, or in title_text where the title colour is the
// body's (Workstation). border=round cuts the two bottom corners, which then show the desktop.
// look.HC's Blitter queue draws the rules on the raster over the body colour, filled under the
// edge cells, which text_pane.HC makes transparent where their background is the body colour, so
// the rule shows through their clear glyph pixels. Pixel and scene panes show their surface or
// scene to their edges and have no border.

static U32 BorderColour(class Theme *t)
{
    return t->palette[t->title] == t->palette[t->body] ? t->title_text : t->title;
}

static U0 BorderFill(I32 x, I32 y, I32 w, I32 h, U32 colour)
{
    Cons32GfxBlit blit;

    memset(&blit, 0, sizeof(blit));
    blit.destination = CONS32_GFX_RASTER;
    blit.destination_x = x;
    blit.destination_y = y;
    blit.width = w;
    blit.height = h;
    blit.key = colour;
    LookAdd(&blit, CONS32_GFX_QUEUE_FILL);
}

// A line from (x0, y0) to (x1, y1), both included.
static U0 BorderLine(I32 x0, I32 y0, I32 x1, I32 y1, U32 colour)
{
    Cons32GfxBlit blit;

    memset(&blit, 0, sizeof(blit));
    blit.destination = CONS32_GFX_RASTER;
    blit.destination_x = x0;
    blit.destination_y = y0;
    blit.source_x = x1;
    blit.source_y = y1;
    blit.key = colour;
    LookAdd(&blit, CONS32_GFX_QUEUE_LINE);
}

// Queues the text pane's border: the body colour under its edge cells, then the rules.
static U0 BorderQueue(class Pane *p, class Theme *t)
{
    I32 top = p->y + GUI_CELL_H;
    I32 right = p->x + p->w - 1;
    I32 bottom = p->y + p->h - 1;
    I32 cut = t->round ? 2 : 0;
    U32 colour = BorderColour(t);

    if (p->kind != PANE_TEXT || p->h <= GUI_CELL_H || p->w < 2 * GUI_CELL_W) {
        return;
    }
    BorderFill(p->x, top, GUI_CELL_W, bottom + 1 - top, t->body);
    BorderFill(right + 1 - GUI_CELL_W, top, GUI_CELL_W, bottom + 1 - top, t->body);
    BorderFill(p->x, bottom + 1 - GUI_CELL_H, p->w, GUI_CELL_H, t->body);
    BorderLine(p->x, top, p->x, bottom - cut, colour);
    BorderLine(right, top, right, bottom - cut, colour);
    BorderLine(p->x + cut, bottom, right - cut, bottom, colour);
    if (t->round) {
        BorderFill(p->x, bottom - 1, 2, 2, t->desktop);
        BorderFill(right - 1, bottom - 1, 2, 2, t->desktop);
        BorderLine(p->x + 1, bottom - 1, p->x + 1, bottom - 1, colour);
        BorderLine(right - 1, bottom - 1, right - 1, bottom - 1, colour);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
