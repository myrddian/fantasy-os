/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "soccer.h"

static const SoccerPolicy opponents[] = {
    {{SOCCER_KICK}},
    {{SOCCER_THREAT, SOCCER_KICK, SOCCER_GUARD}},
    {{SOCCER_BEHIND, SOCCER_KICK, SOCCER_LINE_UP}}
};

const SoccerPolicy *soccer_opponent(int32_t style)
{
    return &opponents[style];
}

const char *soccer_action_name(int32_t action)
{
    static const char *names[] = {
        "WAIT", "CHASE", "LINE-UP", "KICK", "GUARD", "INTERCEPT", "WING-UP", "WING-DOWN"
    };
    return names[action];
}

static bool senses(const SoccerMatch *match, int32_t team, uint32_t sense)
{
    SoccerPoint position = match->robot[team].position;
    SoccerPoint ball = match->ball;
    SoccerPoint relative = soccer_delta(position, ball);
    int32_t direction = match->attack[team];
    switch (sense) {
        case SOCCER_NEAR:
            return soccer_range(relative) <= 235 * SOCCER_UNIT;
        case SOCCER_BEHIND:
            return direction * relative.x > 30 * SOCCER_UNIT;
        case SOCCER_THREAT:
            return direction * (ball.x + 12 * match->velocity.x) < -270 * SOCCER_UNIT;
        case SOCCER_AHEAD:
            return direction * ball.x > 100 * SOCCER_UNIT;
        case SOCCER_CENTER:
            return soccer_abs(relative.y) < 105 * SOCCER_UNIT;
        case SOCCER_CROWDED:
            return soccer_range(soccer_delta(ball, match->robot[1 - team].position)) <
                   250 * SOCCER_UNIT;
        case SOCCER_WALL:
            return soccer_abs(ball.y) >= 500 * SOCCER_UNIT;
        case SOCCER_BALL_UP:
            return ball.y < position.y;
        case SOCCER_RACING_HOME:
            return direction * match->velocity.x < -3 * SOCCER_UNIT;
        default:
            return false;
    }
}

int32_t soccer_action(const SoccerMatch *match, int32_t team, const SoccerPolicy *policy)
{
    uint32_t index = 0;
    while (policy->nodes[index] >= SOCCER_NEAR) {
        index = 2 * index + (senses(match, team, policy->nodes[index]) ? 1 : 2);
    }
    return policy->nodes[index];
}

static SoccerPoint behind_ball(SoccerPoint ball, SoccerPoint goal, int32_t direction)
{
    SoccerPoint aim = soccer_delta(ball, goal);
    int32_t range = soccer_range(aim);
    if (range != 0) {
        ball.x -= 177 * SOCCER_UNIT * aim.x / range;
        ball.y -= 177 * SOCCER_UNIT * aim.y / range;
    }
    if (direction * ball.x < -SOCCER_X + SOCCER_ROBOT) {
        ball.x = direction * (-SOCCER_X + SOCCER_ROBOT);
    }
    return ball;
}

SoccerPoint soccer_target(const SoccerMatch *match, int32_t team, int32_t action)
{
    SoccerPoint position = match->robot[team].position;
    SoccerPoint ball = match->ball;
    int32_t direction = match->attack[team];
    SoccerPoint goal = {direction * SOCCER_X, 0};
    switch (action) {
        case SOCCER_CHASE:
        case SOCCER_KICK:
            return ball;
        case SOCCER_LINE_UP: {
            SoccerPoint target = behind_ball(ball, goal, direction);
            if (direction * (position.x - ball.x) >= -55 * SOCCER_UNIT &&
                soccer_abs(ball.y - position.y) < 170 * SOCCER_UNIT) {
                target.y += (ball.y >= 0 ? -1 : 1) * 230 * SOCCER_UNIT;
            }
            return target;
        }
        case SOCCER_GUARD: {
            SoccerPoint target = {direction * (-SOCCER_X + 210 * SOCCER_UNIT),
                                  soccer_clamp(ball.y, -275 * SOCCER_UNIT, 275 * SOCCER_UNIT)};
            return target;
        }
        case SOCCER_INTERCEPT: {
            SoccerPoint target = {ball.x + 10 * match->velocity.x, ball.y + 10 * match->velocity.y};
            return target;
        }
        case SOCCER_WING_UP:
        case SOCCER_WING_DOWN: {
            SoccerPoint target = {ball.x - direction * 110 * SOCCER_UNIT,
                                  ball.y + (action == SOCCER_WING_UP ? -1 : 1) * 195 * SOCCER_UNIT};
            return target;
        }
        default:
            return position;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
