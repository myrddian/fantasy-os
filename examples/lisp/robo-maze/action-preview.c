/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "action-preview.h"
#include "practice-robot.h"
#include <cons32_gfx.h>
#include <kernel.h>

enum { X = 95, Y = 21, COLS = 20, ROWS = 6 };
enum { RULE = 34, MINT = 37, DEEP = 40, DECK_SHADE };

static uint32_t started;
static int shown;
static enum PreviewAction command;

void rm_preview_start(enum PreviewAction action)
{
    command = action;
    started = TimeMs();
    shown = -1;
}

static bool floor_grid(void)
{
    for (int y = 0; y < ROWS; y++) {
        uint32_t cells[COLS];
        for (int x = 0; x < COLS; x++) {
            int tile = x / 4, row = y / 2;
            int bg = tile == 2 && row == 1 ? RULE : (tile + row) % 2 ? DECK_SHADE : DEEP;
            int glyph = tile == 2 ? RM_ROBOT_GLYPH + 4 * y + x % 4 : ' ';
            cells[x] = gfx_glyph_cell(glyph, MINT, bg, false);
        }
        if (gfx_glyph_cells(X, Y + y, cells, COLS) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    return true;
}

bool rm_preview_tick(void)
{
    uint32_t elapsed = (TimeMs() - started) % 2200u;
    int phase = elapsed < 260u ? 0 : elapsed < 820u ? (int)((elapsed - 260u) / 70u) + 1 : 8;
    if (command == PREVIEW_WAIT) {
        phase = 0;
    }
    if (phase != shown) {
        int turn = (command == PREVIEW_RIGHT) - (command == PREVIEW_LEFT);
        int move = (command == PREVIEW_BACK) - (command == PREVIEW_FORWARD);
        if (!rm_robot_pose(turn * phase, move * 4 * phase) || (shown < 0 && !floor_grid())) {
            return false;
        }
        shown = phase;
    }
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
