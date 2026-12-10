/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "cons32.h"

/* VCON, for tests/integration/kernel/vcon.sh: the console calls
 * (spec/abi/kernel-v5.md#the-console-calls), run from SHELL on the system console. Each step
 * prints one line there, which the test checks. It makes console A and runs LS -1 /BIN onto it, makes B and ends a MORE there with a pushed
 * q, reads a pointer event on B before and after ConPointer, scrolls a small console C that is
 * not shown, and frees console D while a task reads it. Last it shows A and waits for a key: the
 * test reads the screen, sends Ctrl+Alt+F1 and a key, and VCON compares text RAM with the system
 * console's grid. Its consoles are freed when it ends. Run as `VCON mcp`, for
 * tests/integration/kernel/consoles_mcp.sh, it leaves B's q to the test's MCP console_send. */

#define CHAR(c) (0x07000000u | (uint32_t)(c))
#define POINTER_MOVE 0x02001405u /* X 5, Y 5 */
#define GRID_BYTES (80 * 30 * 2)

static uint8_t cells[GRID_BYTES];
static int32_t console_a;
static int32_t leave_q; /* the test pushes B's q through MCP */
static volatile int32_t got_event;
static volatile int32_t stranger_results[5];

/* Whether a row of the w-column grid in cells is text followed by blanks. */
static int32_t has_row(int32_t w, int32_t h, const char *text)
{
    int32_t length = (int32_t)strlen(text);
    int32_t y;
    int32_t x;

    for (y = 0; y < h; y++) {
        const uint8_t *row = cells + 2 * y * w;

        for (x = 0; x < w; x++) {
            uint8_t want = x < length ? (uint8_t)text[x] : (uint8_t)' ';

            if (row[2 * x] != want) {
                break;
            }
        }
        if (x == w) {
            return 1;
        }
    }
    return 0;
}

/* The bad sizes, ids and buffers. */
static void check_errors(void)
{
    int32_t errors = 0;

    errors += ConCreate(129, 30) == KERR_INVALID;
    errors += ConCreate(80, 65) == KERR_INVALID;
    errors += ConCreate(-1, 30) == KERR_INVALID;
    errors += ConFree(1) == KERR_INVALID;
    errors += ConFree(64) == KERR_INVALID;
    errors += ConCells(65, cells, GRID_BYTES) == KERR_INVALID;
    errors += ConCells(1, (uint8_t *)0xF0000000u, GRID_BYTES) == KERR_INVALID;
    errors += ConChanged(64) == 0;
    errors += ConPush(64, CHAR('x')) == KERR_INVALID;
    errors += ConPush(1, 0x09000000u) == KERR_INVALID;
    errors += ConShow(0) == KERR_INVALID;
    errors += ConChildren(64) == KERR_INVALID;
    cons32_print("VCON errors %d\n", errors);
}

/* Console A, 80 x 30 by default, gets LS -1 /BIN, one name per line. */
static void run_listing(void)
{
    uint32_t before;
    int32_t size;

    console_a = ConCreate(0, 0);
    before = ConChanged(console_a);
    ConChildren(console_a);
    TaskWait(TaskRunWith("/BIN/LS", "-1 /BIN", TASK_INTERACTIVE, 0));
    ConChildren(0);
    size = ConCells(console_a, cells, GRID_BYTES);
    cons32_print("VCON A %d size %d listing %d changed %d\n", console_a, size,
                 has_row(80, 30, "SHELL"), ConChanged(console_a) > before);
}

/* Console B gets a MORE, which a pushed q ends. */
static int32_t run_more(void)
{
    int32_t b = ConCreate(40, 10);
    int32_t more;
    int32_t pushed;

    ConChildren(b);
    more = TaskRunWith("/BIN/MORE", "/README.TXT", TASK_INTERACTIVE, 0);
    ConChildren(0);
    pushed = leave_q ? 0 : ConPush(b, CHAR('q'));
    cons32_print("VCON B %d push %d more %d\n", b, pushed, TaskWait(more));
    return b;
}

static void read_event(void)
{
    got_event = GetEvent();
}

/* A pointer event reaches B only once B has opted in. */
static void check_pointer(int32_t b)
{
    int32_t reader;
    int32_t off;
    int32_t on;

    ConChildren(b);
    reader = TaskSpawnFn(&read_event, "reader", TASK_INTERACTIVE, 0);
    ConChildren(0);
    off = ConPush(b, POINTER_MOVE);
    ConPointer(b, 1);
    on = ConPush(b, POINTER_MOVE);
    TaskWait(reader);
    cons32_print("VCON pointer %d %d %08x\n", off, on, (uint32_t)got_event);
}

static void print_lines(void)
{
    cons32_set_attr(0x1E);
    cons32_puts("1\n2\n3\n4\n");
}

/* Console C, 6 x 3 and not shown, scrolls: rows 3 and 4 and a blank row in the attribute set. */
static void check_scroll(void)
{
    int32_t c = ConCreate(6, 3);

    ConChildren(c);
    TaskWait(TaskSpawnFn(&print_lines, "lines", TASK_INTERACTIVE, 0));
    ConChildren(0);
    ConCells(c, cells, 6 * 3 * 2);
    cons32_print("VCON scroll %c%c%c %02x %02x\n", cells[0], cells[12], cells[24] == ' ' ? '_' : '?',
                 cells[1], cells[35]);
}

/* Every call that changes A refuses a task that does not own it. */
static void stranger(void)
{
    stranger_results[0] = ConFree(console_a);
    stranger_results[1] = ConPush(console_a, CHAR('x'));
    stranger_results[2] = ConShow(console_a);
    stranger_results[3] = ConPointer(console_a, 1);
    stranger_results[4] = ConChildren(console_a);
}

static void read_on_freed(void)
{
    int32_t c = GetChar();

    cons32_print("VCON moved %c\n", c);
}

/* D is freed while a task waits for a key on it: the task goes on, on the system console, and the
 * test's key reaches it there once it has the foreground. */
static void check_free_in_use(void)
{
    int32_t d = ConCreate(20, 5);
    int32_t reader;
    int32_t freed;
    KTaskInfo info;

    TaskWait(TaskSpawnFn(&stranger, "stranger", TASK_INTERACTIVE, 0));
    cons32_print("VCON stranger %d %d %d %d %d\n", stranger_results[0], stranger_results[1],
                 stranger_results[2], stranger_results[3], stranger_results[4]);
    ConChildren(d);
    reader = TaskSpawnFn(&read_on_freed, "freed", TASK_INTERACTIVE, 0);
    ConChildren(0);
    TaskSleep(20);
    TaskInfo(reader, &info);
    freed = ConFree(d);
    cons32_print("VCON free %d blocked %d again %d\n", freed, info.state == TASK_BLOCKED,
                 ConChanged(d));
    TaskForeground(reader);
    TaskWait(reader);
    TaskForeground(TaskId());
}

/* Shows A, waits for the key the test sends after the rescue key, and compares the screen with
 * the system console. */
static void check_show(void)
{
    int32_t shown = ConShow(console_a);

    GetChar();
    ConCells(1, cells, GRID_BYTES);
    cons32_print("VCON shown %d same %d\n", shown,
                 memcmp(cells, (const void *)CONS32_TEXT_RAM, GRID_BYTES) == 0);
}

int main(int argc, char **argv)
{
    int32_t b;

    leave_q = argc > 1 && strcmp(argv[1], "mcp") == 0;
    check_errors();
    run_listing();
    b = run_more();
    check_pointer(b);
    check_scroll();
    check_free_in_use();
    check_show();
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
