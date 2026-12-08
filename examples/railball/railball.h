/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef RAILBALL_H
#define RAILBALL_H

#include <stdbool.h>
#include <stdint.h>

enum {
    VIEW_W = 320, VIEW_H = 192, ARENA_W = 480, ARENA_H = 256,
    LEFT_RAIL = 16, RIGHT_RAIL = ARENA_W - 16, TOP_RAIL = 16, BOTTOM_RAIL = ARENA_H - 16,
    MID_X = ARENA_W / 2, MID_Y = ARENA_H / 2,
    GOAL_HALF = 24, TEAM_SIZE = 3, RUNNERS = 6, MATCH_TICKS = 90 * 60,
    FREE_BALL = -1, BALL_SCALE = 8, WIN_SCORE = 7
};

enum MatchMode { ATTRACT, PLAYING, FINAL };
enum MatchSound { QUIET, RAIL_HIT, THROW, PICKUP, BODY_CHECK, BOARD_HIT, GOAL, WHISTLE, BUZZER };
enum SkateView { SKATE_SIDE, SKATE_FRONT, SKATE_BACK, SKATE_VIEWS };
enum SkateAction { SKATE_NONE, SKATE_SHOT, SKATE_PASS, SKATE_DASH };
enum {
    STRIDE_FRAMES = 12, STRIDE_PIXELS = 5, ACTION_FRAMES = 5,
    CARVE_FRAMES = 3, BRAKE_FRAMES = 3,
    CARVE_FIRST = 1 + STRIDE_FRAMES + 3 * ACTION_FRAMES,
    BRAKE_FIRST = CARVE_FIRST + CARVE_FRAMES,
    RECOIL_FIRST = BRAKE_FIRST + BRAKE_FRAMES, RECOIL_FRAMES = 3,
    SKATE_POSES = RECOIL_FIRST + RECOIL_FRAMES,
    FALL_TICKS = 52, RISE_TICKS = 23,
    SKATE_UNIT = 16, BOARD_IMPACTS = 4, IMPACT_TICKS = 15, SPRAY_SPEED = 3 * SKATE_UNIT,
    THROW_RELEASE = 4, THROW_END = 15, DASH_END = 13
};

typedef struct {
    int x, y;
    int facing;
    int dash, recovery;
    enum SkateView view;
    int stride;
    bool skating, knocked_down;
    int vx, vy, sub_x, sub_y;
    int bank, brake_pose, stagger;
    enum SkateAction action;
    int action_tick, aim, throw_facing;
} Runner;

typedef struct {
    int x, y, vx, vy;
    int owner, loose_ticks;
    int trail_x[3], trail_y[3];
    bool spilled;
} Ball;

typedef struct {
    int x, y, nx, ny, speed, remaining;
} BoardImpact;

typedef struct {
    BoardImpact impacts[BOARD_IMPACTS];
    Runner runners[RUNNERS];
    Ball ball;
    int score[2];
    int faceoff, count_call, grunt;
    int ticks_left, tick, restart, receiving_team;
    enum MatchMode mode;
    enum MatchSound sound;
} Match;

typedef struct {
    int dx, dy;
    bool action, pass, start, quit, mute;
} Controls;

void match_start(Match *match, enum MatchMode mode);
void match_step(Match *match, const Controls *controls);

bool arena_open(void);
bool arena_draw(const Match *match, bool muted);
bool audio_open(void);
void audio_update(const Match *match, bool muted);
void audio_close(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
