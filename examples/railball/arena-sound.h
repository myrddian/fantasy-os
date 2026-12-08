/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef RAILBALL_ARENA_SOUND_H
#define RAILBALL_ARENA_SOUND_H

#include <stdbool.h>
#include <stdint.h>

enum ArenaClip { SCORE, EFFORT, OOF, CHEER, ONE, TWO, THREE, PA_GO, PA_GOAL, ARENA_CLIPS };

bool arena_sound_load(void);
void arena_clip(enum ArenaClip clip, uint32_t volume, uint32_t pan, uint32_t rate);
void arena_music_gain(uint32_t volume);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
