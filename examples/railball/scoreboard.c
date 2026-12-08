/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "scoreboard.h"

#include <cons32_gfx.h>
#include <string.h>

enum { RASTER_W = 640, RASTER_H = 480 };
enum HudColor { PANEL = SCENE_KEY + 1, RIM, WHITE, GRAY, MINT, EMBER, GOLD, DIM };

static const uint32_t hud_colors[] = {
    0x0a101b, 0x0b1421, 0x334d60, 0xeeeee2, 0x9cb3bf, 0x74f4d0, 0xffa75a, 0xffd376, 0x1c2a3a
};

typedef struct {
    int score[2], time, message;
    bool muted;
} Hud;

static Hud hud[2] = {{{-1, -1}, -1, -1, false}, {{-1, -1}, -1, -1, false}};
static uint32_t draw_page;

static bool print_at(int x, int y, const char *text, uint32_t color)
{
    return gfx_text(x, y, (const uint8_t *)text, strlen(text), color, PANEL) == CONS32_DEVICE_OK;
}

static bool load_hud_colors(void)
{
    for (uint32_t i = 0; i < sizeof(hud_colors) / sizeof(hud_colors[0]); i++) {
        if (gfx_palette_set(SCENE_KEY + i, hud_colors[i]) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    return true;
}

static bool draw_chrome(void)
{
    return gfx_fill(0, 0, RASTER_W, VIEW_Y, PANEL) == CONS32_DEVICE_OK &&
           gfx_fill(0, VIEW_Y, RASTER_W, VIEW_H * 2, SCENE_KEY) == CONS32_DEVICE_OK &&
           gfx_fill(0, VIEW_Y + VIEW_H * 2, RASTER_W, RASTER_H - VIEW_Y - VIEW_H * 2, PANEL) ==
               CONS32_DEVICE_OK &&
           gfx_fill(0, VIEW_Y - 2, RASTER_W, 2, RIM) == CONS32_DEVICE_OK &&
           gfx_fill(0, VIEW_Y + VIEW_H * 2, RASTER_W, 2, RIM) == CONS32_DEVICE_OK &&
           gfx_fill(16, 10, 3, 34, MINT) == CONS32_DEVICE_OK &&
           print_at(28, 12, "R A I L B A L L", WHITE) &&
           print_at(28, 30, "CONS-32 ARENA", GRAY) &&
           print_at(212, 21, "VOLT", MINT) &&
           print_at(428, 21, "CINDER", EMBER);
}

bool scoreboard_open(void)
{
    draw_page = 1;
    return load_hud_colors() && draw_chrome() && gfx_present(0) == CONS32_DEVICE_OK &&
           draw_chrome();
}

static bool draw_digit(int x, int digit, uint32_t color)
{
    static const uint8_t digits[10] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
    static const uint8_t segments[7][4] = {
        {3, 0, 14, 3}, {17, 3, 3, 12}, {17, 18, 3, 12}, {3, 30, 14, 3},
        {0, 18, 3, 12}, {0, 3, 3, 12}, {3, 15, 14, 3}
    };
    for (int i = 0; i < 7; i++) {
        const uint8_t *seg = segments[i];
        uint32_t ink = digits[digit] & (1 << i) ? color : DIM;
        if (gfx_fill(x + seg[0], 10 + seg[1], seg[2], seg[3], ink) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    return true;
}

static int banner(const Match *match)
{
    if (match->faceoff) {
        return 6 + (match->faceoff - 1) / 60;
    }
    if (match->mode == FINAL) {
        return 3 + (match->score[0] > match->score[1]) * 2 + (match->score[0] < match->score[1]);
    }
    if (match->mode == ATTRACT) {
        return 0;
    }
    return match->restart > 0 ? 2 : 1;
}

bool scoreboard_draw(const Match *match, bool muted, bool *flip)
{
    static const char *const messages[] = {
        "DEMO MATCH   ENTER PLAY   M SOUND   ESC EXIT",
        "ARROWS MOVE   SPACE SHOOT / DASH   X PASS   M SOUND   ESC EXIT",
        "GOAL!   NEXT SERVE INCOMING",
        "DRAW   ENTER REMATCH   ESC EXIT",
        "CINDER WINS   ENTER REMATCH   ESC EXIT",
        "VOLT WINS   ENTER REMATCH   ESC EXIT",
        "FACE-OFF IN 1", "FACE-OFF IN 2", "FACE-OFF IN 3"
    };
    const Hud next = {{match->score[0], match->score[1]},
                      (match->ticks_left + 59) / 60, banner(match), muted};
    const Hud *front = &hud[draw_page ^ 1];
    *flip = false;
    if (front->score[0] == next.score[0] && front->score[1] == next.score[1] &&
        front->time == next.time && front->message == next.message && front->muted == next.muted) {
        return true;
    }
    const Hud *back = &hud[draw_page];
    int seconds = next.time;
    int message = next.message;
    char clock[6] = {'0', '0' + seconds / 60, ':', '0' + seconds % 60 / 10, '0' + seconds % 10, 0};
    if ((back->score[0] != next.score[0] && !draw_digit(263, next.score[0], MINT)) ||
        (back->score[1] != next.score[1] && !draw_digit(394, next.score[1], EMBER)) ||
        (back->time != seconds && !print_at(319, 21, clock, seconds <= 3 ? GOLD : WHITE))) {
        return false;
    }
    if (back->message != message || back->muted != muted) {
        if (gfx_fill(16, 449, 608, 22, PANEL) != CONS32_DEVICE_OK ||
            !print_at(16, 452, messages[message], message == 2 || message >= 6 ? GOLD : GRAY) ||
            !print_at(552, 452, muted ? "MUTED" : "AUDIO ON", muted ? GRAY : MINT)) {
            return false;
        }
    }
    hud[draw_page] = next;
    draw_page ^= 1;
    *flip = true;
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
