/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "soccer.h"

#define DRIVE (10 * SOCCER_UNIT)
#define KICK (18 * SOCCER_UNIT)
#define CONTACT (SOCCER_BALL + SOCCER_ROBOT)

int32_t soccer_abs(int32_t number)
{
    return number < 0 ? -number : number;
}

int32_t soccer_clamp(int32_t number, int32_t low, int32_t high)
{
    if (number < low) {
        return low;
    }
    return number > high ? high : number;
}

SoccerPoint soccer_delta(SoccerPoint from, SoccerPoint to)
{
    SoccerPoint delta = {to.x - from.x, to.y - from.y};
    return delta;
}

int32_t soccer_range(SoccerPoint delta)
{
    int32_t x = soccer_abs(delta.x), y = soccer_abs(delta.y);
    /* For steering and sensors. Collision tests below use the squared Euclidean distance. */
    return x > y ? x + y / 3 : y + x / 3;
}

static SoccerPoint scale(SoccerPoint difference, int32_t speed, int32_t length)
{
    SoccerPoint step = {difference.x * speed / length, difference.y * speed / length};
    return step;
}

static void add(SoccerPoint *point, SoccerPoint step)
{
    point->x += step.x;
    point->y += step.y;
}

static int32_t distance_squared(SoccerPoint difference)
{
    return difference.x * difference.x + difference.y * difference.y;
}

static int32_t contact_range(SoccerPoint difference, int32_t radius)
{
    int32_t squared = distance_squared(difference);
    if (squared >= radius * radius) {
        return radius;
    }
    int32_t low = 0, high = radius;
    while (high - low > 1) {
        int32_t center = (low + high) / 2;
        if (center * center <= squared) {
            low = center;
        } else {
            high = center;
        }
    }
    return low;
}

static void chamfer(SoccerPoint *p, int32_t excess)
{
    int32_t shift = (excess + 1) / 2;
    p->x -= p->x < 0 ? -shift : shift;
    p->y -= p->y < 0 ? -shift : shift;
}

static void contain_robot(SoccerPoint *p)
{
    int32_t wall = SOCCER_X - SOCCER_ROBOT, mouth = SOCCER_MOUTH - SOCCER_ROBOT;
    if (soccer_abs(p->y) <= mouth) {
        wall += SOCCER_DEPTH;
    }
    p->x = soccer_clamp(p->x, -wall, wall);
    p->y = soccer_clamp(p->y, SOCCER_ROBOT - SOCCER_Y, SOCCER_Y - SOCCER_ROBOT);
    int32_t excess = soccer_abs(p->x) + soccer_abs(p->y) -
                     (SOCCER_X + SOCCER_Y - SOCCER_CORNER - 7 * SOCCER_ROBOT / 5);
    if (excess > 0) {
        chamfer(p, excess);
    }
}

static void contain_ball(SoccerMatch *match, SoccerPoint prior)
{
    SoccerPoint *p = &match->ball, *v = &match->velocity;
    int32_t wall = SOCCER_X - SOCCER_BALL, mouth = SOCCER_MOUTH - SOCCER_BALL;
    int32_t bound_y = SOCCER_Y - SOCCER_BALL;
    if (soccer_abs(p->x) > wall) {
        if (soccer_abs(prior.x) <= wall && soccer_abs(p->y) > mouth) {
            p->x = soccer_clamp(p->x, -wall, wall);
            v->x = -v->x / 2;
        } else if (soccer_abs(p->y) > mouth) {
            p->y = soccer_clamp(p->y, -mouth, mouth);
            v->y = -v->y / 2;
        }
    }
    if (soccer_abs(p->y) > bound_y) {
        p->y = soccer_clamp(p->y, -bound_y, bound_y);
        v->y = -v->y / 2;
    }
    int32_t excess = soccer_abs(p->x) + soccer_abs(p->y) -
                     (SOCCER_X + SOCCER_Y - SOCCER_CORNER - 7 * SOCCER_BALL / 5);
    if (excess > 0) {
        bool same_sign = (p->x < 0) == (p->y < 0);
        int32_t x = v->x, y = v->y;
        chamfer(p, excess);
        v->x = same_sign ? -y / 2 : y / 2;
        v->y = same_sign ? -x / 2 : x / 2;
    }
}

static SoccerPoint drive(SoccerRobot *robot, SoccerPoint target)
{
    contain_robot(&target);
    SoccerPoint delta = soccer_delta(robot->position, target);
    int32_t length = soccer_range(delta);
    if (length != 0) {
        robot->heading = scale(delta, DRIVE, length);
    }
    SoccerPoint step = length > DRIVE ? robot->heading : delta;
    add(&robot->position, step);
    return step;
}

static void separate_robots(SoccerMatch *match)
{
    SoccerPoint *a = &match->robot[0].position, *b = &match->robot[1].position;
    SoccerPoint delta = soccer_delta(*a, *b);
    int32_t diameter = 2 * SOCCER_ROBOT;
    int32_t length = contact_range(delta, diameter);
    if (length == 0) {
        delta.x = match->attack[0];
        length = 1;
    }
    if (length < diameter) {
        SoccerPoint bump = scale(delta, (diameter - length + 2) / 2, length);
        b->x += bump.x;
        b->y += bump.y;
        a->x -= bump.x;
        a->y -= bump.y;
    }
    contain_robot(a);
    contain_robot(b);
}

static void touch_ball(SoccerMatch *match, int32_t team, int32_t action, SoccerPoint step)
{
    const SoccerRobot *robot = &match->robot[team];
    SoccerPoint normal = soccer_delta(robot->position, match->ball);
    int32_t length = contact_range(normal, CONTACT);
    if (length == CONTACT) {
        return;
    }
    if (length == 0) {
        normal.x = match->attack[team];
        length = 1;
    }
    add(&match->ball, scale(normal, CONTACT - length + 1, length));
    int32_t approach = (step.x * normal.x + step.y * normal.y) / length;
    if (approach <= 0) {
        return;
    }
    int32_t along = (match->velocity.x * normal.x + match->velocity.y * normal.y) / length;
    int32_t impulse = (action == SOCCER_KICK && approach > DRIVE / 2 ? KICK : approach) - along;
    if (impulse > 0) {
        add(&match->velocity, scale(normal, impulse, length));
    }
}

void soccer_physics(SoccerMatch *match, const SoccerPolicy *home, const SoccerPolicy *away)
{
    int32_t actions[2];
    actions[0] = soccer_action(match, 0, home);
    actions[1] = soccer_action(match, 1, away);
    match->last_action[0] = actions[0];
    match->last_action[1] = actions[1];
    SoccerPoint targets[2], steps[2], prior = match->ball;
    for (int32_t team = 0; team < 2; team++) {
        targets[team] = soccer_target(match, team, actions[team]);
    }
    for (int32_t team = 0; team < 2; team++) {
        steps[team] = drive(&match->robot[team], targets[team]);
    }
    separate_robots(match);
    add(&match->ball, match->velocity);
    int32_t first = (match->tick + match->kickoff) & 1;
    touch_ball(match, first, actions[first], steps[first]);
    touch_ball(match, 1 - first, actions[1 - first], steps[1 - first]);
    contain_ball(match, prior);
    match->velocity.x = match->velocity.x * 61 / 64;
    match->velocity.y = match->velocity.y * 61 / 64;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
