/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "manual.h"
#include "board-ui.h"
#include "button.h"
#include "manual-pages.h"
#include "music.h"
#include <kernel.h>

enum Layout {
    X = 13,
    Y = 10,
    W = 102,
    H = 28,
    CONTENT = 42,
    RAIL = 25,
    FIRST = 14,
    COPY_X = CONTENT,
    BUTTON_Y = 35,
    CLOSE_X = X + W - 12
};
enum Ink { INK = 32, PAPER, RULE, TYPE, MUTED, MINT, AMBER, CORAL, DEEP };
enum Key { ESC = 41, F4 = 61, RIGHT = 79, LEFT, DOWN, UP };

static const RmButton close_button = {CLOSE_X, Y, 11, "Esc Close"};
static const RmButton copy_button = {COPY_X, BUTTON_Y, 18, "C Copy example"};
static int page;
static const char *clipboard;
static bool copied;

const char *rm_manual_clipboard(void)
{
    return clipboard;
}

static bool row(int x, int y, int width, int ink, int bg, const char *text)
{
    return rm_glyph_row(x, y, width, ink, bg, false, text);
}

/* Code comes from the same page string used by Copy example. */
static int block(int y, const char *s, int ink, int paper)
{
    enum { WIDTH = X + W - CONTENT - 2 };
    char text[WIDTH + 1];
    while (*s) {
        int n = 0;
        while (*s && *s != '\n' && n < WIDTH) {
            text[n++] = *s++;
        }
        text[n] = 0;
        if (!row(CONTENT, y++, WIDTH, ink, paper, text)) {
            return -1;
        }
        if (*s == '\n') {
            s++;
        }
    }
    return y;
}

static int topic_row(int i)
{
    return FIRST + i + (i >= RM_FIRST_REPAIR ? 2 : 0) + (i >= RM_FIRST_ROBOT ? 2 : 0);
}

static RmButton topic_button(int i)
{
    RmButton b = {X + 2, topic_row(i), RAIL, rm_manual_pages[i].title};
    return b;
}

static bool buttons(void)
{
    if (page < RM_FIRST_ROBOT) {
        return true;
    }
    return rm_button_draw(&copy_button, copied ? BUTTON_SELECTED : BUTTON_READY) &&
           row(COPY_X + 19, BUTTON_Y, 52, AMBER, PAPER,
               copied ? "Copied. Use Ctrl-A, then Ctrl-V in the editor."
                      : "Copy this robot into the game clipboard.");
}

static bool draw(void)
{
    for (int y = Y; y < Y + H; y++) {
        int bg = y == Y ? RULE : y == Y + H - 1 ? INK : PAPER;
        if (!row(X, y, W, TYPE, bg, "")) {
            return false;
        }
    }
    if (!row(X + 2, Y, 52, MINT, RULE, "ROBO MAZE  /  PILOT MANUAL") ||
        !rm_button_draw(&close_button, BUTTON_READY) ||
        !row(X + 2, FIRST - 1, RAIL, MINT, PAPER, "LISP REFERENCE") ||
        !row(X + 2, topic_row(RM_FIRST_REPAIR) - 1, RAIL, MINT, PAPER, "TROUBLESHOOTING") ||
        !row(X + 2, topic_row(RM_FIRST_ROBOT) - 1, RAIL, MINT, PAPER, "EXAMPLE ROBOTS")) {
        return false;
    }
    for (int i = 0; i < rm_manual_count; i++) {
        RmButton b = topic_button(i);
        if (!rm_button_draw(&b, i == page ? BUTTON_SELECTED : BUTTON_READY)) {
            return false;
        }
    }
    const ManualPage *p = &rm_manual_pages[page];
    if (!row(CONTENT, Y + 2, 70, MINT, PAPER, p->title)) {
        return false;
    }
    int y = block(Y + 4, p->intro, TYPE, PAPER);
    if (y < 0 || (y = block(y + 1, p->code, AMBER, DEEP)) < 0) {
        return false;
    }
    return block(y + 1, p->lesson, TYPE, PAPER) >= 0 && buttons() &&
           row(X + 2, Y + H - 1, W - 4, MUTED, INK,
               "Click a topic or use the arrow keys.     Esc returns to your work.");
}

static bool select_page(int next)
{
    page = (next + rm_manual_count) % rm_manual_count;
    copied = false;
    return draw();
}

static bool copy_example(void)
{
    if (page >= RM_FIRST_ROBOT && !copied) {
        clipboard = rm_manual_pages[page].code;
        copied = true;
        return buttons();
    }
    return true;
}

static bool pointer(int col, int y, bool *done)
{
    if (rm_button_hit(&close_button, col, y)) {
        *done = true;
    } else if (page >= RM_FIRST_ROBOT && rm_button_hit(&copy_button, col, y)) {
        return copy_example();
    } else if (col >= X + 2 && col < X + 2 + RAIL) {
        for (int i = 0; i < rm_manual_count; i++) {
            RmButton b = topic_button(i);
            if (rm_button_hit(&b, col, y)) {
                return select_page(i);
            }
        }
    }
    return true;
}

static bool browse(void)
{
    int col = -1, y = -1;
    bool done = false;
    while (!done) {
        rm_audio_service();
        if (!EventAvail()) {
            WaitFrame();
            continue;
        }
        int32_t event = GetEvent();
        if (event < 0) {
            return false;
        }
        int type = event >> 24, key = event & 0xffff;
        if (type == 2) {
            col = (event & 1023) / 8;
            y = ((event >> 10) & 1023) / 16;
        } else if (event == 0x03010001 && !pointer(col, y, &done)) {
            return false;
        } else if (type == 1 && (event & 0x10000)) {
            if (key == ESC || key == F4) {
                done = true;
            } else if (key >= RIGHT && key <= UP) {
                if (!select_page(page + (key == RIGHT || key == DOWN ? 1 : -1))) {
                    return false;
                }
            } else if (key == 6 && !copy_example()) { /* SDL scancode C, also Ctrl-C */
                return false;
            }
        } else if (type == 7) {
            if (key == 27 || key == 'h' || key == 'H') {
                done = true;
            } else if ((key == 'c' || key == 'C' || key == 3) && !copy_example()) {
                return false;
            }
        }
    }
    return true;
}

/* The source and guide share one glyph plane. Cover both behind the window
 * so half-lines of source cannot peek out beside the reading column. */
static bool backdrop(bool covered)
{
    for (int y = 9; y <= 38; y++) {
        if (!rm_glyph_row(5, y, 118, TYPE, INK, !covered, "")) {
            return false;
        }
    }
    return true;
}

static bool cover_controls(void)
{
    return rm_glyph_row(7, 41, 72, TYPE, INK, true, "") &&
           rm_glyph_row(5, 44, 118, TYPE, INK, true, "") &&
           rm_glyph_row(5, 45, 118, TYPE, INK, true, "") &&
           rm_glyph_row(5, 47, 118, TYPE, INK, true, "");
}

bool rm_manual_show(bool in_editor)
{
    if (!in_editor) {
        ConPointer(1, 1);
    }
    copied = false;
    bool ok = backdrop(true) && cover_controls() && draw() && browse();
    if (!backdrop(false) || !rm_board_keys(in_editor)) {
        ok = false;
    }
    if (in_editor) {
        rm_notice(clipboard
                      ? "Ctrl-V pastes the copied robot. Ctrl-A first replaces the whole draft."
                      : "Edit your pilot, then press F2 to apply or F5 to run.");
    }
    if (!in_editor) {
        ConPointer(1, 0);
    }
    return ok;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
