/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0xC
// with: ../../../system/libsnd/mod_parse.c
#include "mod_fixture.h"

static U8 Data[1084 + 1024 + 32];
static ModSong Song;

I32 main()
{
    ModFixture(Data, "4CHN", 1);
    ModFixtureWord(Data + 42, 16);
    ModFixtureWord(Data + 46, 10);
    ModFixtureWord(Data + 48, 20);
    if (!ModParse(&Song, Data, sizeof(Data)) || Song.instrument[1].loop_start != 20) {
        return 0;
    }
    return Song.instrument[1].loop_length;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
