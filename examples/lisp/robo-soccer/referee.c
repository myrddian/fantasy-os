/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "soccer.h"

#define STALLED_TICKS (2 * SOCCER_TICKS)
#define STALLED_MOTION (24 * SOCCER_UNIT)

static int32_t squared_range(SoccerPoint a, SoccerPoint b)
{
    SoccerPoint delta = soccer_delta(a, b);
    return delta.x * delta.x + delta.y * delta.y;
}

static void kickoff(SoccerMatch *match, int32_t team, int32_t offset)
{
    match->kickoff = team;
    match->ball.x = 0;
    match->ball.y = 0;
    match->last_ball = match->ball;
    match->velocity = match->ball;
    match->still = 0;
    for (int32_t i = 0; i < 2; i++) {
        int32_t distance = i == team ? 175 : 355 + offset % 240;
        int32_t lateral = i == team ? offset % 101 - 50 : offset % 411 - 205;
        match->robot[i].position.x = -match->attack[i] * distance * SOCCER_UNIT;
        match->robot[i].position.y = lateral * SOCCER_UNIT;
        match->last_action[i] = SOCCER_WAIT;
        match->robot[i].heading.x = match->attack[i] * SOCCER_UNIT;
        match->robot[i].heading.y = 0;
    }
}

void soccer_start(SoccerMatch *match, int32_t seed, int32_t mirror, int32_t half_ticks)
{
    *match = (SoccerMatch){0};
    match->seed = seed;
    match->half_ticks = half_ticks;
    match->first_kickoff = (seed & 1) ^ mirror;
    match->attack[0] = mirror ? -1 : 1;
    match->attack[1] = -match->attack[0];
    match->scorer = -1;
    kickoff(match, match->first_kickoff, seed);
}

void soccer_goal_cap(SoccerMatch *match)
{
    for (int32_t i = 0; i < 2; i++) {
        if (match->score[i] > match->score[1 - i] + 10) {
            match->score[i] = match->score[1 - i] + 10;
        }
    }
}

void soccer_drop(SoccerMatch *match)
{
    static const SoccerPoint spots[] = {
        {0, 0},
        {-550 * SOCCER_UNIT, -SOCCER_MOUTH}, {-550 * SOCCER_UNIT, SOCCER_MOUTH},
        {550 * SOCCER_UNIT, -SOCCER_MOUTH}, {550 * SOCCER_UNIT, SOCCER_MOUTH}
    };
    const int32_t radius = SOCCER_ROBOT + SOCCER_BALL;
    int32_t best = -1, shortest = 0;
    for (int32_t i = 0; i < 5; i++) {
        SoccerPoint spot = spots[i];
        spot.x *= match->attack[0];
        int32_t distance = squared_range(spot, match->ball);
        if (distance > STALLED_MOTION * STALLED_MOTION &&
            (best < 0 || distance < shortest) &&
            squared_range(spot, match->robot[0].position) >= radius * radius &&
            squared_range(spot, match->robot[1].position) >= radius * radius) {
            shortest = distance;
            best = i;
        }
    }
    if (best >= 0) {
        match->ball = spots[best];
        match->ball.x *= match->attack[0];
        match->velocity = spots[0];
        match->drops++;
    }
    match->still = 0;
    match->last_ball = match->ball;
}

static SoccerEvent boundary(SoccerMatch *match)
{
    if (match->half++ == 0) {
        match->attack[0] = -match->attack[0];
        match->attack[1] = -match->attack[1];
        match->tick = 0;
        kickoff(match, 1 - match->first_kickoff, match->seed);
        if (match->half_ticks == SOCCER_RULE_HALF) {
            match->clock_hold = 5 * 60 * SOCCER_TICKS;
        }
        return SOCCER_HALF;
    }
    soccer_goal_cap(match);
    return SOCCER_FINISH;
}

SoccerEvent soccer_tick(SoccerMatch *match, const SoccerPolicy *home, const SoccerPolicy *away)
{
    if (match->half == 2) {
        return SOCCER_FINISH;
    }
    if (match->clock_hold > 0) {
        match->clock_hold--;
        return SOCCER_PLAY;
    }
    if (match->tick == match->half_ticks) {
        return boundary(match);
    }

    soccer_physics(match, home, away);
    match->tick++;
    if (soccer_abs(match->ball.x) >= SOCCER_X + SOCCER_DEPTH - SOCCER_BALL &&
        soccer_abs(match->ball.y) <= SOCCER_MOUTH - SOCCER_BALL) {
        int32_t direction = match->ball.x > 0 ? 1 : -1;
        int32_t team = direction == match->attack[0] ? 0 : 1;
        match->scorer = team;
        match->score[team]++;
        match->goals++;
        kickoff(match, 1 - team, match->seed + 71 * match->goals);
        return SOCCER_GOAL;
    }

    if (squared_range(match->last_ball, match->ball) >= STALLED_MOTION * STALLED_MOTION) {
        match->last_ball = match->ball;
        match->still = 0;
    } else if (++match->still == STALLED_TICKS) {
        int32_t drops = match->drops;
        soccer_drop(match);
        if (match->drops != drops) {
            return SOCCER_REF_DROP;
        }
    }
    return SOCCER_PLAY;
}

void soccer_series(SoccerResults *result, const SoccerPolicy *policy, int32_t seed,
                   int32_t style, bool (*service)(const SoccerMatch *))
{
    SoccerMatch match;
    const SoccerPolicy *opponent = soccer_opponent(style);
    uint32_t service_tick = 0;
    *result = (SoccerResults){0};
    for (int32_t mirror = 0; mirror < 2; mirror++) {
        soccer_start(&match, seed, mirror, SOCCER_TRAIN_HALF);
        while (soccer_tick(&match, policy, opponent) != SOCCER_FINISH) {
            if (service && (++service_tick & 15u) == 0 && !service(&match)) {
                return;
            }
        }
        int32_t delta = match.score[0] - match.score[1];
        if (delta > 0) {
            result->wins++;
        } else if (delta < 0) {
            result->losses++;
        } else {
            result->draws++;
        }
        result->goal_difference += delta;
        result->scored += match.score[0];
        result->conceded += match.score[1];
        result->drops += match.drops;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
