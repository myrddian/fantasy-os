/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_snd.h>
#include <kernel.h>

#include "mod_input.h"

#define DEFAULT_MOD "/MUSIC/TEST.MOD"
#define CTRL_C 3

static Bool ModInterrupted()
{
    while (KeyAvail()) {
        if (GetChar() == CTRL_C) {
            return true;
        }
    }
    return false;
}

static I32 ModLoadFile(const char *path, U32 *omitted)
{
    I32 status = snd_mod_load_begin(path);

    if (status != 0) {
        return status;
    }
    do {
        if (ModInterrupted()) {
            snd_mod_load_cancel();
            return CONS32_DEVICE_PENDING;
        }
        status = snd_mod_load_step(omitted);
    } while (status == CONS32_DEVICE_PENDING);
    return status;
}

static I32 ModPlaySong()
{
    I32 status = snd_mod_play();
    SndEdge deadline;

    while (status == 0 && !ModInterrupted()) {
        status = snd_update();
        if (status == CONS32_DEVICE_PENDING) {
            status = 0;
            continue;
        }
        if (status < 0 || snd_next_deadline(&deadline) != 0) {
            break;
        }
        status = mod_wait_with_input(&deadline);
        if (status == CONS32_DEVICE_PENDING) {
            status = 0;
        }
    }
    snd_mod_stop();
    return status;
}

static I32 ModPlayFile(const char *path)
{
    U32 omitted;
    SndModPosition position;
    I32 status = snd_init();

    if (status != 0) {
        "modplay: sound device busy\n";
        return 1;
    }
    status = ModLoadFile(path, &omitted);
    if (status == SND_MOD_CORRUPT) {
        "modplay: invalid or truncated MOD\n";
    } else if (status < 0) {
        "modplay: cannot read %s (%d)\n", path, status;
    } else if (status == 0) {
        if (omitted != 0) {
            "modplay: sample RAM full; some instruments are silent\n";
        }
        snd_mod_position(&position);
        "Playing %s (%u channels). Ctrl-C stops playback.\n", path, position.channels;
        status = ModPlaySong();
        if (status < 0) {
            "modplay: playback stopped (%d)\n", status;
        }
    }
    snd_shutdown();
    return status < 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
