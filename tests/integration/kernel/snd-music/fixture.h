/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_SND_MUSIC_FIXTURE_H
#define CONS32_SND_MUSIC_FIXTURE_H

#include <cons32.h>
#include <cons32_snd.h>
#include <kernel.h>

#define OK CONS32_DEVICE_OK
#define BUSY CONS32_DEVICE_BUSY
#define PENDING CONS32_DEVICE_PENDING
#define SCORE "/MUSIC/TEST.MOD"
#define LARGE "/MUSIC/REPLACE.MOD"

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            Print("LIBSND MOD check failed: %s:%d\n", __FILE__, __LINE__);                 \
            return false;                                                                          \
        }                                                                                          \
    } while (0)

bool load_score(const char *path);
bool check_load(void);
bool check_transport(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
