/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "editor-buffer.h"
#include <stdint.h>

int rm_next_char(const EditorBuffer *edit, int pos)
{
    if (pos < edit->length) {
        pos++;
        while (pos < edit->length && ((uint8_t)edit->text[pos] & 0xc0u) == 0x80u) {
            pos++;
        }
    }
    return pos;
}

int rm_prev_char(const EditorBuffer *edit, int pos)
{
    if (pos > 0) {
        pos--;
        while (pos > 0 && ((uint8_t)edit->text[pos] & 0xc0u) == 0x80u) {
            pos--;
        }
    }
    return pos;
}

static int start_of_line(const EditorBuffer *edit, int pos)
{
    while (pos > 0 && edit->text[pos - 1] != '\n') {
        pos--;
    }
    return pos;
}

static int end_of_line(const EditorBuffer *edit, int pos)
{
    while (pos < edit->length && edit->text[pos] != '\n') {
        pos++;
    }
    return pos;
}

static int column(const EditorBuffer *edit, int start, int end)
{
    int col = 0;
    for (int p = start; p < end; p = rm_next_char(edit, p)) {
        col++;
    }
    return col;
}

static int at_column(const EditorBuffer *edit, int start, int col)
{
    while (col > 0 && start < edit->length && edit->text[start] != '\n') {
        start = rm_next_char(edit, start);
        col--;
    }
    return start;
}

void rm_move_cursor(EditorBuffer *edit, int key)
{
    int start = start_of_line(edit, edit->cursor);
    if (key == RM_UP || key == RM_DOWN) {
        if (edit->preferred_column < 0) {
            edit->preferred_column = column(edit, start, edit->cursor);
        }
        int end = end_of_line(edit, edit->cursor);
        if (key == RM_UP && start > 0) {
            edit->cursor = at_column(edit, start_of_line(edit, start - 1), edit->preferred_column);
        } else if (key == RM_DOWN && end < edit->length) {
            edit->cursor = at_column(edit, end + 1, edit->preferred_column);
        }
    } else {
        edit->preferred_column = -1;
        if (key == RM_HOME || key == RM_END) {
            edit->cursor = key == RM_HOME ? start : end_of_line(edit, edit->cursor);
        } else if (key == RM_LEFT || key == RM_RIGHT) {
            if (edit->selected) {
                edit->cursor = key == RM_LEFT ? 0 : edit->length;
            } else {
                edit->cursor = key == RM_LEFT ? rm_prev_char(edit, edit->cursor)
                                              : rm_next_char(edit, edit->cursor);
            }
        }
    }
    edit->selected = false;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
