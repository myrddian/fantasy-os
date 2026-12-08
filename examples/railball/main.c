/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "railball.h"

#include <cons32.h>
#include <cons32_gfx.h>
#include <kernel.h>

enum {
    KEY_X = 27, KEY_Q = 20, KEY_M = 16, KEY_ENTER = 40, KEY_ESCAPE = 41, KEY_SPACE = 44,
    KEY_RIGHT = 79, KEY_LEFT, KEY_DOWN, KEY_UP, KEY_PAD_ENTER = 88, KEY_COUNT
};
static bool held[KEY_COUNT];

static void read_controls(Controls *controls)
{
    for (int n = 0; n < 32 && EventAvail(); n++) {
        uint32_t event = (uint32_t)GetEvent();
        if (event == 0x07000003u) {
            controls->quit = true;
        }
        uint32_t code = event & 0xffffu;
        if ((event >> 24) != 1 || code >= KEY_COUNT) {
            continue;
        }
        bool down = (event & 0x10000u) != 0;
        bool edge = down && !held[code];
        held[code] = down;
        if (edge) {
            controls->action |= code == KEY_SPACE;
            controls->pass |= code == KEY_X;
            controls->start |= code == KEY_ENTER || code == KEY_PAD_ENTER;
            controls->quit |= code == KEY_ESCAPE || code == KEY_Q;
            controls->mute ^= code == KEY_M;
        }
    }
    controls->dx = held[KEY_RIGHT] - held[KEY_LEFT];
    controls->dy = held[KEY_DOWN] - held[KEY_UP];
}

static bool run_match(void)
{
    bool audio = audio_open();
    bool muted = false;
    Match match;
    match_start(&match, ATTRACT);
    if (audio) {
        audio_update(&match, muted);
    }
    bool ok = arena_draw(&match, !audio) && gfx_reveal() == CONS32_DEVICE_OK;
    while (ok) {
        Controls controls = {0};
        read_controls(&controls);
        if (controls.quit) {
            break;
        }
        if (controls.mute) {
            muted = !muted;
        }
        match_step(&match, &controls);
        if (audio) {
            audio_update(&match, muted);
        }
        ok = arena_draw(&match, muted || !audio);
    }
    if (audio) {
        audio_close();
    }
    return ok;
}

int main(void)
{
    if (gfx_open(CONS32_GFX_BUFFERED_640, CONS32_GFX_HIDDEN) != CONS32_DEVICE_OK) {
        Print("Railball could not open graphics. Run from the full-screen guest shell.\n");
        return 1;
    }
    bool ok = arena_open() && run_match();
    if (gfx_close() != CONS32_DEVICE_OK || !ok) {
        Print("Railball could not publish the arena.\n");
        return 1;
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
