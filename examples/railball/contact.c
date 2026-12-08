/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "match-rules.h"

enum { CONTACT_RADIUS = 13, STAGGER_SPEED = 40, SPILL_SPEED = 56, KNOCKDOWN_SPEED = 6 * SKATE_UNIT };

/* A shoulder check transfers only the closing velocity along the line of contact.
   Skating alongside an opponent leaves both skaters' tangential speed intact. */
static void stagger(Match *match, int i, int closing, int kick_x, int kick_y)
{
    Runner *runner = &match->runners[i];
    runner->knocked_down = closing >= KNOCKDOWN_SPEED;
    runner->stagger = runner->knocked_down ? FALL_TICKS : clamp(8 + closing / 8, 13, 24);
    runner->dash = 0;
    runner->action = SKATE_NONE;
    runner->bank = 0;
    runner->brake_pose = 0;
    runner->skating = false;
    if (closing >= SPILL_SPEED && match->ball.owner == i) {
        dislodge_ball(match, runner, kick_x, kick_y);
    }
    match->grunt = i;
    match->sound = BODY_CHECK;
}

static void check_pair(Match *match, int i, int j)
{
    Runner *a = &match->runners[i];
    Runner *b = &match->runners[j];
    int dx = b->x - a->x;
    int dy = b->y - a->y;
    if (a->stagger || b->stagger || abs(dx) > CONTACT_RADIUS || abs(dy) > CONTACT_RADIUS) {
        return;
    }
    int major = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
    int minor = abs(dx) + abs(dy) - major;
    int length = major + (3 * minor + 4) / 8;
    if (length == 0 || length > CONTACT_RADIUS) {
        return;
    }
    int approach_a = (a->vx * dx + a->vy * dy) / length;
    int approach_b = -(b->vx * dx + b->vy * dy) / length;
    int closing = approach_a + approach_b;
    if (closing <= 0) {
        return;
    }
    int kick_x = closing * dx * 3 / (4 * length);
    int kick_y = closing * dy * 3 / (4 * length);
    a->vx -= kick_x;
    a->vy -= kick_y;
    b->vx += kick_x;
    b->vy += kick_y;
    if (closing >= STAGGER_SPEED) {
        /* Equally committed opponents can both lose their footing. */
        if (approach_b + 4 >= approach_a) {
            stagger(match, i, closing, -kick_x, -kick_y);
        }
        if (approach_a + 4 >= approach_b) {
            stagger(match, j, closing, kick_x, kick_y);
        }
    }
}

void resolve_checks(Match *match)
{
    for (int i = 0; i < TEAM_SIZE; i++) {
        for (int j = TEAM_SIZE; j < RUNNERS; j++) {
            check_pair(match, i, j);
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
