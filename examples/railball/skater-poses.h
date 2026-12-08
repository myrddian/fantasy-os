/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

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
