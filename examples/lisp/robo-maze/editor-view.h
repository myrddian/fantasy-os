/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef ROBO_MAZE_EDITOR_VIEW_H
#define ROBO_MAZE_EDITOR_VIEW_H

#include "editor-buffer.h"

void rm_editor_click(EditorBuffer *edit, int px, int py);
bool rm_editor_draw(const EditorBuffer *edit, const char *message);
void rm_editor_view_invalidate(void);
void rm_editor_view_reset(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
