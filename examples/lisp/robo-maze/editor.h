/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef ROBO_MAZE_EDITOR_H
#define ROBO_MAZE_EDITOR_H

#define RM_SOURCE_BYTES 8192

enum EditorResult { RM_EDIT_CANCEL, RM_EDIT_APPLY, RM_EDIT_RUN };

void rm_editor_begin(const char *source);
int rm_editor_edit(const char *message, int fault);
const char *rm_editor_text(void);
void rm_editor_hide(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
