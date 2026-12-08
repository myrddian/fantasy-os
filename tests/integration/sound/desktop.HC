/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <kernel.h>

// Run both programs from the shipped disk while the desktop drains PCM into SDL.
U0 KernelMain()
{
    I32 player = TaskRun("/DEMO/COPPER", TASK_BACKGROUND);
    I32 synth;

    if (player < 0) {
        return;
    }
    TaskSleep(400);
    if (*CONS32_CHANNEL_CONTROL(0) != CONS32_CHANNEL_PLAY || TaskKill(player) != 0) {
        return;
    }
    synth = TaskRun("/DEMO/SYNTH", TASK_BACKGROUND);
    if (synth < 0) {
        return;
    }
    TaskSleep(400);
    if ((*CONS32_VOICE_CONTROL(5) & CONS32_VOICE_SYNC) == 0 ||
        *CONS32_SOUND_FILTER_CUTOFF == 0 || TaskKill(synth) != 0) {
        return;
    }
    if (FileWrite("/SOUND.OK", (U8 *)"OK\n", 3) == 0) {
        asm { HALT }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
