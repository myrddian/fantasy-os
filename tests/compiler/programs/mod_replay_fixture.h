/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "mod_fixture.h"

static U0 ModLoadSamples(ModSong *song, U8 *data)
{
    for (U32 index = 1; index <= MOD_INSTRUMENTS; index++) {
        ModInstrument *instrument = &song->instrument[index];

        if (instrument->length != 0) {
            snd_sample_upload(data + instrument->file_offset, instrument->length,
                              SND_SAMPLE_S8, &instrument->sample);
        }
    }
}

#ifndef MOD_FIXTURE_SAMPLES_ONLY
static U0 ModStart(ModSong *song)
{
    snd_music_reserve(song->channels);
    mod_reset(song, 0);
}

static U0 ModStop(ModSong *song)
{
    snd_music_release();
    song->finished = true;
}

static U32 ModTick(ModSong *song)
{
    U32 duration = mod_tick(song);

    if (duration == 0) {
        ModStop(song);
    }
    return duration;
}
#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
