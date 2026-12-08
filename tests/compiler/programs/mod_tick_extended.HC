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

static U8 Data[1084 + 1024 + 64];
static ModSong Song;

static U0 Score()
{
    U8 *pattern = Data + 1084;

    ModFixture(Data, "M.K.", 1);
    ModFixtureWord(Data + 42, 32);
    ModFixtureWord(Data + 48, 32);
    Data[45] = 48;
    ModFixtureCell(pattern, 1, 428, 0xE, 0xD1);
    ModFixtureCell(pattern + 4, 0, 0, 0xF, 3);
    ModFixtureCell(pattern + 8, 0, 0, 0xE, 0xE1);
    ModFixtureCell(pattern + 16, 0, 0, 0xE, 0xC1);
    ModFixtureCell(pattern + 20, 0, 0, 0xE, 0x60);
    ModFixtureCell(pattern + 32, 0, 0, 0xE, 0x11);
    ModFixtureCell(pattern + 36, 0, 0, 0xE, 0x62);
    ModFixtureCell(pattern + 48, 0, 0, 0xF, 0);
}

static Bool DelayedNoteAndCut()
{
    ModTick(&Song);
    if (*CONS32_CHANNEL_CONTROL(0) != 0) {
        return false;
    }
    ModTick(&Song);
    if (*CONS32_CHANNEL_CONTROL(0) != 1 ||
        *CONS32_CHANNEL_RATE(0) != 12315 || *CONS32_CHANNEL_VOLUME(0) != 191) {
        return false;
    }
    for (U32 i = 0; i < 4; i++) {
        ModTick(&Song);
    }
    if (Song.row != 1 || Song.tick != 0 || *CONS32_CHANNEL_VOLUME(0) != 191) {
        return false;
    }
    ModTick(&Song);
    if (*CONS32_CHANNEL_VOLUME(0) != 191) {
        return false;
    }
    ModTick(&Song);
    return *CONS32_CHANNEL_CONTROL(0) == 1 && *CONS32_CHANNEL_VOLUME(0) == 0;
}

I32 main()
{
    Score();
    if (!ModParse(&Song, Data, sizeof(Data))) {
        return 1;
    }
    ModLoadSamples(&Song, Data);
    ModStart(&Song);
    if (!DelayedNoteAndCut()) {
        return 2;
    }
    // Rows 1 and 2 repeat twice. E11 runs once each time row 2 is visited.
    for (U32 i = 0; i < 16; i++) {
        ModTick(&Song);
    }
    if (Song.row != 3 || Song.track[0].period != 425 || ModTick(&Song) != 0 ||
        *CONS32_CHANNEL_CONTROL(0) != 0) {
        return 3;
    }
    return 0x600D;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
