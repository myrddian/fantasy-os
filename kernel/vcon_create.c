/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "vcon.h"

#include "con_record.h"
#include "input.h"

/* Making a console (spec/abi/kernel-v5.md#the-console-calls): ConCreate's text console, and the
 * pixel console of ConCreatePixels (vcon_pixels.c), which also has a surface. A console being
 * made holds its slot and pages and belongs to its maker from the first lock span on, so a maker
 * that ends during the call frees it with the console's other runs, and no call finds it until
 * it is ready. */

/* Blanks the grid of console c, made by vcon_create and not yet ready, a row under the lock at a
 * time, then zeroes its surface, if it has one, a step under the lock at a time, and makes it
 * ready. Returns false, blanking no more, if c was freed in between, as its maker ending would
 * free it. */
static bool blank_new(VConsole *c)
{
    uint32_t serial = c->serial;
    int32_t id = c->id;
    int32_t steps = c->height + vcon_surface_steps(c);
    bool live = true;
    int32_t step;

    for (step = 0; live && step <= steps; step++) {
        kernel_lock();
        live = vcon_slot(id) == c && c->serial == serial;
        if (live && step < c->height) {
            vcon_blank_row(c, step);
        } else if (live && step < steps) {
            vcon_surface_zero(c, step - c->height);
        } else if (live) {
            vcon_stamp_all(c);
            c->ready = true;
            con_record_update(id);
        }
        kernel_unlock();
    }
    return live;
}

/* Gives console c, made by vcon_create and not yet ready, a surface of w x h, in a lock span of its
 * own so that the grid's and the surface's pool scans are two spans with interrupts off. Returns
 * false, with c freed, when the pool has no run for it, and false too if c was freed in between,
 * as its maker ending would free it. */
static bool give_surface(VConsole *c, uint32_t serial, int32_t w, int32_t h)
{
    bool live;

    kernel_lock();
    live = vcon_slot(c->id) == c && c->serial == serial;
    if (live && !vcon_surface_take(c, w, h)) {
        vcon_free(c);
        live = false;
    }
    kernel_unlock();
    return live;
}

/* A new blank console of w x h cells, a size in range, owned by the caller, with a zeroed surface
 * of surface_w x surface_h when surface_w is not 0. Returns its id, or -3 when all 64 consoles
 * exist or the pool has no run for its grid and input or its surface. The console holds its slot
 * and pages, and is freed with its maker, while it gets its surface, its grid is blanked and its
 * surface zeroed a step at a time; no call finds it until it is ready. */
int32_t vcon_create(int32_t w, int32_t h, int32_t surface_w, int32_t surface_h)
{
    uint32_t pages = vcon_pages(w, h);
    uint32_t base;
    uint32_t serial;
    VConsole *c = NULL;
    int32_t id;

    kernel_lock();
    base = PagesAlloc(pages);
    c = base != 0 ? vcon_open(w, h, (uint8_t *)base, true) : NULL;
    if (c == NULL) {
        if (base != 0) {
            PagesFree(base, pages);
        }
        kernel_unlock();
        return KERR_NO_SPACE;
    }
    c->owner = (int32_t)sched_current()->entry->id;
    id = c->id;
    serial = c->serial;
    input_console_open(id, (ConsoleInput *)(base + vcon_input_offset(w, h)));
    kernel_unlock();
    if (surface_w != 0 && !give_surface(c, serial, surface_w, surface_h)) {
        return KERR_NO_SPACE;
    }
    return blank_new(c) ? id : KERR_NO_SPACE;
}

/* A new blank console of w x h cells, owned by the caller, with 0 for either taking the default,
 * 80 or 30. Returns its id, -4 for a size out of range, or -3 as vcon_create. */
int32_t ConCreate(int32_t w, int32_t h)
{
    w = w == 0 ? CONS32_TEXT_COLUMNS : w;
    h = h == 0 ? CONS32_TEXT_ROWS : h;
    if (w < 1 || w > VCON_MAX_COLUMNS || h < 1 || h > VCON_MAX_ROWS) {
        return KERR_INVALID;
    }
    return vcon_create(w, h, 0, 0);
}


// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
