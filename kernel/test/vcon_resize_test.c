/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include "../input.h"

#include <string.h>

/* ConResize, ConCursor and the resize event (spec/abi/kernel-v6.md#console-size-and-cursor):
 * shrinking and growing keep the bottom rows, left-aligned, a wrapped ring resizes as its rows
 * read, refusals keep the old grid, and the event reaches GetEvent but not GetChar. Each test
 * gives back the pool pages and the console it takes. vcon_cursor_test.c tests ConCursor alone. */

#define RESIZE_EVENT_40_10 0x08000A28u
#define CHARACTER_A 0x07000061u
#define BIG_BYTES (VCON_MAX_COLUMNS * VCON_MAX_ROWS * VCON_CELL_BYTES)

static uint8_t cells[BIG_BYTES];
static volatile int32_t foreign_result;
static volatile int32_t made;

static uint32_t pool_used(void)
{
    KMemInfo info;

    MemInfo(&info);
    return info.pool_pages_used;
}

/* Makes an 80 x 30 console whose row y reads "R<y>", with the cursor at 70, 29, gives the caller
 * its input and makes it the caller's console. Returns its id. */
static int32_t make_rows(void)
{
    int32_t id = ConCreate(0, 0);
    int32_t y;

    if (id <= VCON_SYSTEM) {
        return id;
    }
    sched_current()->vcon = vcon_get(id);
    for (y = 0; y < CONS32_TEXT_ROWS; y++) {
        ConGoto(0, y);
        Print("R%d", y);
    }
    ConGoto(70, 29);
    kernel_lock();
    input_set_foreground(id, TaskId());
    kernel_unlock();
    return id;
}

/* Gives the caller back the system console and frees console id. */
static bool drop(int32_t id)
{
    sched_current()->vcon = vcon_get(VCON_SYSTEM);
    return ConShow(VCON_SYSTEM) == 0 && ConFree(id) == 0;
}

/* Row y of the last ConCells copy, of a console w cells wide, starts with text and is blank
 * after it. */
static bool row_holds(int32_t w, int32_t y, const char *text)
{
    const uint8_t *row = cells + VCON_CELL_BYTES * w * y;
    int32_t n = (int32_t)strlen(text);
    int32_t x;

    for (x = 0; x < w; x++) {
        uint8_t want = x < n ? (uint8_t)text[x] : (uint8_t)' ';

        if (row[VCON_CELL_BYTES * x] != want || row[VCON_CELL_BYTES * x + 1] != VCON_DEFAULT_ATTR) {
            return false;
        }
    }
    return true;
}

/* Row y holds "R<number>", number below 100, as make_rows and Print write it. */
static bool row_number(int32_t w, int32_t y, int32_t number)
{
    char text[4];
    int32_t n = 0;

    text[n++] = 'R';
    if (number >= 10) {
        text[n++] = (char)('0' + number / 10);
    }
    text[n++] = (char)('0' + number % 10);
    text[n] = '\0';
    return row_holds(w, y, text);
}

static bool cursor_at(int32_t id, int32_t want_x, int32_t want_y)
{
    int32_t x = -1;
    int32_t y = -1;

    return ConCursor(id, &x, &y) == 0 && x == want_x && y == want_y;
}

static uint32_t pending(int32_t id)
{
    uint32_t n;

    kernel_lock();
    n = input_pending(id);
    kernel_unlock();
    return n;
}

static uint32_t take(int32_t id)
{
    uint32_t event;

    kernel_lock();
    event = input_take(id);
    kernel_unlock();
    return event;
}

/* The shown console's screen: each cell on the grid shows its grid cell, and every other cell is
 * blank. */
static bool screen_shows(int32_t id, int32_t w, int32_t h)
{
    const uint8_t *screen = (const uint8_t *)CONS32_TEXT_RAM;
    int32_t x;
    int32_t y;

    vcon_settle();
    CHECK(ConCells(id, cells, BIG_BYTES) == w * h * VCON_CELL_BYTES);
    for (y = 0; y < CONS32_TEXT_ROWS; y++) {
        for (x = 0; x < CONS32_TEXT_COLUMNS; x++) {
            const uint8_t *at = screen + VCON_CELL_BYTES * (y * CONS32_TEXT_COLUMNS + x);
            bool on = x < w && y < h;
            uint8_t ch = on ? cells[VCON_CELL_BYTES * (y * w + x)] : (uint8_t)' ';

            CHECK(at[0] == ch && at[1] == VCON_DEFAULT_ATTR);
        }
    }
    return true;
}

/* 80 x 30 to 40 x 10 keeps rows 20 to 29, the cursor is clamped, the change counter moves and
 * the queue holds one resize event. The shown console's screen follows. */
bool test_vcon_resize_shrink(void)
{
    uint32_t used = pool_used();
    int32_t id = make_rows();
    uint32_t before;
    int32_t y;

    CHECK(id > VCON_SYSTEM && ConShow(id) == 0);
    before = ConChanged(id);
    CHECK(ConResize(id, 40, 10) == 0 && ConChanged(id) != before);
    CHECK(ConCells(id, cells, BIG_BYTES) == 40 * 10 * VCON_CELL_BYTES);
    for (y = 0; y < 10; y++) {
        CHECK(row_number(40, y, 20 + y));
    }
    CHECK(cursor_at(id, 39, 9) && *CONS32_CURSOR == (39u | (9u << 8)));
    CHECK(pending(id) == 1u && take(id) == RESIZE_EVENT_40_10);
    CHECK(screen_shows(id, 40, 10));
    CHECK(drop(id));
    return pool_used() == used;
}

/* 80 x 30 to 128 x 64 keeps all 30 rows at the bottom and blanks the rest. */
bool test_vcon_resize_grow(void)
{
    uint32_t used = pool_used();
    int32_t id = make_rows();
    int32_t y;

    CHECK(id > VCON_SYSTEM && ConResize(id, 128, 64) == 0);
    CHECK(ConCells(id, cells, BIG_BYTES) == BIG_BYTES);
    for (y = 0; y < 34; y++) {
        CHECK(row_holds(128, y, ""));
    }
    for (y = 34; y < 64; y++) {
        CHECK(row_number(128, y, y - 34));
    }
    CHECK(cursor_at(id, 70, 63) && pending(id) == 1u && take(id) == 0x08004080u);
    CHECK(drop(id));
    return pool_used() == used;
}

/* A console whose ring has wrapped keeps its newest rows, in order. */
bool test_vcon_resize_wrapped(void)
{
    uint32_t used = pool_used();
    int32_t id = make_rows();
    int32_t i;

    CHECK(id > VCON_SYSTEM);
    ConClear();
    for (i = 0; i < 45; i++) {
        Print("R%d\n", i);
    }
    CHECK(vcon_get(id)->top != 0 && cursor_at(id, 0, 29));
    CHECK(ConResize(id, 50, 10) == 0 && ConCells(id, cells, BIG_BYTES) == 50 * 10 * 2);
    for (i = 0; i < 9; i++) {
        CHECK(row_number(50, i, 36 + i));
    }
    CHECK(row_holds(50, 9, "") && cursor_at(id, 0, 9));
    CHECK(drop(id));
    return pool_used() == used;
}

static void foreign_resize(void)
{
    foreign_result = ConResize(made, 40, 10);
}

/* Takes the pool's runs until none holds pages pages, into bases and counts, at most max of
 * them. Returns how many it took. */
static int32_t hog(uint32_t pages, uint32_t *bases, uint32_t *counts, int32_t max)
{
    int32_t n = 0;

    kernel_lock();
    while (n < max && pool_largest_run() >= pages) {
        counts[n] = pool_largest_run();
        bases[n] = PagesAlloc(counts[n]);
        n++;
    }
    kernel_unlock();
    return n;
}

static void unhog(const uint32_t *bases, const uint32_t *counts, int32_t n)
{
    kernel_lock();
    while (n-- > 0) {
        PagesFree(bases[n], counts[n]);
    }
    kernel_unlock();
}

/* Bad sizes and ids give -4, another task's console -1 and an empty pool -3, and each leaves
 * the grid and the queue as they were. */
bool test_vcon_resize_errors(void)
{
    uint32_t used = pool_used();
    int32_t id = make_rows();
    uint32_t bases[64];
    uint32_t counts[64];
    uint32_t before;
    int32_t n;
    int32_t task;

    CHECK(id > VCON_SYSTEM);
    before = ConChanged(id);
    CHECK(ConResize(id, 0, 10) == KERR_INVALID && ConResize(id, 129, 10) == KERR_INVALID);
    CHECK(ConResize(id, 40, 65) == KERR_INVALID && ConResize(id, 40, 0) == KERR_INVALID);
    CHECK(ConResize(VCON_SYSTEM, 40, 10) == KERR_INVALID && ConResize(65, 40, 10) == KERR_INVALID);
    made = id;
    foreign_result = 0;
    task = TaskSpawnFn(&foreign_resize, "resizer", TASK_SYSTEM, 1);
    CHECK(task > 0 && TaskWait(task) == 0 && foreign_result == KERR_NOT_FOUND);
    n = hog(5, bases, counts, 64);
    CHECK(ConResize(id, 128, 64) == KERR_NO_SPACE);
    unhog(bases, counts, n);
    CHECK(ConChanged(id) == before && pending(id) == 0u && cursor_at(id, 70, 29));
    CHECK(ConCells(id, cells, BIG_BYTES) == 80 * 30 * 2 && row_number(80, 0, 0));
    CHECK(row_number(80, 29, 29));
    CHECK(drop(id));
    return pool_used() == used;
}

/* ConPush refuses the kernel's event types, and GetChar skips a resize event and a graphics
 * event in front of a character, which GetEvent would return. */
bool test_vcon_resize_events(void)
{
    uint32_t used = pool_used();
    int32_t id = make_rows();

    CHECK(id > VCON_SYSTEM);
    CHECK(ConPush(id, 0x08000101u) == KERR_INVALID && ConPush(id, 0x09000001u) == KERR_INVALID);
    CHECK(ConResize(id, 40, 10) == 0);
    kernel_lock();
    input_console_post(id, 0x09000001u);
    kernel_unlock();
    CHECK(ConPush(id, CHARACTER_A) == 0 && pending(id) == 3u);
    CHECK(GetChar() == 'a' && pending(id) == 0u);
    CHECK(ConResize(id, 40, 11) == 0 && EventAvail() && GetEvent() == 0x08000B28);
    CHECK(drop(id));
    return pool_used() == used;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
