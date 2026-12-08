/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef ROBO_MAZE_VIEW_H
#define ROBO_MAZE_VIEW_H

#include "factory.h"
#include <stdbool.h>

#define BAY_X 40
#define BAY_Y 144
#define BAY_KEY 61

typedef struct FactoryView {
    uint32_t seed, floor, cell, facing, target, turns, reboots;
    const uint8_t *board;
    const char *action;
    int32_t event, probe;
    bool running;
} FactoryView;

bool rm_scene_open(void);
bool rm_scene_idle(void);
bool rm_scene_board(const uint8_t *board);
bool rm_scene_draw(const FactoryView *view, uint32_t previous);
bool rm_hud_open(void);
bool rm_hud_draw(const FactoryView *view);
bool rm_show(const FactoryView *view);
int32_t rm_read_control(bool running);
void rm_view_close(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
