/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "skater-paint.h"

typedef struct {
    Joint hip;
    int cosine, sine;
    Limb rear_leg, lead_leg, rear_arm, lead_arm;
} FallPose;

/* The hip drops as the torso rolls. The leading glove stays on the ice for
   the first two get-up poses, until the near skate takes the weight. */
static const FallPose poses[FALL_FRAMES] = {
    {{17, 20},
     15,
     6,
     {{12, 23}, {9, 24}},
     {{23, 24}, {23, 29}},
     {{6, 11}, {3, 8}},
     {{21, 10}, {24, 7}}},
    {{19, 23},
     10,
     13,
     {{20, 18}, {24, 14}},
     {{25, 24}, {27, 28}},
     {{6, 18}, {3, 14}},
     {{16, 13}, {20, 9}}},
    {{20, 25},
     3,
     16,
     {{24, 20}, {27, 18}},
     {{26, 24}, {29, 23}},
     {{9, 28}, {5, 29}},
     {{10, 18}, {13, 15}}},
    {{20, 25},
     1,
     16,
     {{24, 24}, {28, 21}},
     {{26, 27}, {29, 27}},
     {{8, 28}, {4, 28}},
     {{10, 23}, {6, 21}}},
    {{19, 25},
     6,
     15,
     {{23, 27}, {28, 25}},
     {{23, 23}, {26, 28}},
     {{7, 28}, {5, 29}},
     {{14, 25}, {11, 29}}},
    {{18, 24},
     12,
     10,
     {{20, 28}, {26, 28}},
     {{23, 24}, {22, 29}},
     {{7, 24}, {5, 28}},
     {{15, 24}, {12, 29}}},
    {{17, 22},
     15,
     6,
     {{14, 27}, {18, 29}},
     {{22, 23}, {23, 29}},
     {{7, 21}, {6, 25}},
     {{19, 19}, {22, 23}}},
    {{16, 20},
     16,
     2,
     {{12, 25}, {11, 29}},
     {{20, 24}, {21, 29}},
     {{8, 18}, {7, 21}},
     {{21, 16}, {23, 19}}},
};

static int nearest_pixel(int fixed)
{
    return fixed < 0 ? -((-fixed + 8) / 16) : (fixed + 8) / 16;
}

static Joint body_joint(const FallPose *pose, int x, int y)
{
    x -= 12;
    y -= 18;
    return (Joint){pose->hip.x + nearest_pixel(x * pose->cosine + y * pose->sine),
                   pose->hip.y + nearest_pixel(y * pose->cosine - x * pose->sine)};
}

static void fallen_torso(SkaterImage image, SkaterImage jersey, const FallPose *pose)
{
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            int dx = x - pose->hip.x;
            int dy = y - pose->hip.y;
            int sx = 12 + nearest_pixel(dx * pose->cosine - dy * pose->sine);
            int sy = 18 + nearest_pixel(dx * pose->sine + dy * pose->cosine);
            if (sx >= 0 && sx < WIDTH && sy >= 0 && sy < HEIGHT && jersey[sy][sx]) {
                image[y][x] = jersey[sy][sx];
            }
        }
    }
}

void paint_fall(SkaterImage image, SkaterImage jersey, int frame)
{
    const FallPose *pose = &poses[frame];
    leg(image, body_joint(pose, 10, 18), pose->rear_leg, false);
    leg(image, body_joint(pose, 14, 18), pose->lead_leg, true);
    arm(image, body_joint(pose, 8, 10), pose->rear_arm, false);
    fallen_torso(image, jersey, pose);
    arm(image, body_joint(pose, 14, 11), pose->lead_arm, true);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
