/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include "../vcon.h"

#include <string.h>

/* ConRows (spec/abi/kernel-v6.md#reading-changed-rows): the grid rows written since a reader's
 * last counter, in the ring's own order, with the ring's top. The console is the test task's own,
 * 20 x 4 and not shown. */

#define ROWS_W 20
#define ROWS_H 4
#define ROWS_ROW (ROWS_W * VCON_CELL_BYTES)
#define ROWS_BYTES (ROWS_ROW * ROWS_H)

static uint8_t grid[ROWS_BYTES];

/* One read after info's counter, not all rows: whether it returned size and copied exactly mask. */
static bool read_rows(int32_t id, ConRowsInfo *info, uint32_t len, int32_t size, uint32_t mask)
{
    info->all = 0;
    return ConRows(id, grid, len, info) == size && info->rows[0] == mask && info->rows[1] == 0;
}

/* The first read takes every row; a read with nothing written takes none; a cell, a line that
 * scrolls the ring and a clear take only the rows they wrote, at their places in the ring. */
static bool rows_written(VConsole *c, ConRowsInfo *info)
{
    memset(grid, 0xEE, sizeof grid);
    info->since = 0;
    info->all = 1;
    CHECK(ConRows(c->id, grid, ROWS_BYTES, info) == ROWS_BYTES && info->rows[0] == 0xFu);
    CHECK(info->since == ConChanged(c->id) && info->top == 0 && grid[0] == ' ');
    CHECK(read_rows(c->id, info, ROWS_BYTES, ROWS_BYTES, 0));
    ConPutAt(3, 2, 'Q', 0x1E);
    CHECK(read_rows(c->id, info, ROWS_BYTES, ROWS_BYTES, 1u << 2));
    CHECK(grid[2 * ROWS_ROW + 6] == 'Q' && grid[2 * ROWS_ROW + 7] == 0x1E);
    ConGoto(0, ROWS_H - 1);
    cons32_puts("x\n");
    CHECK(c->top == 1 && read_rows(c->id, info, ROWS_BYTES, ROWS_BYTES, (1u << 3) | 1u));
    CHECK(info->top == 1 && grid[3 * ROWS_ROW] == 'x' && grid[0] == ' ');
    ConPutAt(0, 0, 'R', 0x07);
    CHECK(read_rows(c->id, info, ROWS_BYTES, ROWS_BYTES, 1u << 1) && grid[ROWS_ROW] == 'R');
    ConClear();
    return read_rows(c->id, info, ROWS_BYTES, ROWS_BYTES, 0xFu) && grid[ROWS_ROW] == ' ';
}

/* A buffer short of the grid takes only the grid rows that wholly fit: with the ring's top at 1
 * after the clear, console row 3 is grid row 0 and row 1 is grid row 2. -4 for a free id or a
 * pointer outside RAM, writing nothing; a resize makes every row new, at the new size. */
static bool rows_limits(VConsole *c, ConRowsInfo *info)
{
    ConRowsInfo before;

    CHECK(c->top == 1);
    ConPutAt(1, 1, 'S', 0x07);
    ConPutAt(1, 3, 'T', 0x07);
    CHECK(read_rows(c->id, info, 2 * ROWS_ROW + 1, ROWS_BYTES, 1u) && grid[2] == 'T');
    memcpy(&before, info, sizeof before);
    CHECK(ConRows(c->id, grid, ROWS_BYTES, (ConRowsInfo *)0xF0000000u) == KERR_INVALID);
    CHECK(ConRows(c->id, (uint8_t *)0xF0000000u, ROWS_BYTES, info) == KERR_INVALID);
    CHECK(ConRows(VCON_CAPACITY + 1, grid, ROWS_BYTES, info) == KERR_INVALID);
    CHECK(memcmp(&before, info, sizeof before) == 0);
    CHECK(ConResize(c->id, 10, 3) == 0);
    return read_rows(c->id, info, ROWS_BYTES, 10 * 3 * VCON_CELL_BYTES, 0x7u);
}

bool test_vcon_rows(void)
{
    Task *self = sched_current();
    VConsole *saved = self->vcon;
    int32_t id = ConCreate(ROWS_W, ROWS_H);
    ConRowsInfo info;
    bool read;

    CHECK(id > VCON_SYSTEM);
    self->vcon = vcon_get(id);
    read = rows_written(self->vcon, &info) && rows_limits(self->vcon, &info);
    self->vcon = saved;
    CHECK(ConFree(id) == 0);
    return read;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
