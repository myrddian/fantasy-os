/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x25C
// with: ../../../system/libsnd/mod_parse.c
// with: units/mod_device_fixture.c
#define MOD_FIXTURE_SAMPLES_ONLY
#include "mod_replay_fixture.h"

#define SPACE 1000u
#define FIRST_SAMPLE (SND_SAMPLE_BYTES - SPACE)

static U8 Data[1084 + 1024 + 1202];
static ModSong Song;

I32 main()
{
    U32 guard;
    U32 spare;

    ModFixture(Data, "M!K!", 1);
    ModFixtureWord(Data + 42, 300);
    ModFixtureWord(Data + 72, 300);
    ModFixtureWord(Data + 102, 1);
    if (!ModParse(&Song, Data, sizeof(Data)) ||
        snd_sample_begin(FIRST_SAMPLE, SND_SAMPLE_S8, &guard) != 0) {
        return 1;
    }
    Data[1084 + 1024 + 1200] = 0xF1;
    Data[1084 + 1024 + 1201] = 0x82;
    ModLoadSamples(&Song, Data);
    if (Song.instrument[1].sample == 0 || Song.instrument[2].sample != 0 ||
        Song.instrument[3].sample == 0 || snd_sample_begin(397, SND_SAMPLE_S8, &spare) !=
        CONS32_DEVICE_NO_SPACE || snd_sample_begin(396, SND_SAMPLE_S8, &spare) != 0) {
        return 2;
    }
    *CONS32_SOUND_SRAM_ADDR = FIRST_SAMPLE + 600;
    return *CONS32_SOUND_SRAM_DATA == 0x82F1 ? SPACE - 396 : 3;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
