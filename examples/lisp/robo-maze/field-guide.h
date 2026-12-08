/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef ROBO_MAZE_FIELD_GUIDE_H
#define ROBO_MAZE_FIELD_GUIDE_H

#include <stdbool.h>

void rm_guide_invalidate(void);
void rm_guide_begin(void);
void rm_guide_next_topic(void);
bool rm_guide_arrow(int key);
bool rm_guide_leave(void);
void rm_guide_click(int px, int py);
bool rm_guide_draw(void);
bool rm_guide_tick(void);
void rm_guide_hide(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
