/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef RAILBALL_SKATER_PAINT_H
#define RAILBALL_SKATER_PAINT_H

#include "skater-poses.h"
#include "tiles.h"

/* The ordinary cel uses the first 24 columns. A fallen skater needs all 32. */
enum { WIDTH = FALL_W * 8, HEIGHT = SKATER_H * 8 };
typedef uint8_t SkaterImage[HEIGHT][WIDTH];

void leg(SkaterImage image, Joint hip, Limb pose, bool front);
void arm(SkaterImage image, Joint shoulder, Limb pose, bool front);
void paint_fall(SkaterImage image, SkaterImage jersey, int frame);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
