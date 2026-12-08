/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lend_fixture.h"

#include "../graphics_lend.h"
#include "../input.h"

#define KEY_PRESS 0x01010000u /* a key event, pressed, scancode in bits 15:0 */
#define KEY_RELEASE 0x01000000u
#define SCANCODE_LCTRL 224u
#define SCANCODE_LALT 226u
#define SCANCODE_F12 69u

int32_t lend_fx_own_console(void)
{
    int32_t id = ConCreate(0, 0);

    if (id <= VCON_SYSTEM) {
        return id;
    }
    kernel_lock();
    sched_current()->vcon = vcon_get(id);
    input_set_foreground(id, TaskId());
    kernel_unlock();
    return id;
}

int32_t lend_fx_spawn_on_console(void (*fn)(void), const char *name, int32_t priority)
{
    int32_t console = ConCreate(0, 0);
    int32_t id;

    if (console <= VCON_SYSTEM) {
        return console;
    }
    ConChildren(console);
    id = TaskSpawnFn(fn, name, priority, 1);
    ConChildren(0);
    return id;
}

uint32_t lend_fx_event(uint32_t ms)
{
    for (uint32_t waited = 0; waited <= ms; waited += 10) {
        while (EventAvail()) {
            uint32_t event = (uint32_t)GetEvent();

            if ((event >> INPUT_EVENT_TYPE_SHIFT) == INPUT_EVENT_GRAPHICS) {
                return event;
            }
        }
        TaskSleep(10);
    }
    return 0;
}

void lend_fx_hold_key(void)
{
    kernel_lock();
    input_queue_put(KEY_PRESS | SCANCODE_LCTRL);
    input_queue_put(KEY_PRESS | SCANCODE_LALT);
    input_queue_put(KEY_PRESS | SCANCODE_F12);
    input_queue_put(KEY_RELEASE | SCANCODE_F12);
    input_queue_put(KEY_RELEASE | SCANCODE_LALT);
    input_queue_put(KEY_RELEASE | SCANCODE_LCTRL);
    kernel_unlock();
}

uint32_t lend_fx_pool_used(void)
{
    uint32_t used;

    kernel_lock();
    used = memory_pages_used();
    kernel_unlock();
    return used;
}

bool lend_fx_wait(volatile int32_t *flag, uint32_t ms)
{
    for (uint32_t waited = 0; waited < ms && *flag == 0; waited += 10) {
        TaskSleep(10);
    }
    return *flag != 0;
}

void lend_fx_console_display(void)
{
    *CONS32_MODE = 1;
    *CONS32_VIDEO_RASTER = 0;
    *CONS32_PRESENT_CONTROL = 0;
    *CONS32_GLYPH_CONTROL = 0;
}

/* The Blitter v2 registers the release keeps, back at their reset values for the next test, and
 * the system console shown. */
void lend_fx_tidy(void)
{
    *CONS32_BLIT_MODE = 0;
    *CONS32_BLIT_END_XY = 0;
    *CONS32_BLIT_QUEUE_CONTROL = 0;
    ConShow(VCON_SYSTEM);
}

/* Starts a fill of the whole 1024 x 768 window, about 50 ms of Blitter work. */
void lend_fx_long_fill(void)
{
    *CONS32_BLIT_DST = (uint32_t)CONS32_HIRES_FRAMEBUFFER;
    *CONS32_BLIT_DST_XY = 0;
    *CONS32_BLIT_DST_STRIDE = 0;
    *CONS32_BLIT_SIZE = CONS32_PACK_XY(1024, 768);
    *CONS32_BLIT_COLOR = 0x21;
    *CONS32_BLIT_START = CONS32_BLIT_FILL;
}

/* Runs fn as a lender task, at interactive priority, from the console's display to its end. */
void lend_fx_run(void (*fn)(void))
{
    int32_t id;

    lend_fx_console_display();
    id = TaskSpawnFn(fn, "lender", TASK_INTERACTIVE, 1);
    if (id > 0) {
        TaskWait(id);
    }
    lend_fx_tidy();
}

/* Whether the caller owns graphics with the display hold_fx_start_filler gave it. */
bool lend_fx_lender_display(void)
{
    return graphics_owner() == sched_current() && *CONS32_PRESENT_KEY == LEND_FX_KEY &&
           *CONS32_VIDEO_RASTER == 1;
}

/* Waits, for at most 2 s, until child has no hold. Returns whether it has none. */
bool lend_fx_no_hold(int32_t child)
{
    for (uint32_t polls = 0; polls < 200; polls++) {
        if (hold_of(task_get((uint32_t)child)) == NULL) {
            return true;
        }
        TaskSleep(10);
    }
    return false;
}

/* Waits, for at most 500 ms, until the save task has ended. Returns whether it has. */
bool lend_fx_no_worker(void)
{
    for (uint32_t polls = 0; polls < 50 && hold_worker_task() != NULL; polls++) {
        TaskSleep(10);
    }
    return hold_worker_task() == NULL;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
