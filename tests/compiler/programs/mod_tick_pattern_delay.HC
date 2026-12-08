/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x0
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
    static const U32 volume[6] = {127, 131, 135, 139, 143, 147};
    static const U32 period[6] = {428, 428, 434, 439, 442, 443};
    U8 *pattern = Data + 1084;

    ModFixture(Data, "M.K.", 1);
    ModFixtureWord(Data + 42, 16);
    ModFixtureWord(Data + 48, 16);
    Data[45] = 32;
    ModFixtureCell(pattern, 1, 428, 0xA, 0x10);
    ModFixtureCell(pattern + 4, 1, 428, 4, 0x48);
    ModFixtureCell(pattern + 8, 0, 0, 0xE, 0xE1);
    ModFixtureCell(pattern + 12, 0, 0, 0xF, 3);
    if (!ModParse(&Song, Data, sizeof(Data))) {
        return 1;
    }
    ModLoadSamples(&Song, Data);
    ModStart(&Song);
    // EE1 adds three effect ticks. A10 and 448 continue from their prior volume and phase.
    for (U32 tick = 0; tick < 6; tick++) {
        if (Song.row != 0) {
            return 2;
        }
        ModTick(&Song);
        if (*CONS32_CHANNEL_VOLUME(0) != volume[tick] ||
            *CONS32_CHANNEL_RATE(1) != 5270959u / period[tick]) {
            return 10 + tick;
        }
    }
    return Song.row != 1 || Song.tick != 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
