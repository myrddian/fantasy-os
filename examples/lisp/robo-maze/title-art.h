/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef ROBO_MAZE_TITLE_ART_H
#define ROBO_MAZE_TITLE_ART_H

#include <stdbool.h>
#include <stdint.h>

bool rm_title_art_open(void);
void rm_title_animate(uint32_t ms);
void rm_title_art_close(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
