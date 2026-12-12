/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "graphics_lend.h"

#include "console_switch.h"
#include "gfx_device.h"
#include "input.h"
#include "seq_internal.h"
#include "vcon.h"

/* Lending the screen (spec/abi/kernel-v6.md#lending-the-screen, ADR 0028 §3 and Amendment 1).
 * The graphics owner that has GraphicsLend(1) set lets one other task's GraphicsAcquire borrow
 * the screen: the borrower becomes the owner and its console is shown, and the lender gets a
 * type-9 event. When the borrower ends, or the hold key holds it (graphics_hold.c), the lender's
 * seven display registers come back and it is the owner again. A lender that ends while lent
 * leaves the borrower the owner until it ends, and then nobody owns. Called with the lock held. */

static Task *lending;        /* the owner that has GraphicsLend(1) set, or NULL */
static Task *borrower;       /* the task borrowing the screen now, or NULL */
static Task *borrow_lender;  /* whom it borrows from, NULL once that task has ended */
static GraphicsDisplay lent; /* the lender's display registers when it lent */
static bool settling;        /* the borrow has not yet given the borrower its start */
static bool return_pending;  /* V2: a borrower ended, and HOLD has yet to bind its lender */
static Task *returning;      /* that lender, NULL once it has ended */
static uint32_t return_event;
static uint32_t return_task; /* the ended borrower's id, for the event */
static bool orphaned;        /* V2: a hold's borrower ended while HOLD had the device */

/* Lets the caller's screen be borrowed while on is 1, and stops that for 0. Lending starts the
 * save task (graphics_worker.c). Returns 0, -4 for another on, -1 unless the caller owns graphics
 * and is no borrower, or -7 when no task slot is free for the save task. */
int32_t GraphicsLend(int32_t on)
{
    Task *current;
    int32_t result = 0;

    if (on != 0 && on != 1) {
        return KERR_INVALID;
    }
    kernel_lock();
    current = sched_current();
    if (graphics_owner() != current || current == borrower) {
        result = KERR_NOT_FOUND;
    } else if (on != 0) {
        Task *before = lending;

        lending = current; /* first, so the save task finds a lent screen when it starts */
        result = hold_worker_start();
        lending = result == 0 ? current : before;
    } else {
        lending = NULL;
        hold_worker_wake(); /* so it ends if nothing else needs it */
    }
    kernel_unlock();
    return result;
}

/* Whether the save task is still needed: a screen is lent or borrowed, or a borrower is held,
 * whose resume lends the screen again whatever GraphicsLend has said since. */
bool lend_active(void)
{
    return lending != NULL || borrower != NULL || return_pending || orphaned || hold_live();
}

/* Queues the type-9 event, subtype and flags in event, with task's id, for the lender. */
static void post_id(Task *lender, uint32_t event, uint32_t id)
{
    input_console_post(lender->vcon->id,
                       (INPUT_EVENT_GRAPHICS << INPUT_EVENT_TYPE_SHIFT) | (id << 8) | event);
}

static void post(Task *lender, uint32_t event, const Task *task)
{
    post_id(lender, event, task->entry->id);
}

/* The borrower's start (ADR 0028 A3): the reset region table, the glyph plane off, and the
 * device's own start (gfx_device_start). */
static void start_borrower(void)
{
    graphics_reset_regions();
    *CONS32_GLYPH_CONTROL = 0;
    gfx_device_start();
}

/* GraphicsAcquire by task while another task owns graphics: 0 when the owner lends, or -6.
 * It is -6, changing nothing, while a graphics sequencer job drains, while a GraphicsResume
 * restores a held borrower, or while another borrow is under way. Otherwise the borrow is
 * reserved for task, the lender's graphics sequencer jobs end, as its claim does, and the borrow
 * sleeps until they have drained. A lender that ends during that sleep takes the reservation with
 * it, since by then another task may own the screen: -6, and the caller's next GraphicsAcquire
 * finds what is true then. GRAPHICS_RELEASE then cancels the lender's Blitter queue,
 * Copper lists, buffered modes and flips, and the borrow sleeps until the Blitter is idle before
 * it gives the borrower its start. On a V2 machine (kernel v9 §Borrowing) the release writes no
 * Blitter register, the borrow waits for a quiet device and zeroes the working set instead, and
 * the start resets the regions and the glyph plane only. Until then the hold key leaves the
 * borrow alone, so the borrow opens an interrupt window (kernel_window) between its steps, each
 * under 4,000 clocks. */
int32_t lend_borrow(Task *task)
{
    Task *from = graphics_owner();

    if (from == NULL || from != lending || borrower != NULL || hold_restoring() ||
        seq_graphics_draining()) {
        return KERR_BUSY;
    }
    if (!console_switch_leave()) {
        return KERR_BUSY; /* the lender's display would not come back: nothing has changed */
    }
    borrower = task;
    borrow_lender = from;
    settling = true;
    scene_lease_drop(from); /* the borrower gets the whole device, the scene engine too */
    seq_task_hold(from, SEQ_AUTH_GRAPHICS);
    kernel_window(); /* settling: the keys and the hold key leave the borrow alone */
    gfx_device_wait_drained(); /* sleeps with the lock held, as any kernel wait */
    if (graphics_owner() != from) {
        borrower = NULL; /* the lender ended meanwhile, and its end released the screen */
        borrow_lender = NULL;
        settling = false;
        hold_worker_wake();
        return KERR_BUSY;
    }
    graphics_capture(&lent);
    vcon_seq_cancel();
    gfx_device_release();
    graphics_set_owner(task); /* the epoch rises in the release's span (ruling E4) */
    kernel_window();
    if (gfx_device_v2) {
        gfx_device_settle_on(); /* kernel v9 §Borrowing, step 4 */
        gfx_device_zero_set();
    } else {
        BlitWait();
    }
    start_borrower();
    kernel_window();
    settling = false;
    vcon_show(task->vcon);
    if (borrow_lender != NULL) {
        post(borrow_lender, LEND_LENT, task);
    }
    return 0;
}

bool lend_settling(void)
{
    return settling;
}

bool lend_borrowing(const Task *task)
{
    return task != NULL && borrower == task;
}

Task *lend_borrower(void)
{
    return borrower;
}

Task *lend_lender(void)
{
    return borrow_lender;
}

/* Kernel v9 on a V2 machine with the lender alive. A held borrower's lender has had HOLD's bind
 * frame (graphics_hold.c): step 9 is left, the lender the owner. An ending borrower writes the
 * release of task end, leaves the screen to nobody and asks HOLD for the rest, since a dying task
 * cannot wait for a frame (§A borrower's return). */
static void lend_return_v2(Task *task, uint32_t event, Task *to)
{
    borrower = NULL;
    borrow_lender = NULL;
    settling = false;
    if ((event & 0xFFu) == LEND_HELD) {
        graphics_set_owner(to);
        hold_worker_wake();
        vcon_show(to->vcon);
        post(to, event, task);
        return;
    }
    vcon_seq_cancel();
    gfx_device_release();
    *CONS32_GLYPH_CONTROL = 0;
    graphics_reset_regions();
    graphics_owner_clear();
    return_pending = true;
    returning = to;
    return_event = event;
    return_task = task->entry->id;
    hold_worker_wake();
}

bool lend_return_pending(void)
{
    return return_pending;
}

bool lend_handover_pending(void)
{
    return return_pending || orphaned;
}

/* The borrower of a V2 hold that has begun ends: the screen goes to nobody, with no rise, and
 * HOLD, which owns the device until its hold ends, gives it to the lender (lend_hold_abandoned). */
void lend_hold_orphaned(void)
{
    graphics_owner_clear();
    orphaned = true;
}

/* The end of a V2 hold whose borrower ended: HOLD has bound the lender's display, so the lender
 * owns, with its console shown and 0900xx02 (kernel v9 §The hold). A lender that ended too leaves
 * the console's display and nobody owning, with the epoch raised once. */
void lend_hold_abandoned(uint32_t borrower_id)
{
    Task *to = borrow_lender;

    orphaned = false;
    borrower = NULL;
    borrow_lender = NULL;
    settling = false;
    hold_worker_wake();
    if (to == NULL) {
        graphics_release(graphics_console_display());
        graphics_epoch_bump();
        vcon_repaint();
        return;
    }
    graphics_set_owner(to);
    vcon_show(to->vcon);
    post_id(to, LEND_HELD, borrower_id);
}

uint32_t lend_lent_raster(void)
{
    return lent.raster;
}

/* HOLD's part of a V2 return, without the lock: a quiet device, the working set zero, the
 * lender's seven registers and the borrower's start, the bind frame for the lender's RASTER,
 * then the lender the owner, its console shown and the returned event. A lender that ended
 * meanwhile leaves the screen to nobody, with the epoch raised once. */
void lend_return_finish(void)
{
    gfx_device_settle_on();
    gfx_device_zero_set();
    kernel_lock();
    bool alive = returning != NULL;
    if (alive) {
        graphics_release(&lent);
    }
    kernel_unlock();
    if (alive) {
        (void)kernel_bind_frame(lent.raster); /* a fixed, valid frame: never refused */
    }
    kernel_lock();
    Task *to = returning;
    return_pending = false;
    returning = NULL;
    if (to == NULL) {
        graphics_release(graphics_console_display());
        graphics_epoch_bump();
        vcon_repaint();
    } else {
        graphics_set_owner(to);
        vcon_show(to->vcon);
        post_id(to, return_event, return_task);
    }
    kernel_unlock();
}

/* The screen goes back from task, which ends or is held, with event LEND_RETURNED or LEND_HELD
 * and its flags: the release restores the lender's display, the lender owns graphics again and
 * its console is shown. With the lender gone the console's display comes back and nobody owns. */
void lend_return(Task *task, uint32_t event)
{
    Task *to = borrow_lender;

    if (gfx_device_v2 && to != NULL) {
        lend_return_v2(task, event, to);
        return;
    }
    graphics_release(to != NULL ? &lent : graphics_console_display());
    borrower = NULL;
    borrow_lender = NULL;
    settling = false;
    graphics_set_owner(to);
    hold_worker_wake();
    if (to == NULL) {
        vcon_repaint();
        return;
    }
    vcon_show(to->vcon);
    post(to, event, task);
}

/* GraphicsResume's steps (graphics_hold.c): it keeps the lender's display, gives it back if the
 * held task ends meanwhile, and lends the screen to task again, with a lent event. */
void lend_capture(void)
{
    graphics_capture(&lent);
}

void lend_restore_lender(void)
{
    graphics_release(&lent);
}

void lend_again(Task *task, Task *lender)
{
    borrower = task;
    borrow_lender = lender;
    graphics_set_owner(task);
    vcon_show(task->vcon);
    post(lender, LEND_LENT, task);
}

/* An ending task stops lending, and a lender's end leaves its borrower the screen. The holds
 * (graphics_hold.c) whose borrower or lender it is follow. */
void lend_task_end(Task *task)
{
    if (lending == task) {
        lending = NULL;
    }
    if (borrow_lender == task) {
        borrow_lender = NULL;
    }
    if (returning == task) {
        returning = NULL; /* HOLD's return then leaves the screen to nobody */
    }
    if (borrower == task && graphics_owner() != task) {
        borrower = NULL; /* it ended while its borrow waited for the lender's jobs to drain */
        borrow_lender = NULL;
        settling = false;
    }
    hold_task_end(task);
    hold_worker_wake();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
