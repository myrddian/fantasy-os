/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "vcon.h"

#include <string.h>

/* Reading a console (spec/abi/kernel-v5.md#the-console-calls): ConCells, ConChanged and ConCursor
 * (spec/abi/kernel-v6.md#console-size-and-cursor), which any task may call on any console. */

/* The size of console c's grid in bytes. */
static uint32_t grid_bytes(const VConsole *c)
{
    return (uint32_t)(c->width * c->height * VCON_CELL_BYTES);
}

/* Copies console id's cells, row by row, each a CP437 byte and an attribute byte, into buf, up to
 * len bytes. Returns the grid's size in bytes, width x height x 2, or -4 for an id that names no
 * console or a buf whose bytes are not in RAM. Interrupts are off for each row on its own, so a
 * write between two rows can tear the copy; ConChanged has then moved. It is -4, too, when the
 * console is freed during the copy. A ConResize during the copy, to any size, stops it, and the
 * result is the new size. A pending repaint is finished first, so the screen of a shown console
 * matches the copy when nothing writes it. */
int32_t ConCells(int32_t id, uint8_t *buf, uint32_t len)
{
    VConsole *c = NULL;
    uint32_t serial = 0;
    uint32_t size = 0;
    uint32_t row_bytes = 0;
    uint32_t resizes = 0;
    uint32_t done;
    int32_t y;

    vcon_settle();
    kernel_lock();
    c = vcon_get(id);
    if (c != NULL) {
        serial = c->serial;
        resizes = c->resizes;
        row_bytes = (uint32_t)(c->width * VCON_CELL_BYTES);
        size = grid_bytes(c);
    }
    kernel_unlock();
    len = len < size ? len : size;
    if (c == NULL || fs_check_buffer(buf, len) != 0) {
        return KERR_INVALID;
    }
    for (done = 0, y = 0; done < len; done += row_bytes, y++) {
        uint32_t n = len - done < row_bytes ? len - done : row_bytes;
        bool live;
        bool resized;

        kernel_lock();
        live = vcon_get(id) == c && c->serial == serial;
        resized = live && c->resizes != resizes;
        if (live && !resized) {
            memcpy(buf + done, vcon_row(c, y), n);
        }
        size = live ? grid_bytes(c) : size;
        kernel_unlock();
        if (!live) {
            return KERR_INVALID;
        }
        if (resized) {
            break;
        }
    }
    return (int32_t)size;
}

/* Console id's change counter, which every write to it bumps, modulo 2^32, or 0 for an id that
 * names no console. */
uint32_t ConChanged(int32_t id)
{
    VConsole *c = NULL;
    uint32_t changes = 0;

    kernel_lock();
    c = vcon_get(id);
    if (c != NULL) {
        changes = c->changes;
    }
    kernel_unlock();
    return changes;
}

/* Stores console id's cursor column at x and row at y. A NULL pointer gets nothing. Returns 0,
 * or -4, writing nothing, for an id that names no console or a pointer whose word is not in RAM. */
int32_t ConCursor(int32_t id, int32_t *x, int32_t *y)
{
    VConsole *c;
    int32_t cursor_x = 0;
    int32_t cursor_y = 0;

    if ((x != NULL && fs_check_buffer(x, sizeof *x) != 0) ||
        (y != NULL && fs_check_buffer(y, sizeof *y) != 0)) {
        return KERR_INVALID;
    }
    kernel_lock();
    c = vcon_get(id);
    if (c != NULL) {
        cursor_x = c->cursor_x;
        cursor_y = c->cursor_y;
    }
    kernel_unlock();
    if (c == NULL) {
        return KERR_INVALID;
    }
    if (x != NULL) {
        *x = cursor_x;
    }
    if (y != NULL) {
        *y = cursor_y;
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
