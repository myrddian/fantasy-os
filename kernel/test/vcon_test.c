/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include "../vcon.h"

#include <string.h>

/* Console output on the caller's virtual console (spec/abi/kernel-v5.md#console-output). The test
 * kernel's tasks write the system console, which is shown, so its grid is on the screen. The
 * tests write below the PASS lines and blank what they wrote, so the next line covers it. */

#define ATTR 0x07
#define UNMAPPED 0x01000000u
#define ROW_BYTES (CONS32_TEXT_COLUMNS * VCON_CELL_BYTES)

typedef void (*PutsFn)(const char *);
typedef int32_t (*WhereFn)(int32_t *, int32_t *);

static volatile int32_t start_x;
static volatile int32_t start_y;
static volatile int32_t after_y;
static volatile int32_t writer_console;
static volatile int32_t child_console;

static bool cell_is(const VConsole *c, int32_t x, int32_t y, uint8_t ch, uint8_t attr)
{
    const uint8_t *cell = vcon_row(c, y) + VCON_CELL_BYTES * x;

    return cell[0] == ch && cell[1] == attr;
}

/* The screen holds the cells and cursor of c, an 80 x 30 console, row by row through its ring,
 * now: no repaint is pending, as none may be when a console call has returned. */
bool vcon_test_screen_now(const VConsole *c)
{
    uint32_t cursor = (uint32_t)c->cursor_x | ((uint32_t)c->cursor_y << 8);
    bool same;
    int32_t y;

    kernel_lock();
    same = !VCON_REPAINT_PENDING();
    for (y = 0; y < CONS32_TEXT_ROWS; y++) {
        same = same && memcmp((const uint8_t *)CONS32_TEXT_RAM + ROW_BYTES * y, vcon_row(c, y),
                              ROW_BYTES) == 0;
    }
    kernel_unlock();
    return same && *CONS32_CURSOR == cursor;
}

/* The same once any pending repaint is done, for a test that shows a console with the kernel's
 * own vcon_show, which leaves the repaint to its caller. */
bool vcon_test_on_screen(const VConsole *c)
{
    vcon_settle();
    return vcon_test_screen_now(c);
}

static bool screen_matches(const VConsole *c)
{
    return vcon_test_screen_now(c);
}

static void write_child(void)
{
    child_console = sched_current()->vcon->id;
    cons32_puts("CD");
}

/* Writes "AB\n" through the export, then starts a child that writes "CD" after it. */
static void write_parent(void)
{
    int32_t x = -1;
    int32_t y = -1;

    writer_console = sched_current()->vcon->id;
    ((WhereFn)SymLookup("ConWhere"))(&x, &y);
    start_x = x;
    start_y = y;
    ((PutsFn)SymLookup("cons32_puts"))("AB\n");
    ConWhere(&x, &y);
    after_y = y;
    TaskWait(TaskSpawnFn(&write_child, "vchild", TASK_SYSTEM, 1));
}

/* A task's output lands in its console's grid with the console's attribute, the cursor follows
 * it, a child the task starts writes the same console, and the shown console is on the screen. */
bool test_vcon_output(void)
{
    VConsole *c = vcon_get(VCON_SYSTEM);
    int32_t row;

    CHECK(c != NULL && vcon_shown() == VCON_SYSTEM && c->attr == ATTR);
    CHECK(TaskWait(TaskSpawnFn(&write_parent, "vwriter", TASK_SYSTEM, 1)) == 0);
    CHECK(writer_console == VCON_SYSTEM && child_console == VCON_SYSTEM);
    CHECK(start_x == 0 && after_y == (start_y + 1 < c->height ? start_y + 1 : c->height - 1));
    row = after_y - 1;
    CHECK(cell_is(c, 0, row, 'A', ATTR) && cell_is(c, 1, row, 'B', ATTR));
    CHECK(cell_is(c, 0, after_y, 'C', ATTR) && cell_is(c, 1, after_y, 'D', ATTR));
    CHECK(c->cursor_x == 2 && c->cursor_y == after_y);
    CHECK(screen_matches(c));
    ConPutAt(0, row, ' ', ATTR);
    ConPutAt(1, row, ' ', ATTR);
    ConPutAt(0, after_y, ' ', ATTR);
    ConPutAt(1, after_y, ' ', ATTR);
    ConGoto(0, row);
    return screen_matches(c);
}

/* ConWhere reports the caller's cursor, skips a NULL pointer, and returns -4, writing nothing,
 * for a word outside RAM. */
bool test_vcon_where(void)
{
    VConsole *c = vcon_get(VCON_SYSTEM);
    int32_t x = -1;
    int32_t y = -1;

    CHECK(ConWhere(&x, &y) == 0 && x == c->cursor_x && y == c->cursor_y);
    CHECK(ConWhere(NULL, NULL) == 0 && ConWhere(NULL, &y) == 0 && y == c->cursor_y);
    x = -5;
    y = -5;
    CHECK(ConWhere(&x, (int32_t *)UNMAPPED) == KERR_INVALID && x == -5);
    CHECK(ConWhere((int32_t *)UNMAPPED, &y) == KERR_INVALID && y == -5);
    return true;
}

/* Output past the last row scrolls the grid, blanking the new row with the current attribute,
 * and the screen follows. Every write bumps the change counter, and the attribute is the
 * console's. */
bool test_vcon_scroll(void)
{
    VConsole *c = vcon_get(VCON_SYSTEM);
    int32_t last = c->height - 1;
    uint32_t changes;
    int32_t x;

    ConGoto(0, last);
    changes = c->changes;
    cons32_set_attr(0x1E);
    cons32_puts("S");
    cons32_set_attr(ATTR);
    cons32_puts("\n");
    CHECK(c->changes == changes + 2 && cell_is(c, 0, last - 1, 'S', 0x1E));
    for (x = 0; x < c->width; x++) {
        CHECK(cell_is(c, x, last, ' ', ATTR));
    }
    CHECK(c->cursor_x == 0 && c->cursor_y == last && screen_matches(c));
    ConPutAt(0, last - 1, ' ', ATTR);
    ConGoto(0, last - 1);
    return screen_matches(c);
}

/* A console of odd width scrolls on its grid alone: 81 x 30, not shown, filled row by row, so the
 * wrap after the last cell scrolls with the blanked row starting on an odd cell. The words after
 * the grid stay as they were. */
#define ODD_COLUMNS 81
#define ODD_ROWS 30
#define ODD_WORDS (ODD_COLUMNS * ODD_ROWS * VCON_CELL_BYTES / 4)
#define GUARD 0x5A5A5A5Au

static uint32_t odd_cells[ODD_WORDS + 1];

bool test_vcon_odd_scroll(void)
{
    VConsole c;
    int32_t x;
    int32_t y;

    memset(&c, 0, sizeof c);
    c.width = ODD_COLUMNS;
    c.height = ODD_ROWS;
    c.attr = 0x2A;
    c.cells = (uint8_t *)odd_cells;
    odd_cells[ODD_WORDS] = GUARD;
    kernel_lock();
    vcon_clear(&c);
    for (y = 0; y < ODD_ROWS; y++) {
        for (x = 0; x < ODD_COLUMNS; x++) {
            vcon_put(&c, (uint8_t)('A' + y));
        }
    }
    kernel_unlock();
    CHECK(c.cursor_x == 0 && c.cursor_y == ODD_ROWS - 1 && odd_cells[ODD_WORDS] == GUARD);
    for (y = 0; y < ODD_ROWS; y++) {
        for (x = 0; x < ODD_COLUMNS; x++) {
            uint8_t want = y < ODD_ROWS - 1 ? (uint8_t)('B' + y) : ' ';

            CHECK(cell_is(&c, x, y, want, 0x2A));
        }
    }
    return true;
}

/* No task at all writes the system console, and so does a task whose console is freed: freeing
 * a console moves its tasks to the system console. */
bool test_vcon_fallback(void)
{
    VConsole *c = vcon_get(VCON_SYSTEM);
    Task *self = sched_current();
    int32_t x = c->cursor_x;
    int32_t y = c->cursor_y;
    int32_t id = ConCreate(0, 0);

    CHECK(vcon_get(VCON_CAPACITY) == NULL && vcon_of_task(NULL) == c && id > VCON_SYSTEM);
    self->vcon = vcon_get(id);
    CHECK(ConFree(id) == 0 && self->vcon == c);
    cons32_puts("F");
    CHECK(cell_is(c, x, y, 'F', ATTR) && c->cursor_x == x + 1);
    ConPutAt(x, y, ' ', ATTR);
    ConGoto(x, y);
    return screen_matches(c);
}

/* cons32_puts writes its string in runs of at most 16 characters, each ending early after a
 * scroll, and leaves the same cells and cursor as cons32_putc a character at a time: on two 7 x 3
 * consoles, 85 characters with tabs, newlines, wraps, a backspace and a carriage return, which
 * scroll 13 times and leave "?abcdef" and "ghijklm" above a blank row. */
#define RUN_TEXT "ab\tcdefghij\n\n\nklmnopqrstuvwxyz0123456789\tABCDEFGHIJ\nKLMNOPQRSTUVWXYZ\b!\r?abcdefghijklm"
#define RUN_GRID_BYTES (7 * 3 * VCON_CELL_BYTES)

static int32_t written_on(int32_t id, bool by_puts, uint8_t *cells)
{
    Task *self = sched_current();
    VConsole *saved = self->vcon;
    const char *s;
    int32_t x = -1;
    int32_t y = -1;

    self->vcon = vcon_get(id);
    if (by_puts) {
        cons32_puts(RUN_TEXT);
    } else {
        for (s = RUN_TEXT; *s != '\0'; s++) {
            cons32_putc(*s);
        }
    }
    ConWhere(&x, &y);
    self->vcon = saved;
    ConCells(id, cells, RUN_GRID_BYTES);
    return x | (y << 8);
}

bool test_vcon_puts_runs(void)
{
    uint8_t by_puts[RUN_GRID_BYTES];
    uint8_t by_putc[RUN_GRID_BYTES];
    int32_t a = ConCreate(7, 3);
    int32_t b = ConCreate(7, 3);

    CHECK(a > VCON_SYSTEM && b > VCON_SYSTEM);
    CHECK(written_on(a, true, by_puts) == (2 << 8) && written_on(b, false, by_putc) == (2 << 8));
    CHECK(memcmp(by_puts, by_putc, RUN_GRID_BYTES) == 0);
    CHECK(by_puts[0] == '?' && by_puts[7 * VCON_CELL_BYTES] == 'g' && by_puts[13 * 2] == 'm');
    return ConFree(a) == 0 && ConFree(b) == 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
