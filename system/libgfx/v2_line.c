/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* Lines under the V2 driver (spec/abi/libgfx-v3.md#the-calls-under-the-v2-driver): one LINE
 * transfer on the window surface of the session clip, which the device clips as V1 clips to the
 * clip. Its coordinates are window-relative. A line with an end point that leaves the signed
 * 16-bit range there cannot be a LINE: the driver steps it under the v11 rule, as V1 steps a line
 * on the CPU, and records one FILL for each run of pixels the clip keeps
 * (libgfx-v3-frames.md#building-the-owner-part). */

#define LINE_STEPS 4096u /* the stepper's steps in one step of the operation */

static bool fits_half(int32_t value)
{
    return value >= -32768 && value <= 32767;
}

static bool window_line(const GfxBox *ends, const GfxBox *clip)
{
    return fits_half(ends->left - clip->left) && fits_half(ends->top - clip->top) &&
           fits_half(ends->right - clip->left) && fits_half(ends->bottom - clip->top);
}

static Cons32DeviceStatus line_transfer(const GfxJob *job)
{
    const GfxBox *clip = &gfx_state.clip;
    const GfxBox *ends = &job->original;
    GfxSurface window = gfx2_window_surface(clip);
    Gfx2Transfer line = {GFX2_OP_LINE, 0, 0, 0,
                         CONS32_PACK_XY(ends->left - clip->left, ends->top - clip->top), 0,
                         job->color, gfx_state.logic,
                         CONS32_PACK_XY(ends->right - clip->left, ends->bottom - clip->top)};

    return gfx2_record_on(&line, NULL, &window, false);
}

/* Records the run gathered in job->bounds, if there is one. Busy leaves it for the next step. */
static Cons32DeviceStatus run_record(GfxJob *job)
{
    const GfxBox *run = &job->bounds;
    Gfx2Transfer fill = {GFX2_OP_FILL, 0, GFX2_SLOT_RASTER, 0,
                         CONS32_PACK_XY(run->left, run->top),
                         CONS32_PACK_XY(run->right - run->left, run->bottom - run->top),
                         job->color, gfx_state.logic, 0};

    if (gfx_empty(run)) {
        return CONS32_DEVICE_OK;
    }
    Cons32DeviceStatus status = gfx2_reserve(1, gfx2_charge(&fill), false);
    if (status == CONS32_DEVICE_OK) {
        gfx2_append(&fill);
        job->bounds = gfx_box(0, 0, 0, 0);
        job->admitted = true; /* part of the line is recorded: the call can no longer be busy */
    }
    return status;
}

/* A pixel joins the run when it continues its row, for a line that is wider than tall, or its
 * column. */
static bool run_joins(const GfxJob *job, int32_t x, int32_t y)
{
    const GfxBox *run = &job->bounds;

    return !gfx_empty(run) && (job->y_major ? x == run->left : y == run->top);
}

static void run_add(GfxBox *run, int32_t x, int32_t y)
{
    if (gfx_empty(run)) {
        *run = gfx_box(x, y, 1, 1);
        return;
    }
    run->left = x < run->left ? x : run->left;
    run->top = y < run->top ? y : run->top;
    run->right = x >= run->right ? x + 1 : run->right;
    run->bottom = y >= run->bottom ? y + 1 : run->bottom;
}

/* Up to LINE_STEPS pixels of the stepper. The pixel at (job->x, job->y) is taken only once the
 * run before it is recorded, so a busy batch repeats nothing. */
static Cons32DeviceStatus line_runs(GfxJob *job)
{
    const GfxBox *clip = &gfx_state.clip;

    for (uint32_t n = 0; n < LINE_STEPS && job->length != 0; n++) {
        int32_t x = job->x;
        int32_t y = job->y;
        bool inside = x >= clip->left && x < clip->right && y >= clip->top && y < clip->bottom;
        if (!(inside && run_joins(job, x, y))) {
            Cons32DeviceStatus status = run_record(job);
            if (status != CONS32_DEVICE_OK) {
                return status;
            }
        }
        if (inside) {
            run_add(&job->bounds, x, y);
        }
        if (--job->length != 0) {
            gfx_line_advance(job);
        }
    }
    return job->length != 0 ? CONS32_DEVICE_PENDING : run_record(job);
}

Cons32DeviceStatus gfx2_line_step(void)
{
    GfxJob *job = &gfx_state.job;

    return window_line(&job->original, &gfx_state.clip) ? line_transfer(job) : line_runs(job);
}

/* gfx_line_begin after its shared checks. The job keeps the end points and the stepper's state. */
Cons32DeviceStatus gfx2_line_begin(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t color)
{
    if (gfx_empty(&gfx_state.clip)) {
        return CONS32_DEVICE_OK;
    }
    gfx_job_begin(GFX_DRAW2);
    gfx_line_setup(&gfx_state.job, x0, y0, x1, y1, color);
    gfx_state.job.phase = GFX_LINE;
    return gfx2_draw_start();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
