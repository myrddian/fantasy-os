/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "soccer.h"

#include <assert.h>

#define MM SOCCER_UNIT

static const SoccerPolicy idle = {{SOCCER_WAIT}};
static const SoccerPolicy kick = {{SOCCER_KICK}};

static void kickoff_and_halftime(void)
{
    SoccerMatch match;
    soccer_start(&match, 81, 0, SOCCER_RULE_HALF);
    int32_t first = match.kickoff;
    assert(first == 1 && match.attack[0] == 1);
    assert(match.ball.x == 0 && match.ball.y == 0);
    assert(match.robot[0].position.x <= -300 * MM);
    assert(match.robot[1].position.x > 0 && match.robot[1].position.x < 300 * MM);
    match.tick = match.half_ticks;
    assert(soccer_tick(&match, &idle, &idle) == SOCCER_HALF);
    assert(match.half == 1 && match.tick == 0 && match.clock_hold == 5 * 60 * SOCCER_TICKS);
    assert(match.kickoff == 1 - first && match.attack[0] == -1 && match.attack[1] == 1);
    assert(soccer_tick(&match, &idle, &idle) == SOCCER_PLAY);
    assert(match.tick == 0);
}

static void scoring(void)
{
    int32_t line = SOCCER_X + SOCCER_DEPTH - SOCCER_BALL;
    for (int32_t mirror = 0; mirror <= 1; mirror++) {
        SoccerMatch match;
        soccer_start(&match, 81, mirror, SOCCER_TRAIN_HALF);
        match.ball.x = line - 1;
        assert(soccer_tick(&match, &idle, &idle) == SOCCER_PLAY);
        match.velocity.x = 1;
        assert(soccer_tick(&match, &idle, &idle) == SOCCER_GOAL);
        assert(match.score[mirror] == 1 && match.score[1 - mirror] == 0);
        assert(match.kickoff == 1 - mirror && match.scorer == mirror && match.ball.x == 0);

        match.clock_hold = 0;
        match.half = 1;
        match.tick = match.half_ticks;
        match.score[0] = 14;
        match.score[1] = 2;
        assert(soccer_tick(&match, &idle, &idle) == SOCCER_FINISH);
        assert(match.score[0] == 12 && match.score[1] == 2);
    }

    SoccerMatch wall;
    soccer_start(&wall, 81, 0, SOCCER_TRAIN_HALF);
    wall.ball.x = SOCCER_X - SOCCER_BALL;
    wall.ball.y = SOCCER_MOUTH + 2 * MM;
    wall.velocity.x = 20 * MM;
    assert(soccer_tick(&wall, &idle, &idle) == SOCCER_PLAY);
    assert(wall.ball.x == SOCCER_X - SOCCER_BALL && wall.velocity.x < 0);
}

static void neutral_drop(void)
{
    SoccerMatch match;
    soccer_start(&match, 81, 0, SOCCER_TRAIN_HALF);
    match.ball = (SoccerPoint){-720 * MM, -244 * MM};
    match.robot[0].position = (SoccerPoint){-550 * MM, -250 * MM};
    match.last_ball = match.ball;
    for (int32_t i = 0; i < 2 * SOCCER_TICKS - 1; i++) {
        assert(soccer_tick(&match, &idle, &idle) == SOCCER_PLAY);
    }
    assert(soccer_tick(&match, &idle, &idle) == SOCCER_REF_DROP);
    assert(match.ball.x == -550 * MM && match.ball.y == 250 * MM);
    assert(match.drops == 1 && match.velocity.x == 0 && match.velocity.y == 0);
    soccer_drop(&match);
    assert(match.drops == 2 && match.ball.x == 0 && match.ball.y == 0);
}

static void solo_kick_range(void)
{
    SoccerMatch match;
    soccer_start(&match, 81, 0, SOCCER_TRAIN_HALF);
    match.robot[0].position = (SoccerPoint){-SOCCER_X + 50 * MM, 0};
    match.ball = (SoccerPoint){match.robot[0].position.x + SOCCER_BALL + SOCCER_ROBOT + 2 * MM, 0};
    int32_t initial_x = match.ball.x;
    soccer_physics(&match, &kick, &idle);
    assert(match.velocity.x >= 16 * MM);
    for (int32_t i = 0; i < 120; i++) {
        soccer_physics(&match, &idle, &idle);
        assert(match.ball.x < 0);
    }
    assert(match.velocity.x == 0 && match.ball.x > initial_x + 250 * MM);
}

static void replay(void)
{
    const SoccerPolicy player = {{SOCCER_CROWDED, SOCCER_CHASE, SOCCER_KICK}};
    SoccerMatch a, b;
    soccer_start(&a, 1090, 0, SOCCER_TRAIN_HALF);
    soccer_start(&b, 1090, 0, SOCCER_TRAIN_HALF);
    SoccerEvent event;
    do {
        event = soccer_tick(&a, &player, &kick);
        assert(soccer_tick(&b, &player, &kick) == event);
        assert(a.ball.x == b.ball.x && a.ball.y == b.ball.y);
        assert(a.score[0] == b.score[0] && a.score[1] == b.score[1]);
    } while (event != SOCCER_FINISH);
    assert(a.goals != 0);
}

int main(void)
{
    kickoff_and_halftime();
    scoring();
    neutral_drop();
    solo_kick_range();
    replay();
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
