/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_fixture.h"

#include "../gfx_device.h"
#include "../timing.h"

/* Source 10 and GraphicsWait (spec/abi/kernel-v9.md §Interrupts and §GraphicsWait). The V2 tests
 * pass at once on a V1 machine, and wait_v1 on a V2 machine. */

#define ENABLE_V1 0xE7u
#define ENABLE_V2 0x4E7u
#define ENABLE_SEQ 0x100u /* bit 8, the sequencer, on wherever seq_init found it */
#define PUBLISH_FRAMES 8u /* blanks a fixture frame is waited for: it publishes at the third */

static volatile uint32_t wait_for;
static volatile uint32_t waiter_result;
static volatile uint32_t waiter_frame;
static volatile bool waiter_done;

static bool publishing_clear(void)
{
    return (*CONS32_IRQ_PENDING & CONS32_IRQ_FRAME_PUBLISHED) == 0;
}

/* Sleeps a blank at a time until FRAME_PUBLISHED passes published; the frame then, or 0. */
static uint32_t frame_published(uint32_t published)
{
    for (uint32_t i = 0; i < PUBLISH_FRAMES; i++) {
        uint32_t frame = WaitFrame();

        if (*CONS32_GFX2_FRAME_PUBLISHED != published) {
            return frame;
        }
    }
    return 0;
}

/* ENABLE after boot, beside the sequencer's bit, and PENDING bit 10 clear after a publication
 * nobody waits for. */
bool test_graphics_enable_mask(void)
{
    uint32_t enable = *CONS32_IRQ_ENABLE & ~ENABLE_SEQ;

    if (!gfx_device_v2) {
        return enable == ENABLE_V1;
    }
    uint32_t published = *CONS32_GFX2_FRAME_PUBLISHED;
    bool ok = enable == ENABLE_V2 && gfx2_fill_commit(CONS32_GFX2_ONCE);

    return ok && frame_published(published) != 0 && publishing_clear();
}

static void publication_waiter(void)
{
    waiter_result = GraphicsWait(wait_for);
    waiter_frame = *CONS32_VIDEO_FRAME;
    waiter_done = true;
    TaskExit(0);
}

static int32_t spawn_waiter(void)
{
    wait_for = *CONS32_GFX2_FRAME_PUBLISHED;
    waiter_done = false;
    int32_t id = TaskSpawnFn(&publication_waiter, "gwaiter", TASK_BACKGROUND, 1);
    for (uint32_t i = 0; id > 0 && i < 6 && !graphics_waiting(task_get((uint32_t)id)); i++) {
        TaskSleep(1);
    }
    return id;
}

/* A waiter sleeps through the frame's start and the two blanks before its publication, and
 * returns p + 1 in the interrupt of the publishing blank, after which bit 10 is clear. */
bool test_graphics_wait_publication(void)
{
    if (!gfx_device_v2) {
        return true;
    }
    int32_t id = spawn_waiter();
    if (id <= 0 || !graphics_waiting(task_get((uint32_t)id)) ||
        !gfx2_fill_commit(CONS32_GFX2_ONCE)) {
        return false;
    }
    uint32_t asleep = 0;
    uint32_t frame = 0;
    for (uint32_t i = 0; i < PUBLISH_FRAMES && frame == 0; i++) {
        uint32_t now = WaitFrame();

        if (*CONS32_GFX2_FRAME_PUBLISHED != wait_for) {
            frame = now;
        } else if (graphics_waiting(task_get((uint32_t)id)) && !waiter_done) {
            asleep++;
        }
    }
    bool clear = publishing_clear();
    WaitFrame(); /* the waiter, readied at the publishing blank, runs meanwhile */
    if (!waiter_done) {
        TaskKill(id); /* a lost wake fails the test instead of hanging the suite */
    }
    return TaskWait(id) == 0 && frame != 0 && asleep >= 3 && clear &&
           waiter_result == wait_for + 1u && waiter_frame == frame;
}

/* A publication before the call: at once with p + 1. With interrupts off: at once, unchanged. */
bool test_graphics_wait_no_lost_wake(void)
{
    if (!gfx_device_v2) {
        return true;
    }
    uint32_t published = *CONS32_GFX2_FRAME_PUBLISHED;
    if (!gfx2_fill_commit(CONS32_GFX2_ONCE) || frame_published(published) == 0) {
        return false;
    }
    uint32_t frame = *CONS32_VIDEO_FRAME;
    bool late = GraphicsWait(published) == published + 1u;
    ProgramLock();
    bool off = GraphicsWait(published + 1u) == published + 1u;
    ProgramUnlock();
    return late && off && *CONS32_VIDEO_FRAME == frame;
}

/* On a V1 machine GraphicsWait is WaitFrame and returns 0. */
bool test_graphics_wait_v1(void)
{
    if (gfx_device_v2) {
        return true;
    }
    uint32_t frame = *CONS32_VIDEO_FRAME;

    return GraphicsWait(0) == 0 && *CONS32_VIDEO_FRAME != frame;
}

/* A waiter killed in its sleep leaves the list, and the next publication readies nobody. */
bool test_graphics_wait_killed(void)
{
    if (!gfx_device_v2) {
        return true;
    }
    int32_t id = spawn_waiter();
    if (id <= 0 || !graphics_waiting(task_get((uint32_t)id))) {
        return false;
    }
    Task *task = task_get((uint32_t)id);
    bool ended = TaskKill(id) == 0 && TaskWait(id) == -1 && !graphics_waiting(task);
    uint32_t published = *CONS32_GFX2_FRAME_PUBLISHED;
    bool ran = gfx2_fill_commit(CONS32_GFX2_ONCE) && frame_published(published) != 0;

    return ended && ran && !waiter_done && publishing_clear() && event_lists_sound();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
