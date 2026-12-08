/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "match-rules.h"

static int attack(int runner)
{
    return team(runner) == 0 ? 1 : -1;
}

static void serve(Match *match, int recipient)
{
    for (int i = 0; i < RUNNERS; i++) {
        int slot = i % TEAM_SIZE;
        Runner runner = {0};
        runner.x = MID_X - attack(i) * (slot == 0 ? 38 : 70);
        runner.y = MID_Y + (slot == 1 ? -38 : slot == 2 ? 38 : 0);
        runner.facing = attack(i);
        match->runners[i] = runner;
    }
    for (int i = 0; i < BOARD_IMPACTS; i++) {
        match->impacts[i].remaining = 0;
    }
    int x = MID_X;
    int y = MID_Y;
    if (recipient != FREE_BALL) {
        x = match->runners[recipient].x + attack(recipient) * 12;
    }
    reset_ball(&match->ball, x, y);
}

void match_start(Match *match, enum MatchMode mode)
{
    match->score[0] = 0;
    match->score[1] = 0;
    match->ticks_left = MATCH_TICKS;
    match->tick = 0;
    match->restart = 0;
    match->receiving_team = 0;
    match->mode = mode;
    match->faceoff = mode == PLAYING ? 180 : 0;
    match->count_call = match->faceoff / 60;
    match->grunt = -1;
    match->sound = mode == PLAYING ? QUIET : WHISTLE;
    serve(match, FREE_BALL);
}

static bool throwing(const Runner *runner)
{
    return runner->action == SKATE_SHOT || runner->action == SKATE_PASS;
}

static int pass_target(int runner, int aim)
{
    return team(runner) * TEAM_SIZE + (aim <= 0 ? 1 : 2);
}

static void start_throw(Match *match, int i, enum SkateAction action, int aim)
{
    Runner *runner = &match->runners[i];
    int dx = match->runners[pass_target(i, aim)].x - runner->x;
    runner->action = action;
    runner->action_tick = 0;
    runner->aim = aim;
    runner->throw_facing = action == SKATE_SHOT ? attack(i) : dx == 0 ? runner->facing : sign(dx);
}

static void start_dash(Match *match, int i, int duration, int recovery)
{
    Runner *runner = &match->runners[i];
    match->grunt = i;
    runner->action = SKATE_DASH;
    runner->action_tick = 0;
    runner->dash = duration;
    runner->recovery = recovery;
}

static void step_action(Match *match, int i)
{
    Runner *runner = &match->runners[i];
    if (runner->action == SKATE_NONE) {
        return;
    }
    runner->action_tick++;
    if (runner->action == SKATE_DASH) {
        if (runner->action_tick >= DASH_END) {
            runner->action = SKATE_NONE;
        }
        return;
    }
    int age = runner->action_tick;
    if ((age <= THROW_RELEASE && match->ball.owner != i) || age >= THROW_END) {
        runner->action = SKATE_NONE;
    } else if (age == THROW_RELEASE) {
        if (runner->action == SKATE_SHOT) {
            release_ball(match, attack(i) > 0 ? RIGHT_RAIL : LEFT_RAIL,
                         MID_Y + runner->aim * 16, 12 * BALL_SCALE);
        } else {
            const Runner *target = &match->runners[pass_target(i, runner->aim)];
            release_ball(match, target->x, target->y, 9 * BALL_SCALE);
        }
    }
}

static int nearest_runner(const Match *match, int first, int end, int x, int y)
{
    int best = -1;
    int best_distance = ARENA_W + ARENA_H;
    for (int i = first; i < end; i++) {
        if (match->runners[i].knocked_down) {
            continue;
        }
        int range = distance(x, y, match->runners[i].x, match->runners[i].y);
        if (range < best_distance) {
            best = i;
            best_distance = range;
        }
    }
    return best;
}

static void move_bot(Match *match, int i, int chaser)
{
    Runner *runner = &match->runners[i];
    const Ball *ball = &match->ball;
    int bx = ball->x / BALL_SCALE;
    int by = ball->y / BALL_SCALE;
    int dir = attack(i);
    int speed = 2 + ((match->tick + i) % 4 == 0);
    int slot = i % TEAM_SIZE;
    int x = clamp(bx - dir * (slot == 0 ? 60 : 35), LEFT_RAIL + 32, RIGHT_RAIL - 32);
    int y = MID_Y + (slot == 1 ? -51 : slot == 2 ? 51 : 0);

    if (ball->owner == i) {
        x = MID_X + dir * (MID_X - LEFT_RAIL - 19);
        y = MID_Y + (slot == 1 ? -12 : 12);
        speed = 3;
        if (!throwing(runner) && dir * (runner->x - MID_X) >= MID_X - LEFT_RAIL - 56 &&
            abs(runner->y - MID_Y) <= 29) {
            start_throw(match, i, SKATE_SHOT, slot == 1 ? 1 : -1);
        }
    } else if (chaser == i && (ball->owner == FREE_BALL || team(ball->owner) != team(i))) {
        x = bx;
        y = by;
        if (ball->owner != FREE_BALL && distance(x, y, runner->x, runner->y) < 38 &&
            runner->recovery == 0 && !throwing(runner)) {
            start_dash(match, i, 7, 55);
        }
    }
    if (runner->dash > 0) {
        speed = 5;
    }
    skate_to(runner, x, y, speed);
}

static void move_player(Match *match, const Controls *controls)
{
    Runner *runner = &match->runners[0];
    if (!throwing(runner)) {
        if (match->ball.owner == 0 && (controls->pass || controls->action)) {
            start_throw(match, 0, controls->pass ? SKATE_PASS : SKATE_SHOT, controls->dy);
        } else if (controls->action && runner->recovery == 0) {
            start_dash(match, 0, 10, 36);
        }
    }
    int dx = controls->dx;
    if (runner->dash > 0 && dx == 0 && controls->dy == 0) {
        dx = runner->facing;
    }
    skate(runner, dx, controls->dy, runner->dash > 0 ? 6 : 3);
}

static void slide_checked_runner(Match *match, Runner *runner)
{
    if (coast_after_check(match, runner) && match->sound == QUIET) {
        match->sound = BOARD_HIT;
    }
}

static void move_runners(Match *match, const Controls *controls)
{
    int bx = match->ball.x / BALL_SCALE;
    int by = match->ball.y / BALL_SCALE;
    int chaser[2] = {
        nearest_runner(match, match->mode == PLAYING ? 1 : 0, TEAM_SIZE, bx, by),
        nearest_runner(match, TEAM_SIZE, RUNNERS, bx, by)
    };
    for (int i = 0; i < RUNNERS; i++) {
        if (match->runners[i].dash > 0) {
            match->runners[i].dash--;
        }
        if (match->runners[i].recovery > 0) {
            match->runners[i].recovery--;
        }
        if (match->runners[i].stagger > 0) {
            slide_checked_runner(match, &match->runners[i]);
            continue;
        }
        step_action(match, i);
        if (i == 0 && match->mode == PLAYING) {
            move_player(match, controls);
        } else {
            move_bot(match, i, chaser[team(i)]);
        }
    }
}

static void finish_poses(Match *match)
{
    for (int i = 0; i < RUNNERS; i++) {
        Runner *runner = &match->runners[i];
        if (runner->knocked_down) {
            slide_checked_runner(match, runner);
        } else if (throwing(runner) && runner->action_tick < THROW_RELEASE) {
            runner->action = SKATE_NONE;
        } else if (runner->action != SKATE_NONE) {
            int end = runner->action == SKATE_DASH ? DASH_END : THROW_END;
            if (++runner->action_tick >= end) {
                runner->action = SKATE_NONE;
            }
        }
    }
}

void match_step(Match *match, const Controls *controls)
{
    match->sound = QUIET;
    match->count_call = 0;
    match->grunt = -1;
    for (int i = 0; i < BOARD_IMPACTS; i++) {
        if (match->impacts[i].remaining > 0) {
            match->impacts[i].remaining--;
        }
    }
    if (controls->start && match->mode != PLAYING) {
        match_start(match, PLAYING);
        return;
    }
    if (match->faceoff > 0) {
        if (--match->faceoff == 0) {
            match->sound = WHISTLE;
        } else if (match->faceoff % 60 == 0) {
            match->count_call = match->faceoff / 60;
        }
        return;
    }
    if (match->mode == FINAL) {
        finish_poses(match);
        return;
    }
    if (match->restart > 0) {
        finish_poses(match);
        match->restart--;
        if (match->restart == 0) {
            if (match->score[0] == WIN_SCORE || match->score[1] == WIN_SCORE) {
                match_start(match, ATTRACT);
            } else {
                serve(match, match->receiving_team * TEAM_SIZE);
                match->faceoff = match->mode == PLAYING ? 180 : 0;
                match->count_call = match->faceoff / 60;
                match->sound = match->faceoff ? QUIET : WHISTLE;
            }
        }
        return;
    }
    if (match->ticks_left == 0) {
        if (match->mode == ATTRACT) {
            match_start(match, ATTRACT);
        } else {
            match->mode = FINAL;
            match->sound = BUZZER;
        }
        return;
    }

    match->ticks_left--;
    if (match->ticks_left <= 180 && match->ticks_left % 60 == 0) {
        match->count_call = match->ticks_left / 60;
    }
    match->tick++;
    move_runners(match, controls);
    resolve_checks(match);
    move_ball(match);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
