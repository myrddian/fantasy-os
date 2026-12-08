/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef DEMO_ROBO_SOCCER_H
#define DEMO_ROBO_SOCCER_H

#include <stdbool.h>
#include <stdint.h>

#define SOCCER_UNIT 16
#define SOCCER_X (1000 * SOCCER_UNIT)
#define SOCCER_Y (700 * SOCCER_UNIT)
#define SOCCER_CORNER (140 * SOCCER_UNIT)
#define SOCCER_MOUTH (250 * SOCCER_UNIT)
#define SOCCER_DEPTH (74 * SOCCER_UNIT)
#define SOCCER_BALL (37 * SOCCER_UNIT)
#define SOCCER_ROBOT (110 * SOCCER_UNIT)
#define SOCCER_NODES 31
#define SOCCER_TRAIN_HALF 300
#define SOCCER_TICKS 60
#define SOCCER_RULE_HALF (10 * 60 * SOCCER_TICKS)

typedef struct SoccerPoint {
    int32_t x, y;
} SoccerPoint;

typedef struct SoccerRobot {
    SoccerPoint position, heading;
} SoccerRobot;

typedef enum SoccerAction {
    SOCCER_WAIT,
    SOCCER_CHASE,
    SOCCER_LINE_UP,
    SOCCER_KICK,
    SOCCER_GUARD,
    SOCCER_INTERCEPT,
    SOCCER_WING_UP,
    SOCCER_WING_DOWN,
    SOCCER_ACTIONS
} SoccerAction;

typedef enum SoccerSense {
    SOCCER_NEAR = 16,
    SOCCER_BEHIND,
    SOCCER_THREAT,
    SOCCER_AHEAD,
    SOCCER_CENTER,
    SOCCER_CROWDED,
    SOCCER_WALL,
    SOCCER_BALL_UP,
    SOCCER_RACING_HOME,
    SOCCER_SENSE_END
} SoccerSense;

typedef struct SoccerPolicy {
    uint8_t nodes[SOCCER_NODES];
} SoccerPolicy;

typedef enum SoccerEvent {
    SOCCER_PLAY,
    SOCCER_GOAL,
    SOCCER_REF_DROP,
    SOCCER_HALF,
    SOCCER_FINISH
} SoccerEvent;

typedef struct SoccerMatch {
    SoccerRobot robot[2];
    SoccerPoint ball, velocity, last_ball;
    int32_t attack[2], last_action[2], seed, kickoff, first_kickoff, scorer;
    int32_t score[2], tick, half_ticks, half, still, goals, drops;
    int32_t clock_hold;
} SoccerMatch;

typedef struct SoccerResults {
    int32_t wins, draws, losses, goal_difference, scored, conceded, drops;
} SoccerResults;

int32_t soccer_abs(int32_t number);
int32_t soccer_clamp(int32_t number, int32_t low, int32_t high);
int32_t soccer_range(SoccerPoint delta);
SoccerPoint soccer_delta(SoccerPoint from, SoccerPoint to);

void soccer_start(SoccerMatch *match, int32_t seed, int32_t mirror, int32_t half_ticks);
SoccerEvent soccer_tick(SoccerMatch *match, const SoccerPolicy *home, const SoccerPolicy *away);
void soccer_physics(SoccerMatch *match, const SoccerPolicy *home, const SoccerPolicy *away);
void soccer_goal_cap(SoccerMatch *match);
void soccer_drop(SoccerMatch *match);
const char *soccer_action_name(int32_t action);
int32_t soccer_action(const SoccerMatch *match, int32_t team, const SoccerPolicy *policy);
SoccerPoint soccer_target(const SoccerMatch *match, int32_t team, int32_t action);
const SoccerPolicy *soccer_opponent(int32_t style);
void soccer_series(SoccerResults *result, const SoccerPolicy *policy, int32_t seed,
                   int32_t style, bool (*service)(const SoccerMatch *));

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
