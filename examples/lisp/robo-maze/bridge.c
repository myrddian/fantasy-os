/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "control.h"
#include "view.h"
#include <string.h>

static bool integer(LispValue value, uint32_t max)
{
    return (value & 3u) == 0 && (uint32_t)lisp_number(value) <= max;
}

LispValue rm_map(LispWorld *world, const char *name, LispValue args)
{
    LispValue seed, floor;
    if (!lisp_take(world, &args, &seed) || !lisp_take(world, &args, &floor) || args != LISP_NIL ||
        !integer(seed, LISP_FIX_MAX) || !integer(floor, LISP_FIX_MAX) || floor == 0) {
        return lisp_error(world, "Robo Maze needs a nonnegative seed and positive floor");
    }
    LispValue board = lisp_alloc(world, LISP_BYTES, 1 + (FLOOR_CELLS + 3) / 4);
    LispValue *data = lisp_object(world, board, LISP_BYTES);
    if (data != NULL) {
        data[0] = FLOOR_CELLS;
        factory_generate((uint8_t *)(data + 1), (uint32_t)lisp_number(seed),
                         (uint32_t)lisp_number(floor));
    }
    (void)name;
    return board;
}

static bool decode(LispWorld *world, LispValue run, FactoryView *view)
{
    const LispValue *v = lisp_object(world, run, LISP_VECTOR);
    static const uint32_t max[] = {LISP_FIX_MAX, LISP_FIX_MAX, FLOOR_CELLS - 1, 3, 2,
                                   LISP_FIX_MAX, LISP_FIX_MAX};
    if (v == NULL || v[0] != 8) {
        return false;
    }
    for (uint32_t i = 0; i < 7; i++) {
        if (!integer(v[i + 1], max[i])) {
            return false;
        }
    }
    const LispValue *board = lisp_object(world, v[8], LISP_BYTES);
    if (board == NULL || board[0] != FLOOR_CELLS || v[2] == 0 || v[5] == 0) {
        return false;
    }
    view->board = (const uint8_t *)(board + 1);
    for (int i = 0; i < FLOOR_CELLS; i++) {
        if (view->board[i] > LIFT) {
            return false;
        }
    }
    view->seed = (uint32_t)lisp_number(v[1]);
    view->floor = (uint32_t)lisp_number(v[2]);
    view->cell = (uint32_t)lisp_number(v[3]);
    view->facing = (uint32_t)lisp_number(v[4]);
    view->target = (uint32_t)lisp_number(v[5]);
    view->turns = (uint32_t)lisp_number(v[6]);
    view->reboots = (uint32_t)lisp_number(v[7]);
    return true;
}

bool rm_render_world(LispWorld *world, int32_t event, bool running)
{
    FactoryView view = {0};
    LispValue run = rm_binding(world, "*FACTORY*");
    LispValue command = rm_binding(world, "*RM-COMMAND*");
    LispValue probe = rm_binding(world, "*RM-PROBE*");
    const LispValue *symbol = lisp_object(world, command, LISP_SYMBOL);
    if (world->error != NULL || !decode(world, run, &view) || symbol == NULL ||
        !integer(probe, 250)) {
        return false;
    }
    const LispValue *name = lisp_object(world, symbol[LISP_SYM_NAME], LISP_STRING);
    char label[32];
    uint32_t used;
    if (name == NULL || !lisp_utf8_string(name, label, sizeof(label) - 1u, &used)) {
        return false;
    }
    label[used] = 0;
    view.action = label;
    view.probe = lisp_number(probe);
    view.event = event;
    view.running = running;
    return rm_show(&view);
}

/* These three primitives also resolve symbols in saves from the original demo runtime. */
LispValue rm_frame(LispWorld *world, const char *name, LispValue args)
{
    FactoryView view = {0};
    LispValue run, action, event, running, probe;
    char label[32];
    uint32_t bytes;
    if (!lisp_take(world, &args, &run) || !lisp_take(world, &args, &action) ||
        !lisp_take(world, &args, &event) || !lisp_take(world, &args, &running) ||
        !lisp_take(world, &args, &probe) || args != LISP_NIL || !decode(world, run, &view) ||
        !integer(probe, 250) || (!integer(event, 8) && event != lisp_fixnum(-1))) {
        return lisp_error(world, "Robo Maze received an invalid frame");
    }
    const LispValue *string = lisp_object(world, action, LISP_STRING);
    if (string == NULL || !lisp_utf8_string(string, label, sizeof(label) - 1u, &bytes)) {
        return lisp_error(world, "Robo Maze expected an action name");
    }
    label[bytes] = 0;
    view.action = label;
    view.event = lisp_number(event);
    view.probe = lisp_number(probe);
    view.running = running != LISP_NIL;
    (void)name;
    return rm_show(&view) ? LISP_TRUE : lisp_error(world, "Robo Maze display unavailable");
}

LispValue rm_input(LispWorld *world, const char *name, LispValue args)
{
    LispValue running;
    if (!lisp_take(world, &args, &running) || args != LISP_NIL) {
        return lisp_error(world, "Robo Maze input expects a run flag");
    }
    (void)name;
    return lisp_fixnum(rm_read_control(running != LISP_NIL));
}

LispValue rm_close(LispWorld *world, const char *name, LispValue args)
{
    if (args != LISP_NIL) {
        return lisp_error(world, "Robo Maze close expects no arguments");
    }
    (void)name;
    rm_view_close();
    return LISP_TRUE;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
