/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "vcon.h"

/* A pixel console's damage (spec/abi/kernel-v6.md#pixel-consoles): one box per console, the union
 * of the rectangles ConDamage marked since the owner's last ConDamageTake, clipped to the surface.
 * The box holds left, top, right and bottom edges, and is empty while right is 0. */

#define LEFT 0
#define TOP 1
#define RIGHT 2
#define BOTTOM 3

/* Clips the span of len from at to 0 … size, into lo and hi. Returns false when nothing is left.
 * len is not negative, so at + len is formed only where it cannot overflow: for a negative at, or
 * when it lies below size. */
static bool clip_span(int32_t at, int32_t len, int32_t size, int32_t *lo, int32_t *hi)
{
    if (at >= size || len == 0) {
        return false;
    }
    if (at < 0) {
        *lo = 0;
        *hi = at + len < size ? at + len : size;
    } else {
        *lo = at;
        *hi = len < size - at ? at + len : size;
    }
    return *hi > *lo;
}

/* Merges the rectangle at x, y of w x h into console c's damage box and moves its change
 * counter, or does nothing for a rectangle that misses the surface. */
static void merge(VConsole *c, int32_t x, int32_t y, int32_t w, int32_t h)
{
    int32_t *box = c->damage;
    int32_t left;
    int32_t right;
    int32_t top;
    int32_t bottom;

    if (!clip_span(x, w, c->surface_w, &left, &right) ||
        !clip_span(y, h, c->surface_h, &top, &bottom)) {
        return;
    }
    if (box[RIGHT] == 0) {
        box[LEFT] = left;
        box[TOP] = top;
        box[RIGHT] = right;
        box[BOTTOM] = bottom;
    } else {
        box[LEFT] = left < box[LEFT] ? left : box[LEFT];
        box[TOP] = top < box[TOP] ? top : box[TOP];
        box[RIGHT] = right > box[RIGHT] ? right : box[RIGHT];
        box[BOTTOM] = bottom > box[BOTTOM] ? bottom : box[BOTTOM];
    }
    c->changes++;
}

/* Marks the rectangle at x, y of w x h on console id's surface as changed. Returns 0, -4 for a
 * negative w or h or an id that names no pixel console, or -1 for a task that is neither the
 * console's owner nor on it. A rectangle that misses the surface marks nothing. */
int32_t ConDamage(int32_t id, int32_t x, int32_t y, int32_t w, int32_t h)
{
    VConsole *c = NULL;
    int32_t result;

    if (w < 0 || h < 0) {
        return KERR_INVALID;
    }
    kernel_lock();
    result = vcon_drawable(id, false, &c);
    if (result == 0) {
        merge(c, x, y, w, h);
    }
    kernel_unlock();
    return result;
}

/* Stores console id's damage box as x, y, w, h at rect and clears it. Returns 1, or 0 with no
 * damage, storing nothing, -4 for an id that names no pixel console or a rect whose four words
 * are not in RAM, or -1 for a task that is not the console's owner. */
int32_t ConDamageTake(int32_t id, int32_t *rect)
{
    VConsole *c = NULL;
    int32_t box[4] = { 0, 0, 0, 0 };
    int32_t result;

    if (fs_check_buffer(rect, 4u * sizeof *rect) != 0) {
        return KERR_INVALID;
    }
    kernel_lock();
    result = vcon_drawable(id, true, &c);
    if (result == 0 && c->damage[RIGHT] != 0) {
        box[0] = c->damage[LEFT];
        box[1] = c->damage[TOP];
        box[2] = c->damage[RIGHT] - c->damage[LEFT];
        box[3] = c->damage[BOTTOM] - c->damage[TOP];
        c->damage[RIGHT] = 0;
        result = 1;
    }
    kernel_unlock();
    if (result == 1) {
        rect[0] = box[0];
        rect[1] = box[1];
        rect[2] = box[2];
        rect[3] = box[3];
    }
    return result;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
