/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "graphics_lend.h"

#include "block.h"
#include "console_switch.h"
#include "gfx_device.h"
#include "seq_internal.h"
#include "vcon.h"

/* Graphics ownership (spec/abi/kernel-v1.md#graphics-device-ownership): one owner task, the
 * display it found, and the release of task end. A lent screen's borrower (graphics_lend.c) is
 * the owner while it borrows. */

static Task *owner;
static GraphicsDisplay saved; /* the display before the first owner took it: the console's */

Task *graphics_owner(void)
{
    return owner;
}

/* Every change of owner raises the epoch in the same span (kernel v9 §The epoch). */
void graphics_set_owner(Task *task)
{
    if (owner != task) {
        graphics_epoch_bump();
    }
    owner = task;
    scene_lease_follow(task);
}

/* Nobody owns, with no rise: a V2 borrower's return, whose rise comes when HOLD makes the lender
 * the owner (kernel v9 §A borrower's return). */
void graphics_owner_clear(void)
{
    owner = NULL;
}

const GraphicsDisplay *graphics_console_display(void)
{
    return &saved;
}

void graphics_capture(GraphicsDisplay *d)
{
    d->mode = *CONS32_MODE;
    d->raster = *CONS32_VIDEO_RASTER;
    d->present_control = *CONS32_PRESENT_CONTROL;
    d->present_origin = *CONS32_PRESENT_ORIGIN;
    d->clip_origin = *CONS32_PRESENT_CLIP_ORIGIN;
    d->clip_size = *CONS32_PRESENT_CLIP_SIZE;
    d->key = *CONS32_PRESENT_KEY;
}

int32_t GraphicsAcquire(void)
{
    Task *current;
    int32_t result = 0;

    kernel_lock();
    current = sched_current();
    if (current->entry->id == 0) {
        result = KERR_INVALID;
    } else if (owner == NULL && lend_handover_pending()) {
        result = KERR_BUSY; /* a V2 borrower's return is under way (ruling E5) */
    } else if (owner == NULL) {
#if __CONS32_PROFILE__
        if (seq_graphics_draining()) {
            kernel_unlock();
            return KERR_BUSY;
        }
#endif
        /* Text rendering relinquishes the current row before graphics can change mode. */
#if __CONS32_PROFILE__
        vcon_seq_cancel();
#endif
        graphics_capture(&saved);
        owner = current;
        graphics_epoch_bump(); /* a first claim */
    } else if (owner != current) {
        result = lend_borrow(current);
    }
    kernel_unlock();
    return result;
}

/* Writes raster palette entry index, 0 to 255, with rgb, at most FFFFFF
 * (spec/abi/kernel-v6.md#paletteset). Entries 16 to 255 are shared by every pane and any task
 * may set them; 0 to 15 are the theme's, which only the graphics owner may set. While a text
 * console is shown over the owner's display, the owner's theme entries go to the kept display
 * (console_switch.c). Returns 0, -4 for an index or rgb out of range, or -1. */
int32_t PaletteSet(int32_t index, uint32_t rgb)
{
    int32_t result = 0;

    if (index < 0 || index > 255 || rgb > 0xFFFFFFu) {
        return KERR_INVALID;
    }
    kernel_lock();
    if (index < 16 && owner != sched_current()) {
        result = KERR_NOT_FOUND;
    } else if (!console_switch_palette(index, rgb)) {
        CONS32_PALETTE[index] = rgb;
    }
    kernel_unlock();
    return result;
}

#if __CONS32_PROFILE__
bool graphics_owned(const Task *task)
{
    return owner == task;
}

bool graphics_claimed(void)
{
    return owner != NULL;
}
#endif

/* The reset region table (peripherals v11): region 0 the 1024 × 768 identity, the rest off. The
 * table's 64 words are on the device path, where a loop of single stores costs several times as
 * much as one FILLW with interrupts off (the steps of a borrow, a hold and a resume reset it). */
void graphics_reset_regions(void)
{
    volatile uint32_t *table = CONS32_REGION(0, 0);
    uint32_t words = 4u * CONS32_REGION_COUNT;
    uint32_t left = kernel_fill_words(table, 0, words);

    for (uint32_t i = words - left; i < words; i++) {
        table[i] = 0;
    }
    *CONS32_REGION(0, 1) = CONS32_PACK_XY(1024, 768);
}

/* The release toward display d, whose registers both devices keep. Uses no guest-owned data. */
void graphics_release(const GraphicsDisplay *d)
{
#if __CONS32_PROFILE__
    vcon_seq_cancel();
#endif
    gfx_device_release();
    *CONS32_PRESENT_CONTROL = d->present_control;
    *CONS32_PRESENT_ORIGIN = d->present_origin;
    *CONS32_PRESENT_CLIP_ORIGIN = d->clip_origin;
    *CONS32_PRESENT_CLIP_SIZE = d->clip_size;
    *CONS32_PRESENT_KEY = d->key;
    *CONS32_GLYPH_CONTROL = 0; /* the next owner finds the plane off; the map keeps its bytes */
    graphics_reset_regions();
    *CONS32_MODE = d->mode;
    *CONS32_VIDEO_RASTER = d->raster;
}

/* Task release holds the kernel lock. A scene lease the task holds or gave returns
 * (scene_lease.c). A borrower's end gives the screen back to its lender (graphics_lend.c); any
 * other owner's restores the console's display. */
void graphics_task_end(Task *task)
{
    scene_lease_drop(task);
    lend_task_end(task);
    graphics_restores_end(task);
    if (owner != task) {
        return;
    }
    console_switch_end();
    if (lend_borrowing(task)) {
        GraphicsHold *h = hold_of(task);

        if (gfx_device_v2 && h != NULL && h->begun && h->state == HOLD_SAVING) {
            lend_hold_orphaned(); /* HOLD finishes the hold and gives the lender the screen */
            return;
        }

        lend_return(task, LEND_RETURNED | (h != NULL && h->no_space ? LEND_NO_SPACE : 0u));
        return;
    }
    graphics_release(&saved);
    owner = NULL;
    graphics_epoch_bump(); /* an owner's end with no lender */
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
