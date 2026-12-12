/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "copblit.h"
#include "mesh.h"

#include <cons32_gfx.h>

#define ONE 256
#define CENTER_X 320
#define SHADOW_RADIUS 5

typedef struct Edge {
    int32_t x;
    int32_t dx;
} Edge;

/* The shadow contributes one band per row and each face contributes up to two. */
static Cons32GfxBand bands[2 * SHADOW_RADIUS + 1 + 2 * DEMO_FACES];
static uint32_t band_count;

bool demo_fill(int32_t x, int32_t y, uint32_t width, uint32_t height, uint32_t color)
{
    return gfx_fill(x, y, width, height, color) == CONS32_DEVICE_OK;
}

static Edge edge(DemoPoint first, DemoPoint last)
{
    Edge result;
    result.dx = (last.x - first.x) * ONE / (last.y - first.y);
    result.x = first.x * ONE + result.dx / 2;
    return result;
}

static void add_band(Edge left, Edge right, int32_t y, int32_t end, uint32_t color)
{
    Cons32GfxBand *band = bands + band_count++;
    band->left = left.x;
    band->right = right.x;
    band->left_step = left.dx;
    band->right_step = right.dx;
    band->y = y;
    band->height = (uint32_t)(end - y);
    band->color = color;
}

static void sort_by_y(DemoPoint *a, DemoPoint *b)
{
    if (a->y > b->y) {
        DemoPoint old = *a;
        *a = *b;
        *b = old;
    }
}

static int32_t area(DemoPoint a, DemoPoint b, DemoPoint c)
{
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

static void draw_triangle(DemoPoint a, DemoPoint b, DemoPoint c, uint32_t color)
{
    if (area(a, b, c) <= 0) {
        return;
    }
    sort_by_y(&a, &b);
    sort_by_y(&b, &c);
    sort_by_y(&a, &b);

    Edge long_edge = edge(a, c);
    bool long_left = area(a, b, c) > 0;
    if (a.y != b.y) {
        Edge short_edge = edge(a, b);
        add_band(long_left ? long_edge : short_edge, long_left ? short_edge : long_edge, a.y, b.y, color);
    }
    if (b.y != c.y) {
        Edge short_edge = edge(b, c);
        long_edge.x += long_edge.dx * (b.y - a.y);
        add_band(long_left ? long_edge : short_edge, long_left ? short_edge : long_edge, b.y, c.y, color);
    }
}

static void draw_shadow(void)
{
    for (int32_t y = -SHADOW_RADIUS; y <= SHADOW_RADIUS; y++) {
        int32_t radius = 72 - 2 * y * y;
        Edge left = {(CENTER_X - radius) * ONE, 0};
        Edge right = {(CENTER_X + radius) * ONE, 0};
        add_band(left, right, 429 + y, 430 + y, SHADOW_INDEX);
    }
}

bool demo_draw_object(uint32_t frame)
{
    DemoPoint points[DEMO_VERTICES];
    band_count = 0;
    draw_shadow();
    demo_project(frame, points);
    for (uint32_t i = 0; i < DEMO_FACES; i++) {
        const uint32_t *face = demo_faces[i];
        draw_triangle(points[face[0]], points[face[1]], points[face[2]], FACE_INDEX + i);
    }
    return gfx_buffered_bands(bands, band_count) == CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
