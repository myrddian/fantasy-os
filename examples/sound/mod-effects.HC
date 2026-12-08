/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_snd.h>
#include <kernel.h>

#include "../../system/sound/mod_input.h"

#define CTRL_C 3
#define SCORE "/MUSIC/TEST.MOD"

static U8 Wave[8192];

static I32 Prepare(SndSamplePlay *play)
{
    U32 omitted;
    I32 status;

    for (U32 index = 0; index < sizeof(Wave); index++) {
        I32 saw = (index % 32) * 7;
        Wave[index] = (U8)(saw - 112);
    }
    status = snd_sample_upload(Wave, sizeof(Wave), SND_SAMPLE_S8, &play->sample);
    if (status == 0) {
        status = snd_sample_rate_hz(14080, &play->rate);
    }
    if (status == 0) {
        status = snd_mod_load_begin(SCORE);
    }

    while (status == 0 || status == CONS32_DEVICE_PENDING) {
        if (KeyAvail() && GetChar() == CTRL_C) {
            snd_mod_load_cancel();
            return CONS32_DEVICE_PENDING;
        }
        status = snd_mod_load_step(&omitted);
        if (status != CONS32_DEVICE_PENDING) {
            break;
        }
    }
    return status;
}

I32 main()
{
    SndSamplePlay play = {0, 0, sizeof(Wave), 0, 0, 0, 80, 255, 0};
    SndEdge deadline;
    I32 status = snd_init();

    if (status != 0) {
        return 1;
    }
    status = Prepare(&play);
    if (status == 0) {
        status = snd_mod_play();
    }
    if (status == 0) {
        "Press a key for a sound effect. Ctrl-C stops.\n";
        do {
            if (KeyAvail()) {
                U32 effect;

                if (GetChar() == CTRL_C) {
                    break;
                }
                snd_effect_sample(&play, 1, 0, &effect);
            }
            status = snd_update();
            if (snd_next_deadline(&deadline) == 0) {
                mod_wait_with_input(&deadline);
            }
        } while (status >= 0);
    }
    snd_shutdown();
    return status < 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
