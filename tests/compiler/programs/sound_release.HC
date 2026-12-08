/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0xF5
#include <cons32.h>

I32 main()
{
    *CONS32_VOICE_SUSTAIN_RELEASE(0) = 0xf2;
    *CONS32_VOICE_CONTROL(0) = CONS32_VOICE_SAW | CONS32_VOICE_GATE;
    while (*CONS32_VOICE_ENV(0) != 255) {
    }

    // Release index 2 takes three frames per step above level 128. A delay of 31 frames
    // with margin for the bus and polling still falls between steps ten and eleven.
    *CONS32_VOICE_CONTROL(0) = CONS32_VOICE_SAW;
    *CONS32_TIMER_PERIOD(0) = 11250;
    while (*CONS32_TIMER_EXPIRED(0) == 0) {
    }
    return *CONS32_VOICE_ENV(0);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
