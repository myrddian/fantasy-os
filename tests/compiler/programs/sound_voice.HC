/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0xFF
#include <cons32.h>

I32 main()
{
    *CONS32_VOICE_FREQ(0) = 0x100000;
    *CONS32_VOICE_ATTACK_DECAY(0) = 0;
    *CONS32_VOICE_SUSTAIN_RELEASE(0) = 0xf0;
    *CONS32_VOICE_VOLUME(0) = 255;
    *CONS32_VOICE_CONTROL(0) = CONS32_VOICE_SAW | CONS32_VOICE_GATE;
    *CONS32_TIMER_PERIOD(0) = 109000;
    while (*CONS32_TIMER_EXPIRED(0) == 0) {
    }
    return *CONS32_VOICE_ENV(0);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
