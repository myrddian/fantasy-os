/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "vcon.h"

#include "block.h"

/* Reading a console (spec/abi/kernel-v5.md#the-console-calls): ConCells, ConChanged, ConCursor
 * (spec/abi/kernel-v6.md#console-size-and-cursor) and ConRows
 * (spec/abi/kernel-v6.md#reading-changed-rows), which any task may call on any console. Both
 * copies go by the block path, vcon_copy_cells's MOVEW. */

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
            vcon_copy_cells(buf + done, vcon_row(c, y), (int32_t)(n / VCON_CELL_BYTES));
            if ((n & 1u) != 0) {
                buf[done + n - 1u] = vcon_row(c, y)[n - 1u];
            }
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

/* Stamps every grid row with the counter, with one FILLW and the loop for any words it leaves, as
 * the block path does (vcon_block.c). */
void vcon_stamp_all(VConsole *c)
{
    uint32_t height = (uint32_t)c->height;
    uint32_t row = height - kernel_fill_words(c->stamps, c->changes, height);

    for (; row < height; row++) {
        c->stamps[row] = c->changes;
    }
}

/* What ConRows reads: the console, which console made in its slot, its resize count, the rows
 * that fit in the buffer and those to copy, bit g of word g / 32 for grid row g. size is the
 * grid's size in bytes, the new one after a resize. */
typedef struct RowsRead {
    VConsole *c;
    int32_t id;
    uint32_t serial;
    uint32_t resizes;
    int32_t rows;
    uint32_t wanted[2];
    int32_t size;
} RowsRead;

/* Copies grid row row of the console to its place in buf and marks it in info. Copies nothing
 * when the console is gone, returning 1, or was resized since the call began, returning 2 with
 * the new size in r. Returns 0 otherwise. */
static int32_t copy_row(RowsRead *r, uint8_t *buf, int32_t row, ConRowsInfo *info)
{
    VConsole *c = r->c;
    int32_t bytes;
    int32_t result = 0;

    kernel_lock();
    if (vcon_get(r->id) != c || c->serial != r->serial) {
        result = 1;
    } else if (c->resizes != r->resizes) {
        r->size = (int32_t)grid_bytes(c);
        result = 2;
    } else {
        bytes = VCON_CELL_BYTES * c->width;
        vcon_copy_cells(buf + bytes * row, c->cells + bytes * row, c->width);
        info->rows[row >> 5] |= 1u << (row & 31);
    }
    kernel_unlock();
    return result;
}

/* Starts a ConRows read of console id: fills r, with the rows written after info->since, or all
 * rows for info->all, and info's outputs, in one span under the lock, so the rows chosen and the
 * counter agree. Returns false, changing nothing, for an id that names no console. */
static bool rows_start(RowsRead *r, int32_t id, uint32_t len, ConRowsInfo *info)
{
    VConsole *c;
    int32_t row;

    kernel_lock();
    c = vcon_get(id);
    if (c != NULL) {
        r->c = c;
        r->id = id;
        r->serial = c->serial;
        r->resizes = c->resizes;
        r->size = (int32_t)grid_bytes(c);
        r->rows = (int32_t)(len / (uint32_t)(VCON_CELL_BYTES * c->width));
        r->rows = r->rows < c->height ? r->rows : c->height;
        r->wanted[0] = 0;
        r->wanted[1] = 0;
        for (row = 0; row < r->rows; row++) {
            if (info->all != 0 || (int32_t)(c->stamps[row] - info->since) > 0) {
                r->wanted[row >> 5] |= 1u << (row & 31);
            }
        }
        info->since = c->changes;
        info->top = c->top;
        info->rows[0] = 0;
        info->rows[1] = 0;
    }
    kernel_unlock();
    return c != NULL;
}

/* Copies the grid rows of console id written since info->since, or all of them when info->all is
 * not 0, into buf in grid order: grid row g, which holds console row (g - top) modulo the height,
 * at buf + g x width x 2. Rows that do not wholly fit in len bytes are left out. Sets info->since
 * to the change counter before the copy, info->top to the ring's top then and info->rows to the
 * rows copied, bit g of word g / 32. Returns the grid's size in bytes, or -4 as ConCells. A resize
 * during the copy stops it and returns the new size. The rows are chosen in one span under the
 * lock, up to 64 stamp tests, and each is then copied under the lock on its own. A row written
 * after the choice has a stamp after the counter returned, so the next call copies it. */
int32_t ConRows(int32_t id, uint8_t *buf, uint32_t len, ConRowsInfo *info)
{
    RowsRead r;
    int32_t row;
    int32_t stop = 0;

    if (fs_check_buffer(info, sizeof *info) != 0 || fs_check_buffer(buf, len) != 0) {
        return KERR_INVALID;
    }
    vcon_settle();
    if (!rows_start(&r, id, len, info)) {
        return KERR_INVALID;
    }
    for (row = 0; row < r.rows && stop == 0; row++) {
        if ((r.wanted[row >> 5] >> (row & 31)) & 1u) {
            stop = copy_row(&r, buf, row, info);
        }
    }
    return stop == 1 ? KERR_INVALID : r.size;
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
