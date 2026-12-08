/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef ROBO_MAZE_MUSIC_H
#define ROBO_MAZE_MUSIC_H

#include <stdbool.h>
#include <stdint.h>

bool rm_audio_active(void);
void rm_audio_service(void);

void rm_audio_open(void);
void rm_audio_close(void);
void rm_audio_title(void);
void rm_audio_floor(uint32_t floor);
void rm_audio_event(int32_t event);
void rm_audio_mute(void);
const char *rm_track_name(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
