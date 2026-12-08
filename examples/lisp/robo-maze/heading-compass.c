/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "heading-compass.h"
#include "board-ui.h"
#include "practice-robot.h"
#include <cons32_gfx.h>
#include <kernel.h>

enum { X = 100, Y = 21, COLS = 10, ROWS = 6, DIAL_GLYPH = 544, STEP_MS = 55 };
enum Ink { PANEL = 33, RULE, TEXT, MUTED, MINT, AMBER, CORAL, DEEP };

static const struct {
    int col, row;
    const char *label, *facing, *value;
} directions[] = {
    {102, 20, "North 0", "Facing north", "=> 0"},
    {111, 24, "East 1", "Facing east", "=> 1"},
    {102, 27, "South 2", "Facing south", "=> 2"},
    {92, 24, "West 3", "Facing west", "=> 3"},
};

static int angle, remaining, heading;
static uint32_t last_step;

void rm_compass_reset(void)
{
    angle = 0;
    remaining = 0;
    heading = 0;
}

void rm_compass_turn(int direction)
{
    if (!remaining) {
        last_step = TimeMs();
    }
    remaining += direction * RM_ROBOT_QUARTER;
}

static bool reading(void)
{
    for (int i = 0; i < 4; i++) {
        if (!rm_glyph_row(directions[i].col, directions[i].row, 7, i == heading ? DEEP : MUTED,
                          i == heading ? MINT : PANEL, false, directions[i].label)) {
            return false;
        }
    }
    return rm_glyph_row(96, 32, 20, TEXT, PANEL, false, directions[heading].facing) &&
           rm_glyph_row(90, 38, 31, AMBER, PANEL, false, directions[heading].value);
}

/* Reflect one octant of the rim and its graduation marks around the fixed axle. */
static uint8_t dial[ROWS][COLS][16];

static void mark(int dx, int dy)
{
    int x = 40 + dx, y = 48 + dy;
    dial[y / 16][x / 8][y % 16] |= 0x80u >> (x % 8);
}

static void octants(int x, int y)
{
    for (int sx = -1; sx <= 1; sx += 2) {
        for (int sy = -1; sy <= 1; sy += 2) {
            mark(sx * x, sy * y);
            mark(sx * y, sy * x);
        }
    }
}

static bool draw_dial(void)
{
    int radius = 37, error = 1 - radius;
    for (int x = 0; x <= radius; x++) {
        octants(x, radius);
        if (error >= 0) {
            radius--;
            error -= 2 * radius;
        }
        error += 2 * x + 3;
    }
    for (int i = 30; i <= 36; i++) {
        octants(0, i);
    }
    for (int i = 23; i <= 26; i++) {
        octants(i, i);
    }
    if (gfx_glyph_load(DIAL_GLYPH, dial[0][0], sizeof(dial)) != CONS32_DEVICE_OK) {
        return false;
    }
    for (int y = 0; y < ROWS; y++) {
        uint32_t cells[COLS];
        for (int x = 0; x < COLS; x++) {
            bool center = y >= 2 && y < 4 && x >= 3 && x < 7;
            int glyph = center ? RM_ROBOT_GLYPH + y * 4 + x - 3 : DIAL_GLYPH + y * COLS + x;
            cells[x] = gfx_glyph_cell(glyph, center ? MINT : MUTED, DEEP, false);
        }
        if (gfx_glyph_cells(X, Y + y, cells, COLS) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    return true;
}

bool rm_compass_draw(void)
{
    last_step = TimeMs();
    return rm_robot_pose(angle, 0) && draw_dial() && reading() &&
           rm_glyph_row(90, 37, 31, MINT, PANEL, false, "(heading)");
}

bool rm_compass_tick(void)
{
    if (!remaining) {
        return true;
    }
    uint32_t now = TimeMs();
    if (now - last_step < STEP_MS) {
        return true;
    }
    last_step = now;
    int step = remaining > 0 ? 1 : -1;
    remaining -= step;
    angle = (angle + step + RM_ROBOT_REVOLUTION) % RM_ROBOT_REVOLUTION;
    if (!rm_robot_pose(angle, 0)) {
        return false;
    }
    if (angle % RM_ROBOT_QUARTER == 0) {
        heading = angle / RM_ROBOT_QUARTER;
        return reading();
    }
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
