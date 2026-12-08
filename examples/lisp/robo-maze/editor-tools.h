/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef ROBO_MAZE_EDITOR_TOOLS_H
#define ROBO_MAZE_EDITOR_TOOLS_H

#include <stdbool.h>

enum EditorTool { TOOL_PAUSE, TOOL_RUN, TOOL_CANCEL, TOOL_MANUAL, TOOL_PASTE, TOOL_NONE };
void rm_tool_press(enum EditorTool tool);
bool rm_tools_draw(void);
enum EditorTool rm_tool_key(int key);
enum EditorTool rm_tool_at(int col, int row);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
