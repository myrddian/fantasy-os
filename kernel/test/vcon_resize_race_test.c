/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include "../input.h"

/* A console resized while a task on it prints in a loop (spec/abi/kernel-v6.md#console-size-and-
 * cursor, review focus 1 of the GUI G1 plan). The task prints numbered lines, so a grid copied
 * while it scrolled would show a gap or a repeat. Each resize is checked as it returns: the
 * grid's complete lines are consecutive, its cursor and cell address lie on it, and the input
 * beside it is intact. Each resize starts a little later after a tick than the one before, so
 * over all of them the printing task runs inside some, and those copy their rows again. At the
 * end the queue holds one resize event for each resize, in order, and ConCells gives the last
 * size. vcon_resize_pause_test.c drives the copy's retries and the writers' pause
 * deterministically. */

#define RESIZES 24
#define WIDE 101
#define TALL 41
#define NARROW 37
#define SHORT 9
#define DIGITS 5
#define NOT_A_LINE (-1)
#define BLANK_LINE (-2)

#define SPIN_STEP 400 /* loop turns added before each resize, to sweep it across the tick */

static uint8_t cells[WIDE * TALL * VCON_CELL_BYTES];
static volatile int32_t spun;

/* Prints lines of a 5-digit count on its console, which scroll, until it is killed. */
static void printer(void)
{
    char line[DIGITS + 2];
    uint32_t n = 0;

    for (;;) {
        uint32_t v = n++ % 100000u;
        int32_t i;

        for (i = DIGITS - 1; i >= 0; i--) {
            line[i] = (char)('0' + v % 10u);
            v /= 10u;
        }
        line[DIGITS] = '\n';
        line[DIGITS + 1] = '\0';
        cons32_puts(line);
    }
}

/* Console row y's count, BLANK_LINE for a blank row, or NOT_A_LINE for anything else, such as
 * the line being printed. */
static int32_t line_at(const VConsole *c, int32_t y)
{
    const uint8_t *row = vcon_row(c, y);
    int32_t value = 0;
    int32_t blanks = 0;
    int32_t x;

    for (x = 0; x < c->width; x++) {
        uint8_t ch = row[VCON_CELL_BYTES * x];

        if (row[VCON_CELL_BYTES * x + 1] != VCON_DEFAULT_ATTR) {
            return NOT_A_LINE;
        }
        if (x < DIGITS && ch >= '0' && ch <= '9') {
            value = value * 10 + (ch - '0');
        } else if (ch == ' ') {
            blanks++;
        } else {
            return NOT_A_LINE;
        }
    }
    return blanks == c->width ? BLANK_LINE : (blanks == c->width - DIGITS ? value : NOT_A_LINE);
}

/* Console c's complete lines follow each other, one run of them with blank rows above, and the
 * line being printed and blank rows below. */
static bool consecutive(const VConsole *c)
{
    int32_t last = BLANK_LINE;
    bool ended = false;
    int32_t y;

    for (y = 0; y < c->height; y++) {
        int32_t line = line_at(c, y);

        if (line >= 0 && (ended || (last >= 0 && line != (last + 1) % 100000))) {
            return false;
        }
        ended = ended || (last >= 0 && line < 0) || line == NOT_A_LINE;
        last = line >= 0 ? line : last;
    }
    return true;
}

/* Console c is w x h, its lines consecutive, its cursor and its cell address on the grid, and its
 * input, at the next word after the grid, still names task as its foreground and home task. */
static bool intact(VConsole *c, int32_t w, int32_t h, int32_t task)
{
    ConsoleInput *in;
    bool ok;

    kernel_lock();
    in = (ConsoleInput *)(c->cells + vcon_input_offset(c->width, c->height));
    ok = c->width == w && c->height == h && c->cursor_x < w && c->cursor_y < h;
    ok = ok && c->at == vcon_row(c, c->cursor_y) + VCON_CELL_BYTES * c->cursor_x;
    ok = ok && in->foreground == task && in->home == task && !in->pointer;
    ok = ok && consecutive(c);
    kernel_unlock();
    return ok;
}

/* The queue holds the RESIZES events, alternating between the two sizes. */
static bool events_in_order(int32_t id)
{
    bool ok;
    int32_t i;

    kernel_lock();
    ok = input_pending(id) == RESIZES;
    for (i = 0; ok && i < RESIZES; i++) {
        uint32_t size = i % 2 == 0 ? (SHORT << 8) | NARROW : (TALL << 8) | WIDE;

        ok = input_take(id) == (0x08000000u | size);
    }
    kernel_unlock();
    return ok;
}

/* Resizes console id RESIZES times, alternating between the two sizes, and checks each as it
 * returns. */
static bool resize_all(int32_t id, int32_t task)
{
    int32_t i;

    for (i = 0; i < RESIZES; i++) {
        int32_t w = i % 2 == 0 ? NARROW : WIDE;
        int32_t h = i % 2 == 0 ? SHORT : TALL;

        TaskSleep(MS_PER_TICK);
        for (spun = 0; spun < i * SPIN_STEP; spun++) {
        }
        CHECK(ConResize(id, w, h) == 0 && intact(vcon_get(id), w, h, task));
    }
    return events_in_order(id);
}

/* The printing task is killed and the console freed whatever the checks find, so a failure
 * leaves nothing behind for the later tests. */
bool test_vcon_resize_race(void)
{
    KMemInfo info;
    uint32_t used;
    int32_t id;
    int32_t task;
    bool ok;

    MemInfo(&info);
    used = info.pool_pages_used;
    id = ConCreate(0, 0);
    CHECK(id > VCON_SYSTEM && ConChildren(id) == 0);
    task = TaskSpawnFn(&printer, "printer", TASK_SYSTEM, 1);
    CHECK(ConChildren(0) == 0 && task > 0);
    ok = resize_all(id, task);
    ok = TaskKill(task) == 0 && TaskWait(task) == -1 && ok;
    ok = ConCells(id, cells, sizeof cells) == (int32_t)sizeof cells && ok;
    CHECK(ConFree(id) == 0 && ok);
    MemInfo(&info);
    return info.pool_pages_used == used;
}

/* Reads console reshaped's cells in a loop until it is killed, and counts the copies whose
 * result was not 256 bytes or which hold a byte that no grid of the console held. A resize stops
 * a copy and leaves the rest of the buffer as it was (ConCells), so the buffer starts as blank
 * cells, which the console holds too: the first copy may be one that a resize stops. */
static volatile int32_t reshaped;
static volatile int32_t bad_reads;
static uint8_t reshape_cells[VCON_MAX_COLUMNS * VCON_CELL_BYTES];

static void reshape_reader(void)
{
    int32_t i;

    for (;;) {
        int32_t size = ConCells(reshaped, reshape_cells, sizeof reshape_cells);

        for (i = 0; i < (int32_t)sizeof reshape_cells; i += VCON_CELL_BYTES) {
            if ((reshape_cells[i] != ' ' && reshape_cells[i] != 'a') ||
                reshape_cells[i + 1] != VCON_DEFAULT_ATTR) {
                size = -1;
            }
        }
        if (size != (int32_t)sizeof reshape_cells) {
            bad_reads++;
        }
    }
}

/* Fills the caller's console with a. */
static void fill_a(int32_t w, int32_t h)
{
    int32_t x;
    int32_t y;

    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            ConPutAt(x, y, 'a', VCON_DEFAULT_ATTR);
        }
    }
}

/* A row number past the grid wraps into it: vcon_row never leaves the grid. */
static bool rows_in_grid(void)
{
    VConsole c;

    c.width = VCON_MAX_COLUMNS;
    c.height = 1;
    c.top = 0;
    c.cells = reshape_cells;
    return vcon_row(&c, 63) == reshape_cells && vcon_row(&c, -1) == reshape_cells;
}

/* A console reshaped between 2 x 64 and 128 x 1, the same 256 bytes, while another task copies
 * it: every copy is 256 bytes of the console's own cells, never memory past its grid. */
bool test_vcon_resize_reshape(void)
{
    VConsole *saved = sched_current()->vcon;
    int32_t task;
    int32_t i;
    bool ok = true;

    reshaped = ConCreate(2, 64);
    bad_reads = 0;
    for (i = 0; i < (int32_t)sizeof reshape_cells; i += VCON_CELL_BYTES) {
        reshape_cells[i] = ' ';
        reshape_cells[i + 1] = VCON_DEFAULT_ATTR;
    }
    CHECK(reshaped > VCON_SYSTEM && rows_in_grid());
    sched_current()->vcon = vcon_get(reshaped);
    fill_a(2, 64);
    task = TaskSpawnFn(&reshape_reader, "reshape", TASK_SYSTEM, 1);
    for (i = 0; ok && i < RESIZES; i++) {
        TaskSleep(MS_PER_TICK);
        for (spun = 0; spun < i * SPIN_STEP; spun++) {
        }
        ok = ConResize(reshaped, i % 2 == 0 ? 128 : 2, i % 2 == 0 ? 1 : 64) == 0;
        fill_a(i % 2 == 0 ? 128 : 2, i % 2 == 0 ? 1 : 64);
    }
    ok = task > 0 && TaskKill(task) == 0 && TaskWait(task) == -1 && ok;
    sched_current()->vcon = saved;
    CHECK(ConFree(reshaped) == 0 && ok);
    return bad_reads == 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
