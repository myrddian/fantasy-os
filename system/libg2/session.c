/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"
#include "atlas.h"

/* Sessions (spec/abi/libg2-v1.md#sessions). One session for each program: the graphics claim
 * that the open takes is the task's until it ends, so a second open is BUSY even after a close,
 * as it is for a task that GraphicsOwned reports as the owner. Every device write is in a
 * guarded span. */

G2State g2_state;

static void display_save(void)
{
    g2_state.saved[0] = *CONS32_MODE;
    g2_state.saved[1] = *CONS32_VIDEO_RASTER;
    g2_state.saved[2] = *CONS32_PRESENT_CONTROL;
    g2_state.saved[3] = *CONS32_PRESENT_ORIGIN;
    g2_state.saved[4] = *CONS32_PRESENT_CLIP_ORIGIN;
    g2_state.saved[5] = *CONS32_PRESENT_CLIP_SIZE;
    g2_state.saved[6] = *CONS32_PRESENT_KEY;
}

/* The presentation and glyph words as the open leaves them, kept for g2_restore. */
static void display_keep(void)
{
    g2_state.present[0] = 0;
    for (uint32_t i = 1; i < G2_PRESENT_WORDS; i++) {
        g2_state.present[i] = g2_state.saved[2u + i];
    }
    g2_state.glyph[0] = 0;
    g2_state.glyph[1] = *CONS32_GLYPH_FONT;
    g2_state.glyph[2] = *CONS32_GLYPH_ORIGIN;
}

/* The region table reset, a guarded span for each 16 words: at the close one that tests
 * ownership alone, at the open one that tests the session's epoch too. */
static Cons32DeviceStatus regions_reset(bool closing)
{
    Cons32DeviceStatus status = CONS32_DEVICE_OK;

    for (uint32_t group = 0; group < G2_REGION_GROUPS && status == CONS32_DEVICE_OK; group++) {
        uint32_t enabled = closing ? g2_guard_owned(&status) : g2_guard_begin(&status);
        if (status == CONS32_DEVICE_OK) {
            g2_regions_reset(group);
        }
        g2_guard_end(enabled);
    }
    return status;
}

/* GRAPHICS_RELEASE stops the device and discards a commit that has not started; the glyph plane
 * goes off and the display controls are put back, as LIBGFX v1's close leaves them. The caller
 * holds a guarded span. */
static void display_release(void)
{
    *CONS32_GRAPHICS_RELEASE = 1;
    *CONS32_PRESENT_CONTROL = g2_state.saved[2];
    *CONS32_PRESENT_ORIGIN = g2_state.saved[3];
    *CONS32_PRESENT_CLIP_ORIGIN = g2_state.saved[4];
    *CONS32_PRESENT_CLIP_SIZE = g2_state.saved[5];
    *CONS32_PRESENT_KEY = g2_state.saved[6];
    *CONS32_GLYPH_CONTROL = 0;
    *CONS32_VIDEO_RASTER = g2_state.saved[1];
    *CONS32_MODE = g2_state.saved[0];
}

/* The session ends, and the claim stays the task's. A session that is lent away writes nothing:
 * its claim ends with the task, as LIBGFX v1's does. */
static void session_end(void)
{
    uint32_t enabled;
    Cons32DeviceStatus status;

    /* The regions go first, then the release. A lent session fails these spans and the next one
     * alike. */
    (void)regions_reset(true);
    enabled = g2_guard_owned(&status);
    if (status == CONS32_DEVICE_OK) {
        display_release();
    }
    g2_guard_end(enabled);
    (void)g2_state.graphics_restores(0); /* the claim stays the task's, the declaration not */
    gfx2_state.settling = false;
    g2_state.open = false;
    g2_state.opening = false;
    g2_state.raw = false;
    g2_state.free_running = false;
    g2_atlas_reset(); /* the program's heap given back; the asset heap ends with the session */
}

/* Steps 3 and 4 of the open: release and wait for the frame state IDLE, then RASTER, MODE, the
 * presentation and glyph controls, the region table and the working set of the bind frame,
 * which is committed with ONCE and published. Each span tests against the epoch read right
 * after the claim. */
static Cons32DeviceStatus bind(void)
{
    Cons32DeviceStatus status;
    uint32_t stamp;
    uint32_t enabled = g2_guard_begin(&status);

    if (status == CONS32_DEVICE_OK) {
        display_save();
        *CONS32_GRAPHICS_RELEASE = 1;
    }
    g2_guard_end(enabled);
    if (status == CONS32_DEVICE_OK) {
        status = gfx2_idle();
    }
    if (status == CONS32_DEVICE_OK) {
        status = regions_reset(false);
    }
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    enabled = g2_guard_begin(&status);
    if (status == CONS32_DEVICE_OK) {
        *CONS32_VIDEO_RASTER = g2_state.raster;
        *CONS32_MODE = g2_state.display_mode;
        *CONS32_PRESENT_CONTROL = 0;
        *CONS32_GLYPH_CONTROL = 0;
        display_keep();
        g2_bind_frame();
    }
    g2_guard_end(enabled);
    if (status == CONS32_DEVICE_OK) {
        status = g2_commit(GFX2_PART_OWNER, 0, &stamp);
    }
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    g2_state.opening = false;
    return g2_wait_published(stamp);
}

/* The session's state from the claim on. The kernel's exports are looked up here, with
 * interrupts on, so the spans only call through the pointers. */
static void session_begin(uint32_t mode, uint32_t flags)
{
    g2_state.claimed = true;
    g2_state.open = true;
    g2_state.opening = true;
    g2_state.raw = false;
    g2_state.free_running = false;
    g2_state.owner = TaskId();
    g2_state.mode = mode;
    g2_state.raster = mode == CONS32_G2_1024 ? 1u : 0u;
    g2_state.display_mode = 0;
    if (flags & CONS32_G2_HIDDEN) {
        g2_state.display_mode = 1u;
    } else if (flags & CONS32_G2_TEXT_OVERLAY) {
        g2_state.display_mode = 2u;
    }
    g2_state.epoch = g2_epoch_now();
    g2_assets_reset();
    g2_atlas_reset();
    g2_font_reset();
}

/* Kernel ABI v9's four exports, required since plan Task 14 (ruling N6 ended). */
static bool exports_found(void)
{
    g2_state.graphics_epoch = (G2EpochFn)SymLookup("GraphicsEpoch");
    g2_state.graphics_owned = (G2OwnedFn)SymLookup("GraphicsOwned");
    g2_state.graphics_wait = (G2WaitFn)SymLookup("GraphicsWait");
    g2_state.graphics_restores = (G2RestoresFn)SymLookup("GraphicsRestores");
    return g2_state.graphics_epoch != NULL && g2_state.graphics_owned != NULL &&
           g2_state.graphics_wait != NULL && g2_state.graphics_restores != NULL;
}

/* SYSTEM_FEATURES first: on a V1 machine nothing else is read or written. The display flags
 * select MODE in the 640 mode only, as LIBGFX v1's do. */
Cons32DeviceStatus g2_open(uint32_t mode, uint32_t flags)
{
    if ((*CONS32_SYSTEM_FEATURES & G2_SYSTEM_V2) == 0) {
        return CONS32_DEVICE_FAULT_UNAVAILABLE;
    }
    if (mode > CONS32_G2_640 || flags > CONS32_G2_HIDDEN ||
        (flags != 0 && mode == CONS32_G2_1024)) {
        return CONS32_DEVICE_INVALID;
    }
    if (__builtin_rdctx(7) == 0 || g2_state.claimed) {
        return CONS32_DEVICE_BUSY;
    }
    if (!exports_found()) {
        return CONS32_DEVICE_FAULT_UNAVAILABLE;
    }
    if (g2_state.graphics_owned() == 1) {
        return CONS32_DEVICE_BUSY;
    }
    Cons32DeviceStatus status = GraphicsAcquire();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    (void)g2_state.graphics_restores(1); /* the session handles LOST: a hold keeps it (D3) */
    session_begin(mode, flags);
    status = bind();
    if (status != CONS32_DEVICE_OK) {
        session_end();
    }
    return status;
}

/* A committed frame cannot be cancelled: the close waits for the last one's publication, at
 * most G2_SETTLE_FRAMES blanks, or with interrupts off returns BUSY and closes nothing. */
Cons32DeviceStatus g2_close(void)
{
    if (!g2_state.open || g2_state.owner != TaskId()) {
        return CONS32_DEVICE_INVALID;
    }
    bool sleeps = __builtin_rdctx(7) != 0;

    for (uint32_t blanks = 0; blanks < G2_SETTLE_FRAMES; blanks++) {
        if (g2_owned() != CONS32_DEVICE_OK || gfx2_published(gfx2_state.issued)) {
            break;
        }
        if (!sleeps) {
            return CONS32_DEVICE_BUSY;
        }
        gfx_wait(CONS32_GFX_WAIT_FRAME);
    }
    session_end();
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
