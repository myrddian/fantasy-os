/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef MESH_H
#define MESH_H

#include <stdint.h>

#define DEMO_VERTICES 6u
#define DEMO_FACES 8u

typedef struct DemoPoint {
    int32_t x;
    int32_t y;
} DemoPoint;

/* Each face's three vertices. demo_sine is a signed 8.8 sine of a 256-step turn; demo_project
 * places the vertices on the raster for frame `frame`. */
extern const uint32_t demo_faces[DEMO_FACES][3];
int32_t demo_sine(uint32_t phase);
void demo_project(uint32_t frame, DemoPoint points[DEMO_VERTICES]);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
