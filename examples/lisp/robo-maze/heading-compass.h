#ifndef ROBO_MAZE_HEADING_COMPASS_H
#define ROBO_MAZE_HEADING_COMPASS_H

#include <stdbool.h>

void rm_compass_reset(void);
void rm_compass_turn(int direction);
bool rm_compass_draw(void);
bool rm_compass_tick(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
