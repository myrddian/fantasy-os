/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "tiles.h"

#include "skater-paint.h"

#include <stdio.h>
#include <stdlib.h>

enum { BODY_ROWS = 20 };

static const char *const body[SKATE_VIEWS][BODY_ROWS] = {
    {
        "........11111111........",
        ".......1B3334C41........",
        "......1B23344C441.......",
        "......1B234C559941......",
        "......1B23A5C99771......",
        "......1B23A9999661......",
        ".......1B38396661.......",
        "........1B2228881.......",
        ".......111B22211111.....",
        ".....11B34C3333B2211....",
        "....1B34C443333D3311....",
        "....1B3C444A333D3321....",
        "....1B3344AA443333B21...",
        ".....1B32A3433B33B11....",
        ".....1B866233B11B81.....",
        "......1B8D632111B881....",
        ".......1186211..1111....",
        "........1B226821........",
        "........1B222221........",
        "........11111111........",
    },
    {
        "........11111111........",
        ".......1B34CC43B1.......",
        "......1B334CC433B1......",
        "......1B34A55A43B1......",
        "......1B3AC999A3B1......",
        "......1B39899893B1......",
        "......1B22677622B1......",
        ".......1B338833B1.......",
        "......111B2222B111......",
        "....11B4C433334C4B11....",
        "...1B34C443A344C43B1....",
        "...1B3C4433AA3344C3B1...",
        "...1B33443DDDD34433B1...",
        "....1B3234A44A4323B1....",
        "....1B863343343368B1....",
        "....1B883333333388B1....",
        ".....111B326623B111.....",
        "........1B2266B1........",
        "........1B2222B1........",
        "........11111111........",
    },
    {
        "........11111111........",
        ".......1B34CC43B1.......",
        "......1B334CC433B1......",
        "......1B344AA443B1......",
        "......1B343AA343B1......",
        "......1B323AA323B1......",
        "......1B23388332B1......",
        ".......1B222222B1.......",
        "......111B2222B111......",
        "....11B4C433334C4B11....",
        "...1B34C43BB34C443B1....",
        "...1B3C443AC3344C3B1....",
        "...1B33443ACA34433B1....",
        "....1B32334AA43323B1....",
        "....1B86334CC43368B1....",
        "....1B88333AA33388B1....",
        ".....111B326623B111.....",
        "........1B2266B1........",
        "........1B2222B1........",
        "........11111111........",
    },
};

static void dot(uint8_t image[HEIGHT][WIDTH], int x, int y, uint8_t color)
{
    if (x >= 0 && x < WIDTH && y >= 0 && y < HEIGHT) {
        image[y][x] = color;
    }
}

static void stroke(uint8_t image[HEIGHT][WIDTH], Joint a, Joint b, int radius, uint8_t color)
{
    int dx = abs(b.x - a.x);
    int dy = abs(b.y - a.y);
    int x_step = a.x < b.x ? 1 : -1;
    int y_step = a.y < b.y ? 1 : -1;
    int error = dx - dy;
    for (;;) {
        for (int y = -radius; y <= radius; y++) {
            for (int x = -radius; x <= radius; x++) {
                if (abs(x) + abs(y) <= radius + 1) {
                    dot(image, a.x + x, a.y + y, color);
                }
            }
        }
        if (a.x == b.x && a.y == b.y) {
            break;
        }
        int twice = 2 * error;
        if (twice > -dy) {
            error -= dy;
            a.x += x_step;
        }
        if (twice < dx) {
            error += dx;
            a.y += y_step;
        }
    }
}

static void limb(uint8_t image[HEIGHT][WIDTH], Joint root, Limb pose, bool front)
{
    stroke(image, root, pose.bend, 2, 1);
    stroke(image, pose.bend, pose.end, 2, 1);
    stroke(image, root, pose.bend, 1, front ? 3 : 2);
    stroke(image, pose.bend, pose.end, 1, front ? 8 : 6);
    dot(image, pose.bend.x, pose.bend.y - 1, front ? 12 : 3);
}

void leg(SkaterImage image, Joint hip, Limb pose, bool front)
{
    limb(image, hip, pose, front);
    Joint heel = pose.end;
    Joint toe = {heel.x + 2, heel.y};
    stroke(image, heel, toe, 1, 1);
    dot(image, heel.x, heel.y, 8);
    dot(image, toe.x, toe.y, front ? 12 : 6);
    dot(image, heel.x, heel.y + 1, 7);
    dot(image, heel.x + 1, heel.y + 1, 7);
    dot(image, toe.x, toe.y + 1, 6);
}

void arm(SkaterImage image, Joint shoulder, Limb pose, bool front)
{
    limb(image, shoulder, pose, front);
    dot(image, pose.end.x, pose.end.y, front ? 13 : 8);
}

static void torso(uint8_t image[HEIGHT][WIDTH], enum SkateView view, const SkatePose *pose,
                  bool active)
{
    for (int y = pose->crouch; y < BODY_ROWS; y++) {
        int row = (y - pose->crouch) * (BODY_ROWS - 1) / (BODY_ROWS - 1 - pose->crouch);
        int offset = pose->lean * (BODY_ROWS - 1 - row) / (BODY_ROWS - 1);
        for (int x = 0; x < SKATER_W * 8; x++) {
            char color = body[view][row][x];
            if (color == '.' || (active && row >= 13 && (x < 7 || x > 16))) {
                continue;
            }
            uint8_t ink = color >= 'A' ? (uint8_t)(10 + color - 'A') : (uint8_t)(color - '0');
            dot(image, x + offset, y, ink);
        }
    }
}

static void spray(uint8_t image[HEIGHT][WIDTH], enum SkateView view, int strength)
{
    int x = view == SKATE_SIDE ? 6 : 2;
    stroke(image, (Joint){x, 30}, (Joint){x + 2, 30}, 0, 14);
    if (strength > 0) {
        dot(image, x - 2, 28, 14);
        dot(image, x + 1, 26, 14);
    }
    if (strength > 1) {
        dot(image, x - 4, 29, 14);
        dot(image, x - 3, 26, 14);
        dot(image, x + 3, 28, 14);
    }
}

static void paint_skater(SkaterImage image, enum SkateView view, int frame)
{
    SkatePose pose = skater_pose(view, frame);
    int shoulder_x = pose.lean / 2;
    int shoulder_y = 10 + pose.crouch / 2;
    if (frame >= BRAKE_FIRST && frame < RECOIL_FIRST) {
        spray(image, view, frame - BRAKE_FIRST);
    }
    leg(image, (Joint){10, 18}, pose.rear_leg, false);
    leg(image, (Joint){14, 18}, pose.lead_leg, true);
    if (frame != 0) {
        arm(image, (Joint){8 + shoulder_x, shoulder_y}, pose.rear_arm, false);
    }
    torso(image, view, &pose, frame != 0);
    if (frame != 0) {
        arm(image, (Joint){14 + shoulder_x, shoulder_y + 1}, pose.lead_arm, true);
    }
}

static void emit_tiles(SkaterImage image, int width)
{
    for (int ty = 0; ty < SKATER_H; ty++) {
        for (int tx = 0; tx < width; tx++) {
            for (int row = 0; row < 8; row++) {
                const uint8_t *pixels = &image[ty * 8 + row][tx * 8];
                for (int x = 0; x < 8; x += 2) {
                    printf("0x%02x,", (unsigned)(pixels[x] | pixels[x + 1] << 4));
                }
                putchar('\n');
            }
        }
    }
}

int main(void)
{
    puts("static const uint8_t skater_tiles[] = {");
    for (int view = 0; view < SKATE_VIEWS; view++) {
        for (int frame = 0; frame < SKATE_POSES; frame++) {
            SkaterImage image = {{0}};
            paint_skater(image, (enum SkateView)view, frame);
            emit_tiles(image, SKATER_W);
        }
    }
    for (int view = 0; view < SKATE_VIEWS; view++) {
        SkaterImage jersey = {{0}};
        SkatePose upright = skater_pose((enum SkateView)view, 0);
        torso(jersey, (enum SkateView)view, &upright, true);
        for (int frame = 0; frame < FALL_FRAMES; frame++) {
            SkaterImage image = {{0}};
            paint_fall(image, jersey, frame);
            emit_tiles(image, FALL_W);
        }
    }
    puts("};");
    return ferror(stdout) ? 1 : 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
