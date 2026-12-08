/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "control.h"
#include "music.h"
#include "view.h"
#include <cons32_gfx.h>
#include <kernel.h>
#include <stddef.h>

static bool opened;
static uint32_t floor_shown, seed_shown, robot_cell;
static int32_t last_event;

void rm_view_close(void)
{
    rm_audio_close();
    if (opened) {
        gfx_close();
        opened = false;
    }
}

bool rm_show(const FactoryView *view)
{
    if (!opened) {
        if (gfx_open(CONS32_GFX_BUFFERED_1024, 0) != CONS32_DEVICE_OK) {
            return false;
        }
        opened = true;
        floor_shown = 0;
        last_event = -1;
        if (!rm_scene_open() || !rm_hud_open() || gfx_present(NULL) != CONS32_DEVICE_OK) {
            rm_view_close();
            return false;
        }
        rm_audio_open();
    }
    if (floor_shown != view->floor || seed_shown != view->seed) {
        if (!rm_scene_board(view->board)) {
            return false;
        }
        robot_cell = view->cell;
        floor_shown = view->floor;
        seed_shown = view->seed;
        rm_audio_floor(view->floor);
    }
    if (view->event >= 0) {
        last_event = view->event;
        rm_audio_event(last_event);
    }
    FactoryView shown = *view;
    shown.event = last_event;
    bool drawn = rm_scene_draw(&shown, robot_cell) && rm_hud_draw(&shown);
    robot_cell = view->cell;
    return drawn;
}

void rm_board_reset(void)
{
    floor_shown = 0;
    last_event = -1;
}

int32_t rm_read_control(bool running)
{
    for (;;) {
        rm_audio_service();
        int key = rm_deferred_control();
        if (key < 0) {
            if (!EventAvail()) {
                if (running) {
                    return 0;
                }
                if (opened && floor_shown && !rm_scene_idle()) {
                    return 'q';
                }
                WaitFrame();
                continue;
            }
            int32_t event = GetEvent();
            if (event < 0) {
                return 'q';
            }
            if ((event >> 24) == 7) {
                key = event & 0x1fffff;
            } else if ((uint32_t)event == 0x01010029u) {
                key = 27;
            } else {
                continue;
            }
        }
        if (key == 3) {
            return 'q';
        }
        if (key >= 'A' && key <= 'Z') {
            key += 'a' - 'A';
        }
        return key;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
