#ifndef RAILBALL_SKATER_POSES_H
#define RAILBALL_SKATER_POSES_H

#include "railball.h"

typedef struct {
    int x, y;
} Joint;

typedef struct {
    Joint bend, end;
} Limb;

typedef struct {
    int lean, crouch;
    Limb rear_leg, lead_leg;
    Limb rear_arm, lead_arm;
} SkatePose;

SkatePose skater_pose(enum SkateView view, int frame);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
