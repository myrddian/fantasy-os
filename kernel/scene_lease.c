/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "graphics_lend.h"

#include "seq_internal.h"

/* The scene lease (spec/abi/kernel-v6.md#the-scene-lease, ADR 0028 Amendment 1 A4). The
 * graphics owner lends the scene engine to one other task, so a game can run in a pane while the
 * owner keeps the screen: the lessee writes the scene registers, tile RAM, the maps, the sprite
 * table, the scene palette, the scene Copper banks and SUBMIT, and the owner keeps the raster,
 * the presentation registers that place the scene in its pane, the display Copper, the glyph
 * plane, the regions and the Blitter. Like graphics ownership the lease is cooperative: LIBGFX
 * checks it, and the kernel records it so that the lessee's end returns it. It also returns
 * whenever the owner's authority moves or ends, so the lessor is always the graphics owner. A
 * return writes no register: the owner gets the scene engine as the lessee left it, with the
 * scene it last published still presented. Called with the lock held unless a routine says
 * otherwise. */

static Task *__shared lessee; /* the task the scene engine is leased to; read without the lock */
static Task *lessor; /* the graphics owner that leased it */

static void scene_lease_end(void)
{
    lessee = NULL;
    lessor = NULL;
}

/* A borrow, hold or resume can rewrite the scene. A started prepared job can still write it
 * after this call returns, so the owner must finish or close that job before a handoff. */
static bool lease_busy(void)
{
    if (lessee != NULL || lend_settling() || hold_pending() != NULL || hold_restoring()) {
        return true;
    }
#if __CONS32_PROFILE__
    return seq_prepared_graphics_active();
#else
    return false;
#endif
}

/* Whether id names a task that may hold a lease: a live one, not the idle task or HOLD. */
static Task *lease_task(int32_t id)
{
    if (id <= 0 || id >= (int32_t)TASK_CAPACITY || kernel_task_table[id].state == TASK_FREE ||
        graphics_hold_worker(id)) {
        return NULL;
    }
    return task_get((uint32_t)id);
}

/* Leases the scene engine to task. Returns 0, -1 unless the caller owns graphics, -4 for a free
 * or out-of-range id, the caller itself or the save task HOLD, or -6 while a lease is held or the
 * screen changes hands or a started prepared graphics job is still in flight. */
int32_t SceneLease(int32_t task)
{
    Task *current;
    Task *to;
    int32_t result = 0;

    kernel_lock();
    current = sched_current();
    to = lease_task(task);
    if (graphics_owner() != current) {
        result = KERR_NOT_FOUND;
    } else if (to == NULL || to == current) {
        result = KERR_INVALID;
    } else if (lease_busy()) {
        result = KERR_BUSY;
    } else {
        lessee = to;
        lessor = current;
    }
    kernel_unlock();
    return result;
}

/* Gives the scene engine back from the lessee: 0, or -1 when the caller holds no lease. */
int32_t SceneReturn(void)
{
    int32_t result = KERR_NOT_FOUND;

    kernel_lock();
    if (lessee != NULL && lessee == sched_current()) {
        scene_lease_end();
        result = 0;
    }
    kernel_unlock();
    return result;
}

/* The lessee's task id, or 0. One word read without the lock, so LIBGFX may call it with
 * interrupts off, where its check and its writes cannot be split by a return. */
int32_t SceneLessee(void)
{
    Task *t = lessee;

    return t != NULL ? (int32_t)t->entry->id : 0;
}

/* The lease that task holds or gave ends: at task's end, when its screen is borrowed, when the
 * hold key holds it and when its GraphicsResume starts restoring a borrower. */
void scene_lease_drop(const Task *task)
{
    if (lessee != NULL && (lessee == task || lessor == task)) {
        scene_lease_end();
    }
}

/* graphics_set_owner's check: a lease given by any other task than the new owner ends. */
void scene_lease_follow(const Task *owner)
{
    if (lessor != NULL && lessor != owner) {
        scene_lease_end();
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
