/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// The mouse-documentation line (GUI plan G2, the GUI shell design section 2), on row 46: what the
// left, middle and right buttons do over the item under the pointer, which is the frame bar's
// frame buttons, the command line, a divider, a pane, a pixel or scene pane's body, or the desktop,
// as route.HC takes a press there. The item is found again only after pointer motion, which sets
// GUI_DIRTY_POINTER, or a change of the panes or the frame bar, and the line is redrawn only when
// the item changes. ChromeDraw asks, so an idle frame, which draws nothing, costs nothing.

#define DOC_DESKTOP 0
#define DOC_FRAME 1   // a frame-bar button, the frame's number in the low bits
#define DOC_CMDLINE 2
#define DOC_DIVIDER 3
#define DOC_PANE 4
#define DOC_PROGRAM 5 // a pixel or scene pane's body, whose program gets the buttons too
#define DOC_SHIFT 8
#define DOC_INDEX 0xFF

// The item under the pointer: its DOC_ kind shifted by DOC_SHIFT, with a frame button's frame.
static I32 DocItem(class GuiState *g)
{
    I32 row = g->pointer_y / GUI_CELL_H;
    I32 hit;
    class Pane *p;

    if (row == GUI_BAR_ROW) {
        hit = ChromeBarFrame(g, g->pointer_x);
        return hit >= 0 ? (DOC_FRAME << DOC_SHIFT) | hit : DOC_DESKTOP << DOC_SHIFT;
    }
    if (row == GUI_CMDLINE_ROW) {
        return DOC_CMDLINE << DOC_SHIFT;
    }
    if (DividerAt(g, g->pointer_x, g->pointer_y) >= 0) {
        return DOC_DIVIDER << DOC_SHIFT;
    }
    hit = PaneAt(g, g->pointer_x, g->pointer_y);
    if (hit < 0) {
        return DOC_DESKTOP << DOC_SHIFT;
    }
    p = &g->panes[hit];
    if (p->kind != PANE_TEXT && g->pointer_y >= p->y + GUI_CELL_H) {
        return DOC_PROGRAM << DOC_SHIFT;
    }
    return DOC_PANE << DOC_SHIFT;
}

// Before a draw in which the pointer moved or the panes or frame bar changed (ChromeDraw): finds
// the item under the pointer, and asks for the line to be redrawn when it is another.
static U0 DocCheck(class GuiState *g)
{
    I32 item = DocItem(g);

    if (item != g->doc_item) {
        g->doc_item = item;
        g->dirty |= GUI_DIRTY_DOC;
    }
}

// The left button's action over the item in text, which has room for a frame's name.
static U0 DocLeft(class GuiState *g, U8 *text)
{
    I32 kind = g->doc_item >> DOC_SHIFT;

    if (kind == DOC_FRAME) {
        strcat(text, "show frame ");
        strcat(text, g->frames[g->doc_item & DOC_INDEX].name);
    } else if (kind == DOC_CMDLINE) {
        strcat(text, "type a command");
    } else if (kind == DOC_DIVIDER) {
        strcat(text, "drag to resize");
    } else if (kind == DOC_PANE) {
        strcat(text, "focus");
    } else if (kind == DOC_PROGRAM) {
        strcat(text, "focus, to program");
    } else {
        strcat(text, "-");
    }
}

// Row 46: L: what the left button does, M: the middle and R: the right, in the theme's labels.
static U0 DocDraw(class Theme *t, class GuiState *g)
{
    U8 text[CHROME_TEXT_MAX + 1];
    Bool program = g->doc_item >> DOC_SHIFT == DOC_PROGRAM;

    strcpy(text, "L: ");
    DocLeft(g, text);
    strcat(text, program ? "  M: to program  R: to program" : "  M: -  R: -");
    RowClear(t->bar_text, t->bar);
    RowText(1, text, t->bar_text, t->bar, t->upper);
    RowPut(GUI_DOC_ROW);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
