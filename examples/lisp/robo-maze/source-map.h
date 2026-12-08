/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef ROBO_MAZE_SOURCE_MAP_H
#define ROBO_MAZE_SOURCE_MAP_H

#include "source.h"

typedef struct PilotMap {
    LispWorld *world;
    LispValue *pairs;
    const char **positions;
    uint32_t count;
    LispReadTrace trace;
    const char *fault;
} PilotMap;

bool rm_map_open(LispWorld *world, PilotMap *map, const char *source);
void rm_map_free(PilotMap *map);
const char *rm_map_position(const PilotMap *map, LispValue cell);
void rm_eval_mapped(LispWorld *world, PilotMap *map, LispValue form);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
