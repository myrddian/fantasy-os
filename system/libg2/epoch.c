/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"
#include "atlas.h"

/* g2_restore (spec/abi/libg2-v1.md#holds-and-the-epoch): the session acknowledges LOST and is
 * put back on the device. It tests no epoch at its start, since LOST is what it serves, but reads
 * the epoch once while it owns the screen and makes every span test that one, so a handover
 * during it makes the next call CONFLICT and then LOST, and the program restores again. */

/* RASTER, MODE and the presentation and glyph words the session last set (design ruling V11);
 * the region table is the kernel's reset one, and the program sends its regions again. The
 * caller holds a guarded span. */
static void display_again(void)
{
    *CONS32_VIDEO_RASTER = g2_state.raster;
    *CONS32_MODE = g2_state.display_mode;
    *CONS32_PRESENT_CONTROL = g2_state.present[0];
    *CONS32_PRESENT_ORIGIN = g2_state.present[1];
    *CONS32_PRESENT_CLIP_ORIGIN = g2_state.present[2];
    *CONS32_PRESENT_CLIP_SIZE = g2_state.present[3];
    *CONS32_PRESENT_KEY = g2_state.present[4];
    *CONS32_GLYPH_FONT = g2_state.glyph[1];
    *CONS32_GLYPH_ORIGIN = g2_state.glyph[2];
    *CONS32_GLYPH_CONTROL = g2_state.glyph[0];
}

/* GRAPHICS_RELEASE and the wait for IDLE, the display words and the bind frame's working set,
 * which is committed and waited to its publication, each span testing the epoch just read. */
static Cons32DeviceStatus rebind(void)
{
    Cons32DeviceStatus status;
    uint32_t stamp;
    uint32_t enabled = g2_guard_begin(&status);

    if (status == CONS32_DEVICE_OK) {
        *CONS32_GRAPHICS_RELEASE = 1;
    }
    g2_guard_end(enabled);
    if (status == CONS32_DEVICE_OK) {
        status = gfx2_idle();
    }
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    enabled = g2_guard_begin(&status);
    if (status == CONS32_DEVICE_OK) {
        display_again();
        g2_bind_frame();
        g2_shadow_reset();
        g2_state.raw = false;
        g2_state.free_running = false;
    }
    g2_guard_end(enabled);
    if (status == CONS32_DEVICE_OK) {
        status = g2_commit(GFX2_PART_OWNER, 0, &stamp);
    }
    return status == CONS32_DEVICE_OK ? g2_wait_published(stamp) : status;
}

/* INVALID without the caller's session, BUSY with interrupts off, CONFLICT while another task
 * has the screen. Every asset is marked lost and every text command changed (the atlas
 * generation rises) first, so nothing stale survives a restore that fails. The spans test the
 * epoch read here, and only a restore that succeeds records it: after a failure the session
 * reports LOST again, and the program restores again. */
Cons32DeviceStatus g2_restore(void)
{
    Cons32DeviceStatus status = g2_owned();

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (__builtin_rdctx(7) == 0) {
        return CONS32_DEVICE_BUSY;
    }
    uint32_t enabled = g2_guard_owned(&status);
    uint32_t epoch = g2_epoch_now();
    g2_guard_end(enabled);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    uint32_t before = g2_state.epoch;
    g2_assets_lose();
    g2_atlas_changed();
    g2_state.epoch = epoch;
    gfx2_state.settling = false;
    status = rebind();
    if (status != CONS32_DEVICE_OK) {
        g2_state.epoch = before;
    }
    return status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
