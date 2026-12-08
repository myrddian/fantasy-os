/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#define ORIGIN CONS32_PACK_XY(-4, 2)
#define CLIP_ORIGIN CONS32_PACK_XY(8, 6)
#define CLIP_SIZE CONS32_PACK_XY(613, 409)
#define HIRES_FILL_EDGES 792608u
#define GLYPH_CELL 0x1F041u /* 'A' in colour 241 on 1 */

static volatile bool owner_started;
static volatile uint32_t trapped;

static void prepare_console(void)
{
    *CONS32_MODE = 1;
    *CONS32_VIDEO_RASTER = 0;
    *CONS32_PRESENT_CONTROL = 0;
    *CONS32_PRESENT_ORIGIN = ORIGIN;
    *CONS32_PRESENT_CLIP_ORIGIN = CLIP_ORIGIN;
    *CONS32_PRESENT_CLIP_SIZE = CLIP_SIZE;
    *CONS32_PRESENT_KEY = 15;
    *CONS32_GLYPH_CONTROL = 0;
    CONS32_GLYPH_MAP[5] = 0;
}

static bool console_restored(void)
{
    return *CONS32_MODE == 1 && *CONS32_VIDEO_RASTER == 0 && *CONS32_PRESENT_CONTROL == 0 &&
           *CONS32_PRESENT_ORIGIN == ORIGIN && *CONS32_PRESENT_CLIP_ORIGIN == CLIP_ORIGIN &&
           *CONS32_PRESENT_CLIP_SIZE == CLIP_SIZE && *CONS32_PRESENT_KEY == 15 &&
           *CONS32_SCENE_COPPER == 0 && *CONS32_DISPLAY_COPPER == 0 &&
           *CONS32_RASTER_BUFFER_CONTROL == 0 && *CONS32_GLYPH_CONTROL == 0;
}

static void use_graphics(void)
{
    if (GraphicsAcquire() != 0) {
        TaskExit(90);
    }
    *CONS32_MODE = 0;
    *CONS32_VIDEO_RASTER = 1;
    *CONS32_PRESENT_CONTROL = 3;
    *CONS32_PRESENT_ORIGIN = CONS32_PACK_XY(43, 42);
    *CONS32_PRESENT_CLIP_ORIGIN = 0;
    *CONS32_PRESENT_CLIP_SIZE = CONS32_PACK_XY(1024, 768);
    *CONS32_PRESENT_KEY = 220;
    *CONS32_SCENE_COPPER = CONS32_COPPER_ENABLE;
    *CONS32_DISPLAY_COPPER = CONS32_COPPER_ENABLE;
    *CONS32_RASTER_BUFFER_CONTROL = CONS32_BUFFER_1024;
    *CONS32_GLYPH_CONTROL = 1;
    CONS32_GLYPH_MAP[5] = GLYPH_CELL;
}

static void exit_graphics(void)
{
    use_graphics();
    /* Acquiring twice must preserve the original settings, even after writes. */
    TaskExit(GraphicsAcquire() == 0 ? 23 : 90);
}

bool test_graphics_exit(void)
{
    prepare_console();
    int32_t id = TaskSpawnFn(&exit_graphics, "gfxexit", TASK_BACKGROUND, 1);
    /* The plane is disabled for the next owner, and the map keeps its bytes (ADR 0030 §5). */
    return id > 0 && TaskWait(id) == 23 && console_restored() && CONS32_GLYPH_MAP[5] == GLYPH_CELL;
}

static void fill_and_sleep(void)
{
    use_graphics();
    while ((*CONS32_RASTER_BUFFER_STATUS & CONS32_BUFFER_1024) == 0) {
    }
    *CONS32_BLIT_DST = (uint32_t)CONS32_HIRES_FRAMEBUFFER;
    *CONS32_BLIT_DST_XY = 0;
    *CONS32_BLIT_DST_STRIDE = 0;
    *CONS32_BLIT_SIZE = CONS32_PACK_XY(1024, 768);
    *CONS32_BLIT_COLOR = 0x21;
    *CONS32_BLIT_START = CONS32_BLIT_FILL;
    *CONS32_RASTER_FLIP = CONS32_BUFFER_1024;
    owner_started = true;
    TaskSleep(1000);
}

static bool wait_for_owner(void)
{
    for (uint32_t poll = 0; poll < 6 && !owner_started; poll++) {
        TaskSleep(10);
    }
    return owner_started;
}

bool test_graphics_kill(void)
{
    prepare_console();
    owner_started = false;
    uint32_t flips = *CONS32_RASTER_FLIPS_1024;
    int32_t id = TaskSpawnFn(&fill_and_sleep, "gfxkill", TASK_BACKGROUND, 1);
    if (id <= 0) {
        return false;
    }
    bool started = wait_for_owner();
    uint32_t pending = CONS32_BUFFER_PENDING(CONS32_BUFFER_1024);
    bool ok = started && (*CONS32_RASTER_BUFFER_STATUS & pending) != 0 &&
              *CONS32_BLIT_EDGES == HIRES_FILL_EDGES && *CONS32_BLIT_REMAINING > 0 &&
              GraphicsAcquire() == KERR_BUSY;
    bool killed = TaskKill(id) == 0;
    ok = ok && killed && TaskWait(id) == -1 && console_restored() &&
         (*CONS32_RASTER_BUFFER_STATUS & pending) == 0 && *CONS32_BLIT_REMAINING > 0;
    /* The full page takes about 50 ms. Give the admitted blit time to retire. */
    TaskSleep(60);
    return ok && (*CONS32_RASTER_BUFFER_STATUS & CONS32_BUFFER_1024) == 0 &&
           *CONS32_RASTER_FLIPS_1024 == flips && *CONS32_BLIT_REMAINING == 0;
}

static void trap_graphics(void)
{
    use_graphics();
    trapped = *(const volatile uint32_t *)0x01000000u;
}

bool test_graphics_trap(void)
{
    prepare_console();
    uint32_t sequence = kernel_crash_record[0];
    int32_t id = TaskSpawnFn(&trap_graphics, "gfxtrap", TASK_BACKGROUND, 1);
    return id > 0 && TaskWait(id) == -1 && console_restored() &&
           kernel_crash_record[0] == sequence + 1 && kernel_crash_record[6] == 12;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
