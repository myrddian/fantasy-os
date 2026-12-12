/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* The drawing calls of the V2 driver as operations (spec/abi/libgfx-v3.md, ruling G13). A call
 * is recorded at once when the batch can take it. When the batch must wait for an earlier frame
 * it becomes a GFX_DRAW2 operation, whose steps try again and never sleep: gfx_step for a _begin
 * form, and gfx_run for a synchronous call, which sleeps a frame between two steps and, with
 * interrupts off, gives up with CONS32_DEVICE_BUSY while nothing is recorded. The call is
 * job.phase, and it keeps its arguments in the job. */

/* A step that finds the batch busy asks for another. A cancelled operation ends: what a long
 * line had recorded stays drawn, as the pixels of a cancelled V1 line do. */
Cons32DeviceStatus gfx2_draw_step(void)
{
    const GfxJob *job = &gfx_state.job;
    Cons32DeviceStatus status;

    if (job->cancel) {
        return CONS32_DEVICE_OK;
    }
    switch (job->phase) {
    case GFX_LINE:
        status = gfx2_line_step();
        break;
    case GFX_BLIT:
        status = gfx2_blit_step();
        break;
    default:
        status = gfx2_raster_step();
        break;
    }
    return status == CONS32_DEVICE_BUSY ? gfx_waiting(GFX2_WAIT_HINT()) : status;
}

/* The first step of the call that the caller set up in the job. One that ends at once leaves no
 * operation behind. */
Cons32DeviceStatus gfx2_draw_start(void)
{
    Cons32DeviceStatus status = gfx2_draw_step();

    if (status != CONS32_DEVICE_PENDING) {
        gfx_state.job.kind = GFX_NONE;
    }
    return status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
