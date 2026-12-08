#ifndef RAILBALL_SCOREBOARD_H
#define RAILBALL_SCOREBOARD_H

#include "railball.h"

enum { VIEW_Y = 56, SCENE_KEY = 32 };
bool scoreboard_open(void);
bool scoreboard_draw(const Match *match, bool muted, bool *flip);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
