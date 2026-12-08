/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x600D
// with: ../../../system/libsnd/mod_parse.c
// with: ../../../system/libsnd/mod_period.c
// with: ../../../system/libsnd/mod_effects.c
// with: ../../../system/libsnd/mod_tick.c
// with: ../../../system/libsnd/mod_channels.c
// with: units/mod_device_fixture.c
#include "mod_replay_fixture.h"

static U8 Data[1084 + 1024 + 32];
static ModSong Song;

I32 main()
{
    static const U32 volume[6] = {127, 135, 143, 151, 159, 167};
    static const U32 pitch[6] = {428, 428, 440, 445, 440, 428};

    ModFixture(Data, "M.K.", 1);
    ModFixtureWord(Data + 42, 16);
    Data[45] = 32;
    ModFixtureWord(Data + 48, 16);
    ModFixtureCell(Data + 1084, 1, 428, 0xA, 0x20);
    ModFixtureCell(Data + 1100, 0, 0, 4, 0x89);
    if (!ModParse(&Song, Data, sizeof(Data))) {
        return 1;
    }
    ModLoadSamples(&Song, Data);
    ModStart(&Song);
    for (U32 tick = 0; tick < 6; tick++) {
        if (ModTick(&Song) != 320000 || *CONS32_CHANNEL_RATE(0) != 12315 ||
            *CONS32_CHANNEL_VOLUME(0) != volume[tick] || *CONS32_CHANNEL_CONTROL(0) != 1) {
            return 10 + tick;
        }
    }
    for (U32 tick = 0; tick < 6; tick++) {
        ModTick(&Song);
        if (*CONS32_CHANNEL_RATE(0) != 5270959u / pitch[tick] ||
            *CONS32_CHANNEL_VOLUME(0) != 167 || *CONS32_CHANNEL_CONTROL(0) != 1) {
            return 20 + tick;
        }
    }
    ModStop(&Song);
    return *CONS32_CHANNEL_CONTROL(0) == 0 ? 0x600D : 2;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
