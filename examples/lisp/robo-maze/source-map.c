/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "source-map.h"
#include "execution.h"
#include <stdlib.h>
#include <string.h>

static void remember(void *context, LispValue cell, const char *position)
{
    PilotMap *map = context;
    lisp_store(map->world, &map->pairs[map->count], cell);
    map->positions[map->count++] = position;
}

bool rm_map_open(LispWorld *world, PilotMap *map, const char *source)
{
    /* Each recorded list element or reader prefix consumes at least one byte. */
    map->world = world;
    uint32_t capacity = (uint32_t)strlen(source) + 1;
    map->pairs = calloc(capacity, sizeof(*map->pairs));
    map->positions = malloc(capacity * sizeof(*map->positions));
    map->trace = (LispReadTrace){remember, map, NULL};
    return map->pairs && map->positions && lisp_root_push(world, map->pairs, capacity);
}

void rm_map_free(PilotMap *map)
{
    free(map->pairs);
    free(map->positions);
}

const char *rm_map_position(const PilotMap *map, LispValue cell)
{
    for (uint32_t i = 0; i < map->count; i++) {
        if (map->pairs[i] == cell) {
            return map->positions[i];
        }
    }
    return NULL;
}

/* The condition hook runs before the compiler's logical call stack unwinds. */
static PilotMap *active_map;

static const char *lookup(void *context, LispValue site)
{
    return rm_map_position(context, site);
}

static void capture(LispWorld *world, LispValue condition)
{
    (void)condition;
    LispProcess *process = &world->execution->processes[world->execution->active];
    active_map->fault = lisp_compiler_fault_position(world, process, lookup, active_map);
}

void rm_eval_mapped(LispWorld *world, PilotMap *map, LispValue form)
{
    void (*previous)(LispWorld *, LispValue) = world->unhandled_condition;
    PilotMap *outer = active_map;
    active_map = map;
    map->fault = NULL;
    world->unhandled_condition = capture;
    lisp_eval(world, form, LISP_NIL, 0);
    world->unhandled_condition = previous;
    active_map = outer;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
