/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef ROBO_MAZE_PRACTICE_ROBOT_H
#define ROBO_MAZE_PRACTICE_ROBOT_H

#include <stdbool.h>

/* Four glyph columns by six rows, with the axle at (16, 48) in pixels.
 * Angles increase clockwise from north. Travel is measured in pixels down the floor. */
enum { RM_ROBOT_GLYPH = 512, RM_ROBOT_QUARTER = 8, RM_ROBOT_REVOLUTION = 32 };
bool rm_robot_pose(int angle, int offset_y);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
