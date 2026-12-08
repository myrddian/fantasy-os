/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef ROBO_MAZE_EDITOR_BUFFER_H
#define ROBO_MAZE_EDITOR_BUFFER_H

#include "editor.h"
#include <stdbool.h>

enum CursorKey { RM_HOME = 74, RM_END = 77, RM_RIGHT = 79, RM_LEFT, RM_DOWN, RM_UP };

typedef struct EditorBuffer {
    char text[RM_SOURCE_BYTES];
    int length, cursor, preferred_column;
    int error_line;
    bool selected, full, diagnostic;
} EditorBuffer;

int rm_next_char(const EditorBuffer *edit, int pos);
int rm_prev_char(const EditorBuffer *edit, int pos);
void rm_move_cursor(EditorBuffer *edit, int key);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
