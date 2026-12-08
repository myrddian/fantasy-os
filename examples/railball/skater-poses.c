/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "skater-poses.h"

static const SkatePose idle = {
    0, 0, {{8, 23}, {7, 28}}, {{15, 23}, {15, 28}}, {{6, 15}, {6, 19}}, {{17, 14}, {17, 18}}
};

/* Contact, compression and lift, then the same sequence with the other leg leading. */
static const SkatePose side_stride[6] = {
    {4, 2, {{7, 23}, {4, 28}}, {{19, 22}, {17, 28}}, {{18, 14}, {21, 11}}, {{9, 16}, {8, 20}}},
    {4, 4, {{6, 23}, {4, 26}}, {{18, 24}, {14, 29}}, {{17, 17}, {20, 14}}, {{8, 16}, {9, 19}}},
    {5, 3, {{10, 22}, {6, 25}}, {{13, 23}, {10, 29}}, {{13, 18}, {17, 17}}, {{10, 16}, {14, 17}}},
    {5, 2, {{17, 21}, {15, 27}}, {{8, 23}, {5, 29}}, {{8, 16}, {7, 19}}, {{19, 14}, {21, 11}}},
    {4, 4, {{17, 24}, {13, 29}}, {{7, 24}, {4, 27}}, {{8, 16}, {10, 19}}, {{19, 17}, {21, 14}}},
    {4, 3, {{12, 23}, {10, 29}}, {{10, 22}, {6, 25}}, {{10, 18}, {14, 17}}, {{17, 17}, {19, 17}}},
};

static const SkatePose front_stride[6] = {
    {-1, 3, {{6, 23}, {3, 28}}, {{15, 23}, {15, 27}}, {{5, 14}, {8, 12}}, {{19, 16}, {19, 20}}},
    {-1, 4, {{7, 24}, {5, 29}}, {{16, 22}, {17, 26}}, {{5, 16}, {9, 14}}, {{18, 17}, {18, 19}}},
    {0, 2, {{9, 23}, {8, 28}}, {{17, 22}, {18, 26}}, {{5, 17}, {7, 18}}, {{18, 14}, {15, 13}}},
    {1, 3, {{9, 23}, {8, 27}}, {{18, 23}, {20, 28}}, {{4, 16}, {4, 20}}, {{18, 14}, {15, 12}}},
    {1, 4, {{8, 22}, {6, 26}}, {{17, 24}, {18, 29}}, {{5, 17}, {5, 19}}, {{18, 16}, {14, 14}}},
    {0, 2, {{6, 22}, {5, 26}}, {{15, 23}, {15, 28}}, {{5, 14}, {8, 13}}, {{18, 17}, {16, 18}}},
};

/* Shoot high over a braced leg, then follow through across the body. */
static const SkatePose shot[ACTION_FRAMES] = {
    {-2, 3, {{7, 23}, {5, 29}}, {{15, 23}, {16, 28}}, {{6, 13}, {4, 10}}, {{17, 16}, {19, 14}}},
    {-3, 1, {{6, 22}, {4, 29}}, {{15, 23}, {17, 28}}, {{5, 11}, {3, 6}}, {{14, 10}, {10, 4}}},
    {4, 1, {{7, 24}, {4, 29}}, {{17, 23}, {17, 28}}, {{8, 17}, {7, 20}}, {{20, 11}, {22, 8}}},
    {5, 4, {{8, 24}, {6, 26}}, {{18, 24}, {18, 29}}, {{8, 17}, {5, 20}}, {{21, 15}, {22, 17}}},
    {2, 2, {{9, 23}, {7, 28}}, {{16, 23}, {16, 28}}, {{6, 16}, {6, 19}}, {{18, 16}, {19, 19}}},
};

/* Pass low with two hands, using a lateral weight transfer. */
static const SkatePose pass[ACTION_FRAMES] = {
    {-1, 4, {{8, 24}, {5, 29}}, {{15, 24}, {17, 29}}, {{5, 15}, {9, 18}}, {{11, 17}, {9, 20}}},
    {-2, 5, {{7, 24}, {4, 29}}, {{16, 24}, {18, 29}}, {{5, 17}, {8, 20}}, {{10, 17}, {7, 19}}},
    {3, 5, {{8, 24}, {5, 29}}, {{17, 24}, {18, 29}}, {{17, 17}, {21, 18}}, {{20, 19}, {22, 20}}},
    {4, 4, {{8, 23}, {6, 28}}, {{17, 24}, {18, 29}}, {{16, 20}, {19, 21}}, {{20, 19}, {22, 19}}},
    {1, 2, {{9, 23}, {7, 28}}, {{15, 23}, {16, 28}}, {{6, 15}, {9, 18}}, {{17, 17}, {17, 20}}},
};

/* Drop into the launch, extend through the push, then get the feet under the torso. */
static const SkatePose side_dash[ACTION_FRAMES] = {
    {2, 6, {{6, 25}, {4, 29}}, {{16, 24}, {15, 29}}, {{5, 17}, {6, 20}}, {{17, 17}, {20, 14}}},
    {6, 7, {{6, 24}, {3, 28}}, {{17, 24}, {13, 28}}, {{6, 17}, {3, 20}}, {{19, 16}, {22, 14}}},
    {6, 7, {{6, 22}, {2, 26}}, {{14, 23}, {10, 26}}, {{7, 16}, {4, 18}}, {{20, 16}, {22, 14}}},
    {6, 5, {{8, 23}, {3, 27}}, {{18, 23}, {17, 29}}, {{7, 16}, {5, 19}}, {{19, 16}, {21, 13}}},
    {3, 3, {{8, 23}, {6, 29}}, {{16, 23}, {16, 29}}, {{6, 16}, {7, 19}}, {{17, 16}, {18, 19}}},
};

static const SkatePose front_dash[ACTION_FRAMES] = {
    {0, 6, {{7, 25}, {5, 29}}, {{17, 25}, {18, 29}}, {{5, 17}, {7, 19}}, {{18, 17}, {16, 19}}},
    {0, 8, {{6, 24}, {3, 28}}, {{18, 24}, {20, 28}}, {{5, 16}, {8, 14}}, {{18, 16}, {15, 14}}},
    {0, 8, {{6, 23}, {3, 26}}, {{18, 23}, {20, 26}}, {{5, 16}, {8, 13}}, {{18, 16}, {15, 13}}},
    {0, 5, {{8, 24}, {6, 29}}, {{17, 24}, {18, 28}}, {{5, 16}, {8, 13}}, {{18, 17}, {16, 20}}},
    {0, 3, {{8, 23}, {7, 29}}, {{16, 23}, {16, 29}}, {{5, 16}, {7, 19}}, {{18, 16}, {16, 19}}},
};

static const SkatePose side_carve[CARVE_FRAMES] = {
    {4, 3, {{8, 23}, {5, 28}}, {{17, 23}, {15, 29}}, {{7, 16}, {5, 18}}, {{19, 15}, {21, 17}}},
    {6, 4, {{7, 24}, {4, 28}}, {{18, 24}, {17, 29}}, {{6, 16}, {4, 18}}, {{19, 16}, {22, 18}}},
    {7, 5, {{6, 24}, {3, 29}}, {{19, 25}, {18, 29}}, {{5, 17}, {3, 18}}, {{19, 17}, {22, 19}}},
};

static const SkatePose end_carve[CARVE_FRAMES] = {
    {2, 3, {{8, 23}, {6, 28}}, {{17, 24}, {17, 29}}, {{5, 16}, {4, 18}}, {{18, 16}, {21, 17}}},
    {4, 4, {{8, 24}, {5, 28}}, {{18, 24}, {18, 29}}, {{5, 16}, {3, 17}}, {{19, 16}, {21, 18}}},
    {6, 5, {{8, 24}, {4, 28}}, {{19, 25}, {18, 29}}, {{5, 16}, {3, 17}}, {{20, 17}, {22, 19}}},
};

/* Lowest speed first. At full braking the feet lead and the hips sit back. */
static const SkatePose side_brake[BRAKE_FRAMES] = {
    {-1, 2, {{9, 23}, {8, 28}}, {{16, 24}, {16, 29}}, {{6, 16}, {5, 18}}, {{18, 15}, {20, 17}}},
    {-3, 4, {{9, 24}, {10, 29}}, {{18, 25}, {18, 29}}, {{5, 16}, {4, 18}}, {{18, 16}, {21, 17}}},
    {-4, 5, {{9, 24}, {11, 29}}, {{19, 25}, {19, 29}}, {{4, 16}, {3, 18}}, {{18, 16}, {21, 17}}},
};

static const SkatePose end_brake[BRAKE_FRAMES] = {
    {0, 2, {{8, 23}, {6, 28}}, {{16, 23}, {16, 28}}, {{5, 15}, {4, 17}}, {{18, 15}, {20, 17}}},
    {0, 4, {{7, 24}, {4, 28}}, {{17, 24}, {18, 29}}, {{4, 15}, {2, 17}}, {{19, 15}, {21, 17}}},
    {0, 5, {{6, 24}, {3, 29}}, {{18, 24}, {19, 29}}, {{4, 15}, {2, 16}}, {{19, 15}, {22, 16}}},
};

/* Arms fly wide, the trailing skate lifts, then both blades find the ice. */
static const SkatePose recoil[RECOIL_FRAMES] = {
    {-6, 2, {{5, 21}, {2, 20}}, {{18, 23}, {19, 29}}, {{3, 11}, {2, 6}}, {{19, 11}, {22, 7}}},
    {-4, 6, {{6, 23}, {4, 25}}, {{19, 25}, {18, 29}}, {{3, 15}, {2, 12}}, {{20, 15}, {22, 13}}},
    {-1, 4, {{7, 24}, {6, 29}}, {{17, 24}, {18, 28}}, {{5, 16}, {3, 18}}, {{19, 15}, {20, 18}}},
};

static Joint midpoint(Joint a, Joint b)
{
    return (Joint){(a.x + b.x) / 2, (a.y + b.y) / 2};
}

static Limb between(Limb a, Limb b)
{
    return (Limb){midpoint(a.bend, b.bend), midpoint(a.end, b.end)};
}

SkatePose skater_pose(enum SkateView view, int frame)
{
    if (frame == 0) {
        return idle;
    }
    if (frame >= RECOIL_FIRST) {
        return recoil[frame - RECOIL_FIRST];
    }
    if (frame >= BRAKE_FIRST) {
        const SkatePose *poses = view == SKATE_SIDE ? side_brake : end_brake;
        return poses[frame - BRAKE_FIRST];
    }
    if (frame >= CARVE_FIRST) {
        const SkatePose *poses = view == SKATE_SIDE ? side_carve : end_carve;
        return poses[frame - CARVE_FIRST];
    }
    if (frame > STRIDE_FRAMES) {
        int action = frame - (1 + STRIDE_FRAMES);
        if (action < ACTION_FRAMES) {
            return shot[action];
        }
        if (action < 2 * ACTION_FRAMES) {
            return pass[action - ACTION_FRAMES];
        }
        const SkatePose *dash = view == SKATE_SIDE ? side_dash : front_dash;
        return dash[action - 2 * ACTION_FRAMES];
    }
    const SkatePose *stride = view == SKATE_SIDE ? side_stride : front_stride;
    int step = (frame - 1) / 2;
    SkatePose a = stride[step];
    if (frame % 2 != 0) {
        return a;
    }
    SkatePose b = stride[(step + 1) % 6];
    return (SkatePose){
        (a.lean + b.lean) / 2, (a.crouch + b.crouch) / 2,
        between(a.rear_leg, b.rear_leg), between(a.lead_leg, b.lead_leg),
        between(a.rear_arm, b.rear_arm), between(a.lead_arm, b.lead_arm)
    };
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
