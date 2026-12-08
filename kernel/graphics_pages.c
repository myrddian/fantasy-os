/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "graphics_lend.h"

/* The 1024 x 768 pages of a hold's save (spec/abi/kernel-v6.md#the-save-list). A borrower in
 * direct mode has written the direct store, which the CPU window maps once the release has ended
 * buffering, so that one page is saved. A buffered borrower owns both private pages, of which the
 * CPU window maps only the draw page (peripherals v5, buffered rasters): the save turns buffering
 * back on, copies the draw page, flips, and copies the page that was in front. The restore writes
 * the front page's bytes into the draw page, flips, and writes the draw page's, so the program
 * finds what it drew in front and in its draw page again, whichever physical page each is. Every
 * register write first checks, under the lock, that the borrower has not ended, since its end
 * gives the display back to the lender. */

#define PAGE_WORDS (1024u * 768u / 4u)
#define PAGE_FRAMES 8u /* frames a buffered mode or a flip is waited for */

static volatile uint32_t *const window = (volatile uint32_t *)CONS32_HIRES_FRAMEBUFFER;

static bool buffering_active(void)
{
    return (*CONS32_RASTER_BUFFER_STATUS & CONS32_BUFFER_1024) != 0;
}

/* Writes value to reg unless h is abandoned. */
static bool write_live(GraphicsHold *h, volatile uint32_t *reg, uint32_t value)
{
    bool live;

    kernel_lock();
    live = !h->abandoned;
    if (live) {
        *reg = value;
    }
    kernel_unlock();
    return live;
}

/* Turns 1024 x 768 buffering on and waits, a frame at a time, until it is active. One that
 * never becomes active would leave the window on the direct store, so its page counts as lost. */
static bool buffer_on(GraphicsHold *h)
{
    if (!write_live(h, CONS32_RASTER_BUFFER_CONTROL, CONS32_BUFFER_1024)) {
        return false;
    }
    for (uint32_t frames = 0; frames < PAGE_FRAMES && !buffering_active(); frames++) {
        WaitFrame();
    }
    if (!buffering_active()) {
        h->refused += PAGE_WORDS;
    }
    return true;
}

/* Flips the 1024 x 768 pages and waits until the flip is published. */
static bool flip(GraphicsHold *h)
{
    uint32_t flips = *CONS32_RASTER_FLIPS_1024;

    if (!write_live(h, CONS32_RASTER_FLIP, CONS32_BUFFER_1024)) {
        return false;
    }
    for (uint32_t frames = 0; frames < PAGE_FRAMES; frames++) {
        if (*CONS32_RASTER_FLIPS_1024 != flips) {
            return true;
        }
        WaitFrame();
    }
    if (*CONS32_RASTER_FLIPS_1024 == flips) {
        h->refused += PAGE_WORDS; /* the other page was never reached */
    }
    return true;
}

/* Called without the lock, after the memories. */
bool save_pages(GraphicsHold *h)
{
    volatile uint32_t *draw = save_run(h, HOLD_MEMORIES);
    volatile uint32_t *front = save_run(h, HOLD_MEMORIES + 1u);

    if (!h->buffered) {
        return save_copy(draw, window, PAGE_WORDS, h);
    }
    return buffer_on(h) && save_copy(draw, window, PAGE_WORDS, h) && flip(h) &&
           save_copy(front, window, PAGE_WORDS, h);
}

bool restore_pages(GraphicsHold *h)
{
    volatile uint32_t *draw = save_run(h, HOLD_MEMORIES);
    volatile uint32_t *front = save_run(h, HOLD_MEMORIES + 1u);

    if (!h->buffered) {
        return save_copy(window, draw, PAGE_WORDS, h);
    }
    return buffer_on(h) && save_copy(window, front, PAGE_WORDS, h) && flip(h) &&
           save_copy(window, draw, PAGE_WORDS, h);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
