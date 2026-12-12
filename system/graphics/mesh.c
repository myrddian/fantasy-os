/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "mesh.h"

/* The demo's octahedron: its vertices, faces and projection, shared by the V1 demo's filled faces
 * (vector.c) and the V2 demo's edges (v2/copblit_v2.c). */

#define ONE 256
#define CENTER_X 320
#define CENTER_Y 306

typedef struct Vertex {
    int32_t x;
    int32_t y;
    int32_t z;
} Vertex;

static const Vertex mesh[DEMO_VERTICES] = {
    {116, 0, 0}, {-116, 0, 0}, {0, 100, 0}, {0, -100, 0}, {0, 0, 116}, {0, 0, -116},
};

const uint32_t demo_faces[DEMO_FACES][3] = {
    {4, 0, 2}, {4, 2, 1}, {4, 1, 3}, {4, 3, 0}, {5, 2, 0}, {5, 1, 2}, {5, 3, 1}, {5, 0, 3},
};

/* A parabolic half-wave approximates signed 8.8 sine over a 256-step turn. */
int32_t demo_sine(uint32_t phase)
{
    int32_t point = (int32_t)(phase & 127u);
    int32_t amplitude = (point * (128 - point)) >> 4;
    return (phase & 128u) != 0 ? -amplitude : amplitude;
}

void demo_project(uint32_t frame, DemoPoint points[DEMO_VERTICES])
{
    uint32_t yaw = frame * 3 + 26;
    uint32_t pitch = frame * 2 + 18;
    int32_t yaw_sine = demo_sine(yaw);
    int32_t yaw_cosine = demo_sine(yaw + 64);
    int32_t pitch_sine = demo_sine(pitch);
    int32_t pitch_cosine = demo_sine(pitch + 64);

    for (uint32_t i = 0; i < DEMO_VERTICES; i++) {
        const Vertex *p = &mesh[i];
        int32_t depth = (p->z * yaw_cosine - p->x * yaw_sine) / ONE;
        points[i].x = CENTER_X + (p->x * yaw_cosine + p->z * yaw_sine) / ONE;
        points[i].y = CENTER_Y + (p->y * pitch_cosine - depth * pitch_sine) / ONE;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
