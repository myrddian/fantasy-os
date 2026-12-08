/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include "../../../system/libsnd/mod.h"

static U0 ModFixture(U8 *data, const char *tag, U32 count)
{
    for (U32 index = 0; index < 4; index++) {
        data[1080 + index] = tag[index];
    }
    data[950] = count;
}

static U0 ModFixtureWord(U8 *out, U32 value)
{
    out[0] = value >> 8;
    out[1] = value;
}

static U0 ModFixtureCell(U8 *cell, U32 instrument, U32 period, U32 effect, U32 param)
{
    cell[0] = (instrument & 16) | (period >> 8);
    cell[1] = period;
    cell[2] = (instrument << 4) | effect;
    cell[3] = param;
}


static Bool ModParse(ModSong *song, U8 *data, U32 size)
{
    if (!mod_parse_header(song, data, size)) {
        return false;
    }
    song->patterns = data + MOD_HEADER_BYTES;
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
