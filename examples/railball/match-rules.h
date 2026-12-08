/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef RAILBALL_MATCH_RULES_H
#define RAILBALL_MATCH_RULES_H

#include "railball.h"

#include <stdlib.h>

static inline int sign(int value)
{
    return (value > 0) - (value < 0);
}

static inline int clamp(int value, int low, int high)
{
    if (value < low) {
        return low;
    }
    return value > high ? high : value;
}

static inline int team(int runner)
{
    return runner / TEAM_SIZE;
}

static inline int distance(int x, int y, int other_x, int other_y)
{
    return abs(x - other_x) + abs(y - other_y);
}

void reset_ball(Ball *ball, int x, int y);
void release_ball(Match *match, int x, int y, int speed);
void dislodge_ball(Match *match, const Runner *carrier, int kick_x, int kick_y);
void resolve_checks(Match *match);
bool coast_after_check(Match *match, Runner *runner);
void move_ball(Match *match);
void skate(Runner *runner, int dx, int dy, int speed);
void skate_to(Runner *runner, int x, int y, int speed);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
