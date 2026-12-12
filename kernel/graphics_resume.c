/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "graphics_lend.h"

#include "console_switch.h"
#include "gfx_device.h"
#include "seq_internal.h"
#include "vcon.h"

#include <cons32_gfx2.h>

/* GraphicsResume (spec/abi/kernel-v6.md#graphicsresume): the lender gives a held borrower back
 * everything the hold saved and lends it the screen again. The copies run in the caller's time,
 * without the lock, in steps with interrupts on, and with device refusals flagged rather than
 * strict, so a refused word is retried instead of trapping the caller. */

/* Checks the call and readies the hardware. Every refusal changes nothing. Then the caller's
 * graphics sequencer jobs end, as a borrow ends them, and save_settle waits for them to drain;
 * its display is kept for the borrower's later return, and the release cancels its Blitter
 * queue, Copper lists and buffered modes. Called with the lock held. */
static int32_t resume_begin(Task *task, GraphicsHold **out)
{
    Task *self = sched_current();
    GraphicsHold *h = hold_of(task);

    if (h == NULL || h->lender != self || h->state == HOLD_RESTORING || h->state == HOLD_ENDING) {
        return KERR_INVALID;
    }
    if (h->state == HOLD_SAVING || graphics_owner() != self || lend_borrower() != NULL ||
        seq_graphics_draining()) {
        return KERR_BUSY;
    }
    if (!console_switch_leave()) {
        return KERR_BUSY; /* the caller's display would not come back: nothing has changed */
    }
    seq_task_hold(self, SEQ_AUTH_GRAPHICS);
    scene_lease_drop(self); /* the restore rewrites the scene its lessee would write */
    h->state = HOLD_RESTORING;
    lend_capture();
    vcon_seq_cancel();
    gfx_device_release();
    *out = h;
    return 0;
}

/* A failure gives the caller its display back. On V2 the working set is zeroed and the epoch rises
 * once, so the caller's library learns that it was (ruling E6), and GFX_CONTROL is left STOP |
 * ONCE, 3, as after every handover, so a LIBGFX session rebinds (kernel v9 §GraphicsResume). */
static void resume_failed(void)
{
    lend_restore_lender();
    if (gfx_device_v2) {
        gfx_device_zero_set();
        *CONS32_GFX2_CONTROL = CONS32_GFX2_STOP | CONS32_GFX2_ONCE;
        graphics_epoch_bump();
    }
}

/* The registers last, then the borrower owns graphics and is shown, and the hold ends: the
 * caller lets its tasks run again (hold_end). A borrower that ended during the copy leaves the
 * lender its display back, the hold ending and the call -4. A copy that lost words leaves the
 * borrower held with its save, the lender its display back and the call -5. Called with the lock
 * held. */
static int32_t resume_finish(GraphicsHold *h)
{
    if (h->abandoned) {
        resume_failed();
        h->state = HOLD_ENDING;
        return KERR_INVALID;
    }
    if (h->refused != 0) {
        resume_failed();
        h->refused = 0;
        h->state = HOLD_HELD;
        return KERR_IO;
    }
    if (!gfx_device_v2) {
        save_restore_registers(h);
    }
    if (h->sound != NULL) {
        sound_resume(h->sound);
    }
    lend_again(h->borrower, sched_current());
    h->state = HOLD_ENDING;
    return 0;
}

/* The resume on a V2 machine (kernel v9 §GraphicsResume), in the caller's time: a quiet device,
 * the working set zero, the borrower's kept registers and its start, entry 0 of both palettes
 * black, the bind frame for the borrower's RASTER, and resume_finish. */
static int32_t resume_v2(GraphicsHold *h)
{
    gfx_device_settle_on();
    gfx_device_zero_set();
    kernel_lock();
    graphics_release(&h->display);
    CONS32_PALETTE[0] = 0;
    CONS32_SCENE_PALETTE[0] = 0;
    kernel_unlock();
    if (!kernel_bind_frame(h->display.raster)) {
        h->refused = 1;
    }
    kernel_lock();
    int32_t result = resume_finish(h);
    kernel_unlock();
    return result;
}

/* Returns 0, -5 when a device refused words of the copy, -4 for a task the caller holds no lent
 * screen for, or -6 while its save still runs, a borrower has the screen or a graphics sequencer
 * job drains. */
int32_t GraphicsResume(int32_t task)
{
    GraphicsHold *h = NULL;
    int32_t result;
    int32_t strict;

    if (task <= 0 || task >= (int32_t)TASK_CAPACITY) {
        return KERR_INVALID;
    }
    kernel_lock();
    result = resume_begin(task_get((uint32_t)task), &h);
    kernel_unlock();
    if (result != 0) {
        return result;
    }
    strict = DeviceFaultStrict(0);
    if (gfx_device_v2) {
        result = resume_v2(h);
    } else {
        save_settle();
        if (save_memories(h, true)) {
            restore_pages(h);
        }
        kernel_lock();
        result = resume_finish(h);
        kernel_unlock();
    }
    if (result != KERR_IO) {
        hold_end(h);
    }
    DeviceFaultStrict((uint32_t)strict);
    return result;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
