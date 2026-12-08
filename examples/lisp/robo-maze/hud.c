/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "board-ui.h"
#include "button.h"
#include "editor-tools.h"
#include "music.h"
#include "slots.h"
#include "view.h"
#include <cons32.h>
#include <cons32_gfx.h>
#include <stdarg.h>
#include <string.h>

enum Ink { INK = 32, PANEL, LINE, TYPE, MUTED, MINT, AMBER, CORAL, DEEP };

static char formatted[100];
static int used;

static void append(const char *text, int length)
{
    if (length > (int)sizeof(formatted) - 1 - used) {
        length = (int)sizeof(formatted) - 1 - used;
    }
    memcpy(formatted + used, text, (uint32_t)length);
    used += length;
    formatted[used] = 0;
}

bool rm_glyph_row(int col, int row, int width, int ink, int paper, bool transparent,
                  const char *text)
{
    uint32_t cells[128];
    int length = (int)strlen(text);
    for (int i = 0; i < width; i++) {
        cells[i] = gfx_glyph_cell(i < length ? (uint8_t)text[i] : ' ', ink, paper, transparent);
    }
    return gfx_glyph_cells(col, row, cells, (uint32_t)width) == CONS32_DEVICE_OK;
}

static bool line(int col, int row, int width, int color, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    used = 0;
    cons32_vformat(append, 32, fmt, args);
    va_end(args);
    return rm_glyph_row(col, row, width, color, INK, true, formatted);
}

static bool fill(int x, int y, int w, int h, int ink)
{
    return gfx_fill(x, y, (uint32_t)w, (uint32_t)h, (uint32_t)ink) == CONS32_DEVICE_OK;
}

static bool wordmark(void)
{
    static const uint8_t rows[][7] = {{30, 17, 17, 30, 20, 18, 17}, {14, 17, 17, 17, 17, 17, 14},
                                      {30, 17, 17, 30, 17, 17, 30}, {17, 27, 21, 21, 17, 17, 17},
                                      {14, 17, 17, 31, 17, 17, 17}, {31, 1, 2, 4, 8, 16, 31},
                                      {31, 16, 16, 30, 16, 16, 31}};
    static const int letters[] = {0, 1, 2, 1, -1, 3, 4, 5, 6};
    for (int i = 0; i < 9; i++) {
        if (letters[i] < 0) {
            continue;
        }
        for (int y = 0; y < 7; y++) {
            for (int x = 0; x < 5; x++) {
                if ((rows[letters[i]][y] & (16 >> x)) &&
                    !fill(40 + 24 * i + 4 * x, 39 + 4 * y, 4, 4, i < 4 ? TYPE : MINT)) {
                    return false;
                }
            }
        }
    }
    return true;
}

enum { SCAN_Y = 21 };
static uint8_t scan_tiles[SCAN_SIDE][SCAN_SIDE];

bool rm_board_keys(bool editing)
{
    if (editing) {
        return rm_tools_draw() &&
               line(5, 44, 118, TYPE,
                    "Ctrl-A Select all    Ctrl-V Paste example    Arrows Move cursor or explore "
                    "guide") &&
               line(5, 45, 118, MUTED, "After F2, press N on the board to watch one decision.");
    }
    return line(90, 10, 30, MINT, "ROBOT TELEMETRY") && line(90, 19, 30, MINT, "PROXIMITY SCAN") &&
           line(100, 21, 20, MUTED, "  TOP = AHEAD") && line(100, 23, 20, MUTED, "  @ ROBOT") &&
           line(100, 25, 20, MUTED, "  # WALL") && line(90, 30, 30, MINT, "DRIVE LOG") &&
           line(5, 44, 118, TYPE,
                "E  Edit bot     SPACE  Run / pause     N  Step     S  Save     G  Seed     R  "
                "Restart floor") &&
           line(5, 45, 100, TYPE, "T  Evolve       M  Mute / unmute       H  Manual     Q  Quit");
}

bool rm_hud_open(void)
{
    static const uint32_t colors[] = {0x101823, 0x1b2838, 0x384961, 0xf1f1e1, 0xb0bdd1,
                                      0x7ce9cc, 0xffce78, 0xff92a3, 0x151e2b, 0x273747};
    Cons32GfxGlyphs config = {1, CONS32_GFX_GLYPH_8X16, 0, 0, 0};
    for (uint32_t i = 0; i < sizeof(colors) / sizeof(colors[0]); i++) {
        if (gfx_palette_set(INK + i, colors[i]) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    uint32_t empty[128];
    for (int i = 0; i < 128; i++) {
        empty[i] = gfx_glyph_cell(' ', TYPE, INK, 1);
    }
    for (int y = 0; y < 48; y++) {
        if (gfx_glyph_cells(0, y, empty, 128) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    return fill(0, 0, 1024, 768, INK) && fill(40, 92, 944, 2, LINE) &&
           fill(36, 140, 648, 488, LINE) && fill(BAY_X, BAY_Y, 640, 480, BAY_KEY) &&
           fill(704, 140, 280, 488, PANEL) && fill(720, 289, 248, 1, LINE) &&
           fill(720, 459, 248, 1, LINE) && fill(40, 644, 944, 52, DEEP) && wordmark() &&
           gfx_glyphs(&config) == CONS32_DEVICE_OK && rm_button_font() && rm_board_keys(false) &&
           rm_notice("Tag the relay, then ride the lift. Press E to program your bot.");
}

static bool scanner_row(int top, int row, int selected)
{
    static const char *marks = ".#!+^>v<12";
    static const int tint[] = {DEEP, LINE, CORAL, AMBER, MINT, MINT, MINT, MINT, AMBER, MINT};
    uint32_t cells[2 * SCAN_SIDE];
    for (int col = 0; col < SCAN_SIDE; col++) {
        int tile = scan_tiles[row][col];
        bool center = row == 2 && col == 2;
        int bg = center ? MINT : tint[tile];
        if (row * SCAN_SIDE + col == selected) {
            bg = TYPE;
        }
        int fg = bg == DEEP || bg == LINE ? MUTED : INK;
        cells[2 * col] = gfx_glyph_cell(center ? '@' : marks[tile], fg, bg, 0);
        cells[2 * col + 1] = gfx_glyph_cell(' ', fg, bg, 0);
    }
    return gfx_glyph_cells(SCAN_X, top + row, cells, 2 * SCAN_SIDE) == CONS32_DEVICE_OK;
}

static bool scanner(const FactoryView *v)
{
    static const int dx[] = {0, 1, 0, -1}, dy[] = {-1, 0, 1, 0};
    for (int row = 0; row < SCAN_SIDE; row++) {
        for (int col = 0; col < SCAN_SIDE; col++) {
            int f = 2 - row, r = col - 2;
            int x = (int)(v->cell % FLOOR_W) + f * dx[v->facing] + r * dx[(v->facing + 1) % 4];
            int y = (int)(v->cell / FLOOR_W) + f * dy[v->facing] + r * dy[(v->facing + 1) % 4];
            scan_tiles[row][col] =
                x < 0 || x >= FLOOR_W || y < 0 || y >= FLOOR_H ? WALL : v->board[y * FLOOR_W + x];
        }
        if (!scanner_row(SCAN_Y, row, -1)) {
            return false;
        }
    }
    return true;
}

/* Both displays describe the sampled tile in the robot's own directions. */
static bool scan_reading(int row, int forward, int right, int tile)
{
    static const char *names[] = {"deck", "wall",  "pit",  "gear",  "north",
                                  "east", "south", "west", "relay", "lift"};
    const char *vertical = forward < 0 ? "back" : "ahead";
    const char *horizontal = right < 0 ? "left" : "right";
    int f = forward < 0 ? -forward : forward;
    int r = right < 0 ? -right : right;
    bool ok;
    if (f && r) {
        ok = line(SCAN_X, row, 31, MINT, "(scan %d :%s %d :%s)", f, vertical, r, horizontal);
    } else {
        const char *direction = f ? vertical : r ? horizontal : "centre";
        ok = line(SCAN_X, row, 31, MINT, "(scan %d :%s)", f + r, direction);
    }
    return ok && line(SCAN_X, row + 1, 31, AMBER, "=> :%s", names[tile]);
}

bool rm_scan_example(int top, int square)
{
    for (int row = 0; row < SCAN_SIDE; row++) {
        if (!scanner_row(top, row, square)) {
            return false;
        }
    }
    int row = square / SCAN_SIDE, col = square % SCAN_SIDE;
    return scan_reading(top + SCAN_SIDE + 1, 2 - row, col - 2, scan_tiles[row][col]);
}

bool rm_hud_draw(const FactoryView *v)
{
    static const char *events[] = {
        "STEP",         "ROTATE",       "WALL CONTACT",         "BELT TRANSFER", "GEAR ROTATION",
        "PIT / REBOOT", "RELAY TAGGED", "LIFT / FLOOR CLEARED", "WAIT"};
    static const char *heading[] = {"NORTH", "EAST", "SOUTH", "WEST"};
    int probe = v->probe;
    bool sensed = probe < 250;
    return line(45, 4, 38, MUTED, "SAVE SLOT  %u", (uint32_t)rm_active_slot()) &&
           line(45, 3, 38, MUTED, "SEED  %u", v->seed) &&
           line(90, 3, 30, AMBER, "FLOOR  %u", v->floor) &&
           line(5, 7, 70, TYPE, "%s", factory_name(v->floor)) &&
           line(90, 7, 30, MINT, "%s", v->running ? "AUTONOMOUS" : "PAUSED") &&
           line(90, 12, 30, TYPE, "POS      %u, %u", v->cell % FLOOR_W, v->cell / FLOOR_W) &&
           line(90, 14, 30, TYPE, "FACING   %s", heading[v->facing]) &&
           line(90, 16, 30, AMBER, "TARGET   %s", v->target == 1 ? "01 / RELAY" : "02 / LIFT") &&
           scanner(v) &&
           (sensed ? scan_reading(26, probe / 50 - 2, (probe / 10) % 5 - 2, probe % 10)
                   : line(90, 26, 31, MINT, "") && line(90, 27, 31, MUTED, "NO SENSOR READ")) &&
           line(90, 32, 32, TYPE, "BOT  >  %s", v->action) &&
           line(90, 34, 32, AMBER, "%s", v->event < 0 ? "READY" : events[v->event]) &&
           line(90, 37, 32, MUTED, "TICKS %u    REBOOTS %u", v->turns, v->reboots) &&
           line(7, 41, 72, MINT, "#  WALL     !  PIT     +  GEAR     ^ > v <  CONVEYORS") &&
           line(89, 41, 33, TYPE, "%s", rm_track_name());
}

bool rm_notice(const char *text)
{
    return rm_glyph_row(5, 47, 118, AMBER, INK, true, text);
}

void rm_panel_hide(void)
{
    for (int row = 9; row <= 38; row++) {
        rm_glyph_row(5, row, 80, TYPE, INK, true, "");
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
