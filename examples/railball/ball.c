/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "match-rules.h"

static void set_trail(Ball *ball, int x, int y)
{
    for (int i = 0; i < 3; i++) {
        ball->trail_x[i] = x;
        ball->trail_y[i] = y;
    }
}

void reset_ball(Ball *ball, int x, int y)
{
    Ball serve = {0};
    serve.x = x * BALL_SCALE;
    serve.y = y * BALL_SCALE;
    serve.owner = FREE_BALL;
    set_trail(&serve, x, y);
    *ball = serve;
}

void release_ball(Match *match, int x, int y, int speed)
{
    Ball *ball = &match->ball;
    Runner *runner = &match->runners[ball->owner];
    int dx = x - runner->x;
    int dy = y - runner->y;
    int length = abs(dx) + abs(dy);
    if (length == 0) {
        dx = runner->facing;
        length = 1;
    }
    ball->x = (runner->x + sign(dx) * 9) * BALL_SCALE;
    ball->y = runner->y * BALL_SCALE;
    ball->vx = dx * speed / length;
    ball->vy = dy * speed / length;
    ball->owner = FREE_BALL;
    ball->spilled = false;
    ball->loose_ticks = 5;
    set_trail(ball, ball->x / BALL_SCALE, ball->y / BALL_SCALE);
    match->sound = THROW;
}

void dislodge_ball(Match *match, const Runner *carrier, int kick_x, int kick_y)
{
    Ball *ball = &match->ball;
    reset_ball(ball, carrier->x + carrier->facing * 8, carrier->y - 1);
    ball->vx = (carrier->vx + kick_x / 2) * BALL_SCALE / SKATE_UNIT;
    ball->vy = (carrier->vy + kick_y / 2) * BALL_SCALE / SKATE_UNIT;
    ball->spilled = true;
    ball->loose_ticks = 8;
}

static void capture_ball(Match *match)
{
    Ball *ball = &match->ball;
    for (int i = 0; i < RUNNERS; i++) {
        Runner *runner = &match->runners[i];
        if (runner->stagger == 0 &&
            distance(ball->x / BALL_SCALE, ball->y / BALL_SCALE, runner->x, runner->y) <= 12) {
            ball->owner = i;
            if (match->sound == QUIET) {
                match->sound = PICKUP;
            }
            return;
        }
    }
}

static void score_goal(Match *match, int side)
{
    match->score[side]++;
    match->receiving_team = 1 - side;
    match->sound = GOAL;
    if (match->score[side] == WIN_SCORE) {
        match->mode = match->mode == ATTRACT ? ATTRACT : FINAL;
        match->restart = 120;
    } else {
        match->restart = 55;
    }
}

static bool fly_ball(Match *match)
{
    Ball *ball = &match->ball;
    ball->x += ball->vx;
    ball->y += ball->vy;
    if (ball->y < TOP_RAIL * BALL_SCALE || ball->y > BOTTOM_RAIL * BALL_SCALE) {
        ball->y = clamp(ball->y, TOP_RAIL * BALL_SCALE, BOTTOM_RAIL * BALL_SCALE);
        ball->vy = -ball->vy;
        match->sound = RAIL_HIT;
    }
    if (ball->x <= LEFT_RAIL * BALL_SCALE || ball->x >= RIGHT_RAIL * BALL_SCALE) {
        if (abs(ball->y - MID_Y * BALL_SCALE) < GOAL_HALF * BALL_SCALE) {
            score_goal(match, ball->x >= RIGHT_RAIL * BALL_SCALE ? 0 : 1);
            return false;
        }
        ball->x = clamp(ball->x, LEFT_RAIL * BALL_SCALE + 1, RIGHT_RAIL * BALL_SCALE - 1);
        ball->vx = -ball->vx;
        match->sound = RAIL_HIT;
    }
    if (ball->spilled || match->tick % 4 == 0) {
        ball->vx -= sign(ball->vx);
        ball->vy -= sign(ball->vy);
    }
    return true;
}

void move_ball(Match *match)
{
    Ball *ball = &match->ball;
    for (int i = 2; i > 0; i--) {
        ball->trail_x[i] = ball->trail_x[i - 1];
        ball->trail_y[i] = ball->trail_y[i - 1];
    }
    ball->trail_x[0] = ball->x / BALL_SCALE;
    ball->trail_y[0] = ball->y / BALL_SCALE;
    if (ball->owner != FREE_BALL) {
        Runner *owner = &match->runners[ball->owner];
        ball->x = (owner->x + owner->facing * 9) * BALL_SCALE;
        ball->y = (owner->y - 1) * BALL_SCALE;
    } else if (!fly_ball(match)) {
        return;
    }
    if (ball->loose_ticks > 0) {
        ball->loose_ticks--;
    } else if (ball->owner == FREE_BALL) {
        capture_ball(match);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
