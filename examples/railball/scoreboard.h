/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef RAILBALL_SCOREBOARD_H
#define RAILBALL_SCOREBOARD_H

#include "railball.h"

enum { VIEW_Y = 56, SCENE_KEY = 32 };
bool scoreboard_open(void);
bool scoreboard_draw(const Match *match, bool muted, bool *flip);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
