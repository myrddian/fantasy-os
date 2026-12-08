/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "practice-robot.h"
#include <cons32_gfx.h>
#include <string.h>

/* A top-down rover. The nose and dark visor make its heading visible during a pivot. */
static const uint16_t rover[] = {0x0180, 0x03c0, 0x0180, 0x0ff0, 0x6ff6, 0x6db6, 0x6db6, 0x2ff4,
                                 0x7ffe, 0x6ff6, 0x6c36, 0x2ff4, 0x6ff6, 0x67e6, 0x0660, 0x0000};

static int sine(int angle)
{
    static const int rise[] = {0, 12, 24, 36, 45, 53, 59, 63, 64};
    unsigned int phase = (unsigned int)angle % RM_ROBOT_REVOLUTION;
    int half = phase % 16;
    int value = rise[half <= 8 ? half : 16 - half];
    return phase < 16 ? value : -value;
}

bool rm_robot_pose(int angle, int offset_y)
{
    static uint8_t bits[6][4][16];
    int c = sine(angle + RM_ROBOT_QUARTER), s = sine(angle);
    int cy = 48 + offset_y;
    memset(bits, 0, sizeof(bits));
    for (int y = -15; y <= 15; y++) {
        for (int x = -15; x <= 15; x++) {
            /* Draw the 16px sprite enlarged around its axle. */
            int u = (768 + c * x + s * y) / 96;
            int v = (768 - s * x + c * y) / 96;
            if (u >= 0 && v >= 0 && u < 16 && v < 16 && (rover[v] & (0x8000u >> u))) {
                int px = 16 + x, py = cy + y;
                bits[py / 16][px / 8][py % 16] |= 0x80u >> (px % 8);
            }
        }
    }
    return gfx_glyph_load(RM_ROBOT_GLYPH, bits[0][0], sizeof(bits)) == CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
