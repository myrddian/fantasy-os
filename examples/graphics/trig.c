/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "demo.h"

// round(65536 * sin(2 * pi * angle / 256)), including both endpoints.
static const int32_t quarter_sine[65] = {
    0, 1608, 3216, 4821, 6424, 8022, 9616, 11204,
    12785, 14359, 15924, 17479, 19024, 20557, 22078, 23586,
    25080, 26558, 28020, 29466, 30893, 32303, 33692, 35062,
    36410, 37736, 39040, 40320, 41576, 42806, 44011, 45190,
    46341, 47464, 48559, 49624, 50660, 51665, 52639, 53581,
    54491, 55368, 56212, 57022, 57798, 58538, 59244, 59914,
    60547, 61145, 61705, 62228, 62714, 63162, 63572, 63944,
    64277, 64571, 64827, 65043, 65220, 65358, 65457, 65516,
    65536,
};

static int32_t sine(uint32_t angle)
{
    uint32_t index = angle & 63u;
    if ((angle & 64u) != 0) {
        index = 64 - index;
    }
    return (angle & 128u) != 0 ? -quarter_sine[index] : quarter_sine[index];
}

void demo_sprite_matrix(uint32_t frame, int32_t matrix[4])
{
    uint32_t angle = frame * 3u;
    int32_t phase = (int32_t)(frame & 127u);
    if (phase > 64) {
        phase = 128 - phase;
    }

    // The sampler needs the inverse of the display transform. The display scale
    // is (128 + phase) / 256, so both divisions fit in a signed 32-bit word.
    int32_t denominator = 128 + phase;
    int32_t sin_angle = sine(angle) * 256 / denominator;
    int32_t cos_angle = sine(angle + 64) * 256 / denominator;
    matrix[0] = cos_angle;
    matrix[1] = sin_angle;
    matrix[2] = -sin_angle;
    matrix[3] = cos_angle;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
