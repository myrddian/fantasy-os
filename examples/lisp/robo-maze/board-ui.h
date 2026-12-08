/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef ROBO_MAZE_BOARD_UI_H
#define ROBO_MAZE_BOARD_UI_H

#include <stdbool.h>

enum { SCAN_X = 90, SCAN_SIDE = 5 };

bool rm_glyph_row(int col, int row, int width, int ink, int paper, bool transparent,
                  const char *text);
bool rm_board_keys(bool editing);
bool rm_scan_example(int top, int square);
bool rm_notice(const char *text);
void rm_panel_hide(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
