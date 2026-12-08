/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ui.h"

typedef struct PrimitiveDescription {
    const char *title;
    const char *lines[11];
} PrimitiveDescription;

static const PrimitiveDescription definitions[] = {
    {"WAIT   ACTION", {
        "TARGET = ROBOT.POSITION",
        "STEP = (0, 0) WHILE POSITION IS LEGAL",
        "POWERED KICK = DISABLED",
        "",
        "THE PHYSICS STILL RESOLVES CONTACTS FROM THE OTHER ROBOT."
    }},
    {"CHASE   ACTION", {
        "TARGET = BALL.POSITION",
        "APPLY DRIVE-TO(TARGET) TO TURN POSITION INTO A STEP.",
        "POWERED KICK = DISABLED",
        "",
        "IF THE STEP MAKES CONTACT AND POINTS INTO THE BALL,",
        "THE ROBOT CAN PUSH IT AT THE STEP'S PROJECTED SPEED.",
        "SEE DRIVE-TO AND BALL CONTACT FOR THE ARITHMETIC."
    }},
    {"LINE-UP   ACTION", {
        "AIM = OPPONENT GOAL CENTER - BALL.POSITION",
        "TARGET = BALL - AIM * 177 MM / RANGE(AIM)  IF RANGE > 0",
        "LIMIT TARGET X AT THE ROBOT'S OWN END.",
        "",
        "IF NOT 55 MM BEHIND AND LESS THAN 170 MM TO THE SIDE,",
        "SEND TARGET Y 230 MM TOWARD THE FAR SIDE OF THE BALL.",
        "APPLY DRIVE-TO. POWERED KICK = DISABLED."
    }},
    {"KICK   ACTION", {
        "TARGET = BALL.POSITION, AS IN CHASE.",
        "APPLY DRIVE-TO(TARGET). POWERED KICK = ENABLED.",
        "",
        "ON CONTACT, IF FORWARD APPROACH EXCEEDS 5 MM/TICK,",
        "BRING THE BALL'S OUTWARD SPEED UP TO 18 MM/TICK.",
        "SEE BALL CONTACT FOR THE EXACT IMPULSE."
    }},
    {"GUARD   ACTION", {
        "TARGET X = ATTACK-DIRECTION * (-1000 MM + 210 MM)",
        "TARGET Y = CLAMP(BALL.Y, -275 MM, +275 MM)",
        "APPLY DRIVE-TO(TARGET). POWERED KICK = DISABLED."
    }},
    {"INTERCEPT   ACTION", {
        "TARGET = BALL.POSITION + 10 * BALL.VELOCITY",
        "APPLY DRIVE-TO(TARGET). POWERED KICK = DISABLED."
    }},
    {"WING-UP   ACTION", {
        "TARGET X = BALL.X - ATTACK-DIRECTION * 110 MM",
        "TARGET Y = BALL.Y - 195 MM",
        "APPLY DRIVE-TO(TARGET). POWERED KICK = DISABLED."
    }},
    {"WING-DOWN   ACTION", {
        "TARGET X = BALL.X - ATTACK-DIRECTION * 110 MM",
        "TARGET Y = BALL.Y + 195 MM",
        "APPLY DRIVE-TO(TARGET). POWERED KICK = DISABLED."
    }},
    {"BALL-NEAR   PREDICATE", {"RANGE(BALL - ROBOT) <= 235 MM"}},
    {"BEHIND-BALL   PREDICATE", {"ATTACK-DIRECTION * (BALL.X - ROBOT.X) > 30 MM"}},
    {"DANGER   PREDICATE", {"ATTACK-DIRECTION * (BALL.X + 12 * BALL.VX) < -270 MM"}},
    {"BALL-AHEAD   PREDICATE", {"ATTACK-DIRECTION * BALL.X > 100 MM"}},
    {"ALIGNED   PREDICATE", {"ABS(BALL.Y - ROBOT.Y) < 105 MM"}},
    {"CROWDED   PREDICATE", {"RANGE(OPPONENT - BALL) < 250 MM"}},
    {"NEAR-SIDEWALL   PREDICATE", {"ABS(BALL.Y) >= 500 MM"}},
    {"BALL-UP   PREDICATE", {"BALL.Y < ROBOT.Y"}},
    {"RACING-HOME   PREDICATE", {"ATTACK-DIRECTION * BALL.VX < -3 MM/TICK"}},
    {"DRIVE-TO   SIMULATOR ROUTINE", {
        "CLAMP TARGET TO THE ROBOT-LEGAL PITCH AND GOAL RECESS.",
        "DELTA = TARGET - ROBOT.POSITION",
        "RANGE = MAX(ABS(DX), ABS(DY)) + MIN(ABS(DX), ABS(DY))/3",
        "IF RANGE > 0: HEADING = DELTA * (10 MM/TICK) / RANGE",
        "STEP = HEADING IF RANGE > 10 MM, OTHERWISE DELTA",
        "ROBOT.POSITION = ROBOT.POSITION + STEP",
        "",
        "POSITIONS AND VELOCITIES USE 16 FIXED UNITS PER MM."
    }},
    {"BALL CONTACT   SIMULATOR ROUTINE", {
        "NORMAL = BALL.POSITION - ROBOT.POSITION",
        "IF DOT(NORMAL, NORMAL) >= (110 MM + 37 MM)^2: EXIT",
        "FIND INTEGER DISTANCE. SEPARATE OVERLAPPING CIRCLES.",
        "APPROACH = DOT(STEP, NORMAL) / DISTANCE",
        "IF APPROACH <= 0: EXIT",
        "ALONG = DOT(BALL.VELOCITY, NORMAL) / DISTANCE",
        "TARGET SPEED = 18 MM/TICK IF KICK AND APPROACH > 5.",
        "OTHERWISE TARGET SPEED = APPROACH.",
        "IF TARGET SPEED > ALONG, ADD THE DIFFERENCE ALONG NORMAL.",
        "DOT(U,V) = U.X*V.X + U.Y*V.Y"
    }},
    {"MATCH TICK   SIMULATOR ROUTINE", {
        "SAMPLE BOTH TREES BEFORE MOVING EITHER ROBOT.",
        "DRIVE BOTH ROBOTS. SEPARATE THEIR OVERLAPPING CIRCLES.",
        "ADVANCE THE BALL, RESOLVE CONTACTS, THEN CONTAIN IT.",
        "APPLY VELOCITY DRAG: V = V * 61 / 64",
        "THE REFEREE CHECKS GOAL CONTACT, STALLS AND MATCH TIME.",
        "",
        "ATTACK-DIRECTION IS +1 OR -1. POSITIVE Y POINTS DOWN.",
        "ALL OPERATIONS USE INTEGER ARITHMETIC."
    }}
};

int32_t soccer_view_primitive_count(void)
{
    return (int32_t)(sizeof(definitions) / sizeof(definitions[0]));
}

bool soccer_view_primitive(int32_t index)
{
    const PrimitiveDescription *item = &definitions[index];
    char label[] = "PAGE 00 / 00";
    soccer_view_digits(label + 5, index + 1);
    soccer_view_digits(label + 10, soccer_view_primitive_count());
    if (!soccer_view_fill(48, 52, 544, 366, PANEL) ||
        !soccer_view_text(64, 67, item->title, MINT) ||
        !soccer_view_text(464, 67, label, MUTED)) {
        return false;
    }
    for (int32_t i = 0; item->lines[i] != 0; i++) {
        if (*item->lines[i] != 0 && !soccer_view_text(64, 110 + 23 * i, item->lines[i], TYPE)) {
            return false;
        }
    }
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
