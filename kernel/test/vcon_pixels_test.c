/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include "../con_record.h"

#include <limits.h>
#include <string.h>

/* Pixel consoles and PaletteSet (spec/abi/kernel-v6.md#pixel-consoles): making one, who may reach
 * its surface, its damage box and a surface freed while a task still draws on it. Each test gives
 * back the pool pages it takes. */

#define SURFACE_W 256
#define SURFACE_H 192
#define SURFACE_BYTES (SURFACE_W * SURFACE_H)
#define SURFACE_PAGES ((SURFACE_BYTES + PAGE_SIZE - 1) / PAGE_SIZE)

static volatile int32_t console;
static volatile int32_t results[5];
static uint8_t *volatile surfaces[2];
static volatile uint32_t drawn;
static volatile bool stop;

static uint32_t pool_used(void)
{
    KMemInfo info;

    MemInfo(&info);
    return info.pool_pages_used;
}

/* Leaves the pool's highest free pages, which the surface will take, full of 0xAA. */
static void dirty_pool(void)
{
    uint32_t base;

    kernel_lock();
    base = PagesAlloc(SURFACE_PAGES + 2u);
    memset((void *)base, 0xAA, (SURFACE_PAGES + 2u) * PAGE_SIZE);
    PagesFree(base, SURFACE_PAGES + 2u);
    kernel_unlock();
}

static bool all_zero(const uint8_t *p, uint32_t n)
{
    uint32_t i;

    for (i = 0; i < n; i++) {
        if (p[i] != 0) {
            return false;
        }
    }
    return true;
}

/* ConCreatePixels gives a zeroed surface in RAM, which the record describes, and refuses bad
 * sizes; ConResize refuses a pixel console. */
bool test_vcon_pixels_create(void)
{
    uint32_t used = pool_used();
    volatile ConRecordEntry *e;
    uint8_t *p = NULL;
    int32_t w = 0;
    int32_t h = 0;
    int32_t id;

    CHECK(ConCreatePixels(254, SURFACE_H) == KERR_INVALID && ConCreatePixels(1028, 4) == KERR_INVALID);
    CHECK(ConCreatePixels(SURFACE_W, 769) == KERR_INVALID && ConCreatePixels(0, 4) == KERR_INVALID);
    CHECK(ConCreatePixels(4, 0) == KERR_INVALID && pool_used() == used);
    dirty_pool();
    id = ConCreatePixels(SURFACE_W, SURFACE_H);
    CHECK(id > VCON_SYSTEM && ConSurface(id, &p, &w, &h) == 0);
    CHECK(w == SURFACE_W && h == SURFACE_H && (uint32_t)p >= POOL_START);
    CHECK((uint32_t)p + SURFACE_BYTES <= POOL_END && all_zero(p, SURFACE_BYTES));
    e = &con_record()->entries[id - 1];
    CHECK(e->kind == CON_KIND_PIXEL && e->surface == (uint32_t)p && e->surface_bytes == SURFACE_BYTES);
    CHECK(e->width == 80u && e->height == 30u && e->sequence % 2u == 0);
    CHECK(e->surface_w == SURFACE_W && e->surface_h == SURFACE_H);
    CHECK(pool_used() == used + 2u + SURFACE_PAGES);
    CHECK(ConResize(id, 40, 10) == KERR_INVALID && ConSurface(id, NULL, NULL, NULL) == 0);
    CHECK(ConSurface(id, (uint8_t **)0xF0000000u, NULL, NULL) == KERR_INVALID);
    CHECK(ConFree(id) == 0 && ConSurface(id, &p, NULL, NULL) == KERR_INVALID);
    return pool_used() == used;
}

/* From a task: console's surface, a damage mark and a take, their results in results. */
static void ask_surface(void)
{
    uint8_t *p = NULL;
    uint8_t *own = NULL;
    int32_t rect[4];

    results[0] = ConSurface(console, &p, NULL, NULL);
    results[1] = ConDamage(console, 0, 0, 1, 1);
    results[2] = ConDamageTake(console, rect);
    results[3] = ConSurface(0, &own, NULL, NULL);
    results[4] = ConDamage(0, 2, 2, 1, 1);
    surfaces[0] = p;
    surfaces[1] = own;
}

/* Runs ask_surface on console id when on is true, else on the caller's console. */
static void ask_from(int32_t id, bool on)
{
    int32_t task;

    console = id;
    results[0] = 1;
    ConChildren(on ? id : 0);
    task = TaskSpawnFn(&ask_surface, "ask", TASK_SYSTEM, 1);
    ConChildren(0);
    TaskWait(task);
}

/* The owner and a task on the console reach its surface, and another task gets -1. Id 0 names
 * the caller's own console. A text console has no surface. */
bool test_vcon_pixels_surface(void)
{
    uint32_t used = pool_used();
    int32_t id = ConCreatePixels(64, 32);
    int32_t text = ConCreate(20, 4);
    int32_t rect[4];

    CHECK(id > VCON_SYSTEM && text > VCON_SYSTEM);
    ask_from(id, true);
    CHECK(results[0] == 0 && results[1] == 0 && results[2] == KERR_NOT_FOUND);
    CHECK(results[3] == 0 && results[4] == 0 && surfaces[1] == surfaces[0] && surfaces[0] != NULL);
    ask_from(id, false);
    CHECK(results[0] == KERR_NOT_FOUND && results[1] == KERR_NOT_FOUND && results[2] == KERR_NOT_FOUND);
    CHECK(results[3] == KERR_INVALID && results[4] == KERR_INVALID);
    CHECK(ConSurface(text, NULL, NULL, NULL) == KERR_INVALID && ConDamage(text, 0, 0, 1, 1) == KERR_INVALID);
    CHECK(ConDamageTake(text, rect) == KERR_INVALID && ConSurface(VCON_SYSTEM, NULL, NULL, NULL) == KERR_INVALID);
    CHECK(ConDamageTake(id, rect) == 1 && rect[0] == 0 && rect[1] == 0 && rect[2] == 3 && rect[3] == 3);
    CHECK(ConFree(id) == 0 && ConFree(text) == 0);
    return pool_used() == used;
}

static bool take_is(int32_t id, int32_t x, int32_t y, int32_t w, int32_t h)
{
    int32_t rect[4] = { -1, -1, -1, -1 };

    return ConDamageTake(id, rect) == 1 && rect[0] == x && rect[1] == y && rect[2] == w && rect[3] == h;
}

/* Damage merges into one box, clipped to the surface, and each call moves ConChanged. */
bool test_vcon_pixels_damage(void)
{
    uint32_t used = pool_used();
    int32_t id = ConCreatePixels(SURFACE_W, SURFACE_H);
    int32_t rect[4] = { 7, 7, 7, 7 };
    uint32_t before;

    CHECK(id > VCON_SYSTEM && ConDamageTake(id, rect) == 0 && rect[0] == 7);
    before = ConChanged(id);
    CHECK(ConDamage(id, 10, 10, 5, 5) == 0 && ConChanged(id) > before);
    before = ConChanged(id);
    CHECK(ConDamage(id, 20, 0, 4, 4) == 0 && ConChanged(id) > before);
    CHECK(take_is(id, 10, 0, 14, 15) && ConDamageTake(id, rect) == 0);
    CHECK(ConDamage(id, -5, 180, 300, 100) == 0 && take_is(id, 0, 180, SURFACE_W, 12));
    CHECK(ConDamage(id, 100, 100, INT_MAX, INT_MAX) == 0 && take_is(id, 100, 100, 156, 92));
    CHECK(ConDamage(id, INT_MIN, INT_MIN, INT_MAX, INT_MAX) == 0 && ConDamageTake(id, rect) == 0);
    CHECK(ConDamage(id, SURFACE_W, 0, 5, 5) == 0 && ConDamage(id, 0, 0, 0, 9) == 0);
    CHECK(ConDamageTake(id, rect) == 0 && ConDamage(id, 0, 0, -1, 1) == KERR_INVALID);
    CHECK(ConDamageTake(id, NULL) == KERR_INVALID && ConDamageTake(id, (int32_t *)0xF0000000u) == KERR_INVALID);
    CHECK(ConDamage(65, 0, 0, 1, 1) == KERR_INVALID && ConDamageTake(0, rect) == KERR_INVALID);
    CHECK(ConFree(id) == 0);
    return pool_used() == used;
}

/* Takes the graphics claim and sets entry 3, its result in results[0]. */
static void theme_owner(void)
{
    results[0] = GraphicsAcquire() == 0 ? PaletteSet(3, 0x00ABCDEFu) : 99;
}

/* Entries 16 to 255 are anyone's, 0 to 15 the graphics owner's alone. */
bool test_palette_set(void)
{
    uint32_t saved16 = CONS32_PALETTE[16];
    uint32_t saved3 = CONS32_PALETTE[3];
    int32_t task;

    CHECK(PaletteSet(16, 0x123456u) == 0 && CONS32_PALETTE[16] == 0x123456u);
    CHECK(PaletteSet(3, 0x111111u) == KERR_NOT_FOUND && CONS32_PALETTE[3] == saved3);
    CHECK(PaletteSet(256, 0) == KERR_INVALID && PaletteSet(-1, 0) == KERR_INVALID);
    CHECK(PaletteSet(17, 0x01000000u) == KERR_INVALID);
    results[0] = 1;
    task = TaskSpawnFn(&theme_owner, "theme", TASK_SYSTEM, 1);
    TaskWait(task);
    CHECK(results[0] == 0 && CONS32_PALETTE[3] == 0x00ABCDEFu);
    CONS32_PALETTE[3] = saved3;
    CONS32_PALETTE[16] = saved16;
    return true;
}

/* Draws on its console's surface until stop, counting the bytes it wrote. */
static void drawer(void)
{
    uint8_t *p = NULL;
    int32_t w = 0;
    int32_t h = 0;
    uint32_t i;

    ConSurface(console, &p, &w, &h);
    for (i = 0; !stop; i++) {
        p[i % (uint32_t)(w * h)] = (uint8_t)i;
        drawn = i + 1u;
        if (i % 4096u == 4095u) {
            TaskYield();
        }
    }
}

static void wait_drawn(uint32_t after)
{
    while (drawn <= after) {
        TaskSleep(MS_PER_TICK);
    }
}

/* Lets the drawer task end and waits for it, so a failed check leaves no task drawing. */
static bool end_drawer(int32_t task, bool ok)
{
    stop = true;
    return TaskWait(task) == 0 && ok;
}

/* Review Focus 2: a surface freed while a task draws on it stays out of the pool, so a PagesTake
 * meanwhile gets other pages, until that task ends. */
bool test_vcon_pixels_orphan(void)
{
    uint32_t used = pool_used();
    uint8_t *p = NULL;
    uint32_t base;
    uint32_t mark;
    int32_t task;
    bool ok;

    console = ConCreatePixels(SURFACE_W, SURFACE_H);
    CHECK(console > VCON_SYSTEM && ConSurface(console, &p, NULL, NULL) == 0);
    drawn = 0;
    stop = false;
    ConChildren(console);
    task = TaskSpawnFn(&drawer, "drawer", TASK_SYSTEM, 1);
    ConChildren(0);
    wait_drawn(0);
    mark = pool_used();
    ok = ConFree(console) == 0 && pool_used() == mark - 2u;
    ok = ok && task_get((uint32_t)task)->vcon == vcon_get(VCON_SYSTEM);
    base = PagesTake(SURFACE_PAGES);
    ok = ok && base != 0;
    ok = ok && (base >= (uint32_t)p + SURFACE_BYTES || base + SURFACE_PAGES * PAGE_SIZE <= (uint32_t)p);
    mark = drawn;
    wait_drawn(mark + 10000u);
    PagesGive(base);
    CHECK(end_drawer(task, ok));
    return pool_used() == used;
}

/* Starts a drawer on a pixel console of its own and sleeps, to be killed. */
static void maker(void)
{
    console = ConCreatePixels(SURFACE_W, SURFACE_H);
    ConChildren(console);
    TaskSpawnFn(&drawer, "drawer", TASK_SYSTEM, 1);
    TaskSleep(100000);
}

/* A pixel console whose maker ends keeps its surface for the task still drawing on it. */
bool test_vcon_pixels_maker_end(void)
{
    uint32_t used = pool_used();
    int32_t task;
    int32_t i;
    int32_t drawer_id = -1;
    bool ok;

    console = 0;
    drawn = 0;
    stop = false;
    task = TaskSpawnFn(&maker, "maker", TASK_SYSTEM, 1);
    wait_drawn(0);
    for (i = 1; i < (int32_t)TASK_CAPACITY; i++) {
        if (kernel_task_table[i].state != TASK_FREE && strcmp(kernel_task_table[i].name, "drawer") == 0) {
            drawer_id = i;
        }
    }
    CHECK(drawer_id > 0);
    ok = TaskKill(task) == 0 && TaskWait(task) == -1 && vcon_get(console) == NULL;
    ok = ok && pool_used() == used + SURFACE_PAGES + 1u; /* and the drawer's one heap page */
    wait_drawn(drawn + 1000u);
    CHECK(end_drawer(drawer_id, ok));
    return pool_used() == used;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
