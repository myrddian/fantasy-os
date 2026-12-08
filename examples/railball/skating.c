/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "match-rules.h"

enum {
    PUSH = SKATE_UNIT, STEER = 12, BRAKE = 8,
    DASH_PUSH = 40, FAST_BRAKE = 16, CRUISE = 3 * SKATE_UNIT
};

static int approach(int current, int target, int step)
{
    return current + clamp(target - current, -step, step);
}

static int axis_speed(int velocity, int direction, int speed, bool dash, bool turn)
{
    int step = dash ? DASH_PUSH : turn ? STEER : PUSH;
    if (abs(velocity) > CRUISE && !dash) {
        step = FAST_BRAKE;
    } else if (direction == 0) {
        step = BRAKE;
    }
    return approach(velocity, direction * speed, step);
}

/* Keep subpixel displacement when the skater is between two visible positions. */
static int advance(int position, int *fraction, int *velocity, int low, int high)
{
    int next = position * SKATE_UNIT + *fraction + *velocity;
    if (next <= low * SKATE_UNIT || next >= high * SKATE_UNIT) {
        next = clamp(next, low * SKATE_UNIT, high * SKATE_UNIT);
        *velocity = 0;
    }
    *fraction = next % SKATE_UNIT;
    return next / SKATE_UNIT;
}

static void update_pose(Runner *runner, int bank, bool braking, int pixels)
{
    int vx = runner->vx;
    int vy = runner->vy;
    int pace = abs(vx) + abs(vy);
    runner->skating = pace > 0;
    runner->brake_pose = braking && pace > 0 ? clamp(pace / SKATE_UNIT, 1, BRAKE_FRAMES) : 0;
    runner->bank = pace > 0 ? approach(runner->bank, bank, 1) : 0;
    if (pace == 0) {
        runner->stride = 0;
        return;
    }

    /* Use the current heading until the other axis clearly takes over. */
    if (abs(vx) > abs(vy) + 4 || (runner->view == SKATE_SIDE && abs(vx) + 4 >= abs(vy))) {
        if (vx != 0) {
            runner->facing = sign(vx);
        }
        runner->view = SKATE_SIDE;
    } else {
        runner->view = vy > 0 ? SKATE_FRONT : SKATE_BACK;
    }
    runner->stride = (runner->stride + pixels) % (STRIDE_FRAMES * STRIDE_PIXELS);
}

static void glide(Runner *runner)
{
    runner->x = advance(runner->x, &runner->sub_x, &runner->vx, LEFT_RAIL + 8, RIGHT_RAIL - 8);
    runner->y = advance(runner->y, &runner->sub_y, &runner->vy, TOP_RAIL + 8, BOTTOM_RAIL - 8);
}

static void record_impact(Match *match, int x, int y, int nx, int ny, int speed)
{
    int slot = 0;
    for (int i = 1; i < BOARD_IMPACTS; i++) {
        if (match->impacts[i].remaining < match->impacts[slot].remaining) {
            slot = i;
        }
    }
    match->impacts[slot] = (BoardImpact){x, y, nx, ny, speed, IMPACT_TICKS};
}

bool coast_after_check(Match *match, Runner *runner)
{
    int vx = runner->vx;
    int vy = runner->vy;
    glide(runner);

    /* A clamped axis lost its incoming velocity at the board. Reflect just
       that component, so a glancing skater still travels along the wall. */
    bool rebound = false;
    int drag = 3;
    if (runner->knocked_down) {
        if (runner->vx == 0 && vx != 0) {
            runner->vx = -vx * 3 / 4;
            if (abs(runner->vx) > 1) {
                record_impact(match, vx < 0 ? LEFT_RAIL : RIGHT_RAIL, runner->y,
                              sign(vx), 0, abs(vx));
                rebound = true;
            }
        }
        if (runner->vy == 0 && vy != 0) {
            runner->vy = -vy * 3 / 4;
            if (abs(runner->vy) > 1) {
                record_impact(match, runner->x, vy < 0 ? TOP_RAIL : BOTTOM_RAIL,
                              0, sign(vy), abs(vy));
                rebound = true;
            }
        }
        if (rebound && runner->stagger < RISE_TICKS + 9) {
            runner->stagger = RISE_TICKS + 9;
        }
        drag = runner->stagger > RISE_TICKS ? 1 : BRAKE;
    }
    runner->vx = approach(runner->vx, 0, drag);
    runner->vy = approach(runner->vy, 0, drag);
    if (--runner->stagger == 0) {
        runner->knocked_down = false;
    }
    return rebound;
}

void skate(Runner *runner, int dx, int dy, int speed)
{
    int x = runner->x;
    int y = runner->y;
    int vx = runner->vx;
    int vy = runner->vy;
    dx = sign(dx);
    dy = sign(dy);
    int lateral = vx * dy - vy * dx;
    bool turn = abs(lateral) >= SKATE_UNIT;
    bool braking = (dx == 0 && dy == 0) || vx * dx + vy * dy < 0;
    int bank = turn ? (dx != 0 ? dx : -sign(lateral)) *
                          clamp(abs(lateral) / SKATE_UNIT, 1, CARVE_FRAMES) : 0;
    int goal = speed * SKATE_UNIT;
    if (dx != 0 && dy != 0) {
        goal = goal * 11 / 16;
    }
    runner->vx = axis_speed(vx, dx, goal, runner->dash > 0, turn);
    runner->vy = axis_speed(vy, dy, goal, runner->dash > 0, turn);
    glide(runner);
    update_pose(runner, bank, braking, abs(runner->x - x) + abs(runner->y - y));
}

static int steer_to(int delta, int velocity, int speed)
{
    /* Estimate stopping distance so a bot can brake before reaching its target. */
    int stopping = velocity * velocity / (2 * BRAKE * SKATE_UNIT);
    int margin = velocity * delta > 0 && stopping > speed ? stopping : speed;
    return abs(delta) >= margin ? sign(delta) : 0;
}

void skate_to(Runner *runner, int x, int y, int speed)
{
    skate(runner, steer_to(x - runner->x, runner->vx, speed),
          steer_to(y - runner->y, runner->vy, speed), speed);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
