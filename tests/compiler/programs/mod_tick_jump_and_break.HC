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

static U8 Data[1084 + 3 * 1024];
static ModSong Song;

I32 main()
{
    U8 *start = Data + 1084;
    U8 *target = start + 2048 + 23 * 16;

    ModFixture(Data, "M.K.", 3);
    Data[953] = 1;
    Data[954] = 2;
    ModFixtureCell(start, 0, 0, 0xD, 0x23);
    ModFixtureCell(start + 4, 0, 0, 0xB, 2);
    ModFixtureCell(start + 8, 0, 0, 0xF, 1);
    ModFixtureCell(target, 0, 0, 0xB, 1);
    ModFixtureCell(target + 4, 0, 0, 0xD, 0x71);
    ModFixtureCell(target + 8, 0, 0, 0xF, 100);
    if (!ModParse(&Song, Data, sizeof(Data))) {
        return 1;
    }
    ModStart(&Song);
    if (ModTick(&Song) != 320000 || Song.order != 2 || Song.row != 23) {
        return 2;
    }
    if (ModTick(&Song) != 400000 || Song.order != 1 || Song.row != 0) {
        return 3;
    }
    return 0x600D;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
