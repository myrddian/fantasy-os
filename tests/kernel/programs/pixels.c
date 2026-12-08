/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>
#include <stddef.h>
#include <stdint.h>

#include "cons32.h"

/* PIXELS, for tests/integration/kernel/pixels.sh: pixel consoles, damage and PaletteSet
 * (spec/abi/kernel-v6.md#pixel-consoles) through the real exports, run from SHELL on the system
 * console. Each step prints one line there, which the test checks. It makes a 256 x 192 pixel
 * console and waits for a key, so the test can read the console record through MCP, then frees
 * that console while one of its threads draws on the surface. */

#define W 256
#define H 192
#define PAGES ((W * H + 4095) / 4096)

static int32_t console;
static volatile int32_t asked;
static volatile uint32_t drawn;
static volatile int32_t stop;

static int32_t all_zero(const uint8_t *p, int32_t n)
{
    int32_t i;

    for (i = 0; i < n; i++) {
        if (p[i] != 0) {
            return 0;
        }
    }
    return 1;
}

static uint32_t pool_used(void)
{
    KMemInfo info;

    MemInfo(&info);
    return info.pool_pages_used;
}

static void ask(void)
{
    asked = ConSurface(console, NULL, NULL, NULL);
}

/* ConSurface from a thread, on the console when on is not 0. */
static int32_t ask_from(int32_t on)
{
    ConChildren(on ? console : 0);
    TaskWait(TaskSpawnFn(&ask, "ask", TASK_INTERACTIVE, 0));
    ConChildren(0);
    return asked;
}

static void check_create(void)
{
    int32_t errors = 0;
    uint8_t *p = NULL;
    int32_t w = 0;
    int32_t h = 0;
    int32_t got;

    errors += ConCreatePixels(254, H) == KERR_INVALID;
    errors += ConCreatePixels(1028, H) == KERR_INVALID;
    errors += ConCreatePixels(W, 769) == KERR_INVALID;
    console = ConCreatePixels(W, H);
    got = ConSurface(console, &p, &w, &h);
    cons32_print("PIXELS create %d errors %d surface %d %dx%d zero %d resize %d\n", console, errors,
                 got, w, h, all_zero(p, W * H), ConResize(console, 40, 10));
}

static void check_surface(void)
{
    int32_t text = ConCreate(20, 4);
    int32_t child = ask_from(1);
    int32_t stranger = ask_from(0);

    cons32_print("PIXELS child %d stranger %d text %d\n", child, stranger,
                 ConSurface(text, NULL, NULL, NULL));
    ConFree(text);
}

static void check_damage(void)
{
    uint32_t before = ConChanged(console);
    int32_t rect[4] = { 0, 0, 0, 0 };
    int32_t took;

    ConDamage(console, 10, 10, 5, 5);
    ConDamage(console, 20, 0, 4, 4);
    took = ConDamageTake(console, rect);
    cons32_print("PIXELS damage %d %d %d %d %d again %d changed %d\n", took, rect[0], rect[1],
                 rect[2], rect[3], ConDamageTake(console, rect), ConChanged(console) > before);
}

static void check_palette(void)
{
    cons32_print("PIXELS palette %d theme %d range %d\n", PaletteSet(16, 0x123456u),
                 PaletteSet(3, 0x111111u), PaletteSet(256, 0));
}

/* Draws on the console's surface until stop. */
static void drawer(void)
{
    uint8_t *p = NULL;
    uint32_t i;

    ConSurface(console, &p, NULL, NULL);
    for (i = 0; !stop; i++) {
        p[i % (W * H)] = (uint8_t)i;
        drawn = i + 1u;
        if (i % 1024u == 1023u) {
            TaskYield();
        }
    }
}

static void wait_drawn(uint32_t after)
{
    while (drawn <= after) {
        TaskSleep(10);
    }
}

/* Review Focus 2: the surface outlives ConFree while the drawer runs, so ConFree gives back only
 * the grid's 2 pages and a PagesTake meanwhile gets other pages. The surface's are back, with the
 * drawer's own, once the drawer has ended. */
static void check_orphan(void)
{
    uint8_t *p = NULL;
    uint32_t before;
    uint32_t base;
    uint32_t mark;
    int32_t task;
    int32_t freed;
    int32_t apart;
    uint32_t grid;

    ConSurface(console, &p, NULL, NULL);
    ConChildren(console);
    task = TaskSpawnFn(&drawer, "drawer", TASK_INTERACTIVE, 0);
    ConChildren(0);
    wait_drawn(0);
    before = pool_used();
    freed = ConFree(console);
    grid = before - pool_used();
    base = PagesTake(PAGES);
    apart = base >= (uint32_t)p + W * H || base + PAGES * 4096u <= (uint32_t)p;
    mark = drawn;
    wait_drawn(mark + 4096u);
    PagesGive(base);
    stop = 1;
    TaskWait(task);
    cons32_print("PIXELS orphan free %d grid %d apart %d drawing %d back %d\n", freed, grid, apart,
                 drawn > mark, before - pool_used() >= 2u + PAGES);
}

int main(void)
{
    check_create();
    check_surface();
    check_damage();
    check_palette();
    GetChar();
    check_orphan();
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
