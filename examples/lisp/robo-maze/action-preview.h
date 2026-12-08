/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef ROBO_MAZE_ACTION_PREVIEW_H
#define ROBO_MAZE_ACTION_PREVIEW_H

#include <stdbool.h>

enum PreviewAction { PREVIEW_FORWARD, PREVIEW_BACK, PREVIEW_LEFT, PREVIEW_RIGHT, PREVIEW_WAIT };
void rm_preview_start(enum PreviewAction action);
bool rm_preview_tick(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
