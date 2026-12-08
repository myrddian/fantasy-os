/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "vcon.h"

#include "con_record.h"

#include <string.h>

/* The consoles (spec/abi/kernel-v5.md#virtual-consoles): their table, and opening and closing
 * one. vcon_grid.c writes their grids. Called with the lock held. */

static VConsole consoles[VCON_CAPACITY];
static uint32_t system_cells[CONS32_TEXT_COLUMNS * CONS32_TEXT_ROWS * VCON_CELL_BYTES / 4];
static uint32_t serials; /* the consoles opened since boot */

/* Makes slot c console id, with its cursor at 0, 0 and the default attribute, its cells as they
 * are, and not yet ready. Counts the first clear, which its opener makes. */
static void setup(VConsole *c, int32_t id, int32_t width, int32_t height, uint8_t *cells)
{
    memset(c, 0, sizeof *c);
    c->id = id;
    c->width = width;
    c->height = height;
    c->attr = VCON_DEFAULT_ATTR;
    c->owner = VCON_NO_OWNER;
    c->cells = cells;
    c->serial = ++serials;
    c->changes = 1;
    vcon_aim(c);
}

/* The system console, 80 x 30 and blank, the only one at boot. */
void vcon_init(void)
{
    VConsole *c = &consoles[VCON_SYSTEM - 1];

    memset(consoles, 0, sizeof consoles);
    con_record_init();
    setup(c, VCON_SYSTEM, CONS32_TEXT_COLUMNS, CONS32_TEXT_ROWS, (uint8_t *)system_cells);
    vcon_clear(c);
    c->changes = 1;
    vcon_stamp_all(c);
    c->ready = true;
    con_record_update(VCON_SYSTEM);
}

/* A new console of width x height on cells, word-aligned storage of width x height cells that the
 * caller keeps until vcon_close, in the lowest free slot: NULL when every slot is used or the size
 * is out of range. Not shown and owned by no task. It is blank and ready, unless defer is true:
 * then the caller blanks it a row at a time and sets ready itself (ConCreate). Its caller gives it
 * its input (input_console_open). */
VConsole *vcon_open(int32_t width, int32_t height, uint8_t *cells, bool defer)
{
    int32_t i;

    if (width < 1 || width > VCON_MAX_COLUMNS || height < 1 || height > VCON_MAX_ROWS) {
        return NULL;
    }
    for (i = VCON_SYSTEM; i < VCON_CAPACITY; i++) {
        VConsole *c = &consoles[i];

        if (c->id == 0) {
            setup(c, i + 1, width, height, cells);
            if (!defer) {
                vcon_clear(c);
                c->changes = 1;
                vcon_stamp_all(c);
                c->ready = true;
                con_record_update(c->id);
            }
            return c;
        }
    }
    return NULL;
}

/* Frees console c, which is never the system console. If c is shown, the system console is shown
 * in its place. Its caller takes its input away (input_console_close) and moves its tasks. */
void vcon_close(VConsole *c)
{
    if (c->id == VCON_SYSTEM) {
        return;
    }
    if (c->shown) {
        vcon_show(&consoles[VCON_SYSTEM - 1]);
    }
    con_record_begin(c->id);
    c->id = 0;
    c->ready = false;
    con_record_end((int32_t)(c - consoles) + 1);
}

/* Console id, ready or still being made, or NULL for an id out of range or free. */
VConsole *vcon_slot(int32_t id)
{
    if (id < 1 || id > VCON_CAPACITY || consoles[id - 1].id == 0) {
        return NULL;
    }
    return &consoles[id - 1];
}

/* Console id, or NULL for an id out of range, free or still being made. */
VConsole *vcon_get(int32_t id)
{
    VConsole *c = vcon_slot(id);

    return c != NULL && c->ready ? c : NULL;
}

/* Task t's console, kept in the task: vcon_task_start sets it, and freeing a console moves its
 * tasks to the system console. No task at all writes the system console. */
VConsole *vcon_of_task(Task *t)
{
    return t != NULL ? t->vcon : &consoles[VCON_SYSTEM - 1];
}


// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
