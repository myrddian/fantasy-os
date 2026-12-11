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
 * (libgfx-v3-frames.md#building-the-owner-part). Such a line may take more transfers than the
 * batch has left. Its operation then goes on after the next frame starts. A caller with
 * interrupts off cannot wait for that, so there every run is counted and reserved first, and
 * the line is recorded whole or, busy, not at all (ruling G14).
 *
 * gfx2_line_begin decides once which of the two a line is and keeps the answer in job->index, so
 * a line that the device draws pays for neither the choice a second time nor a read of the
 * interrupt state. */

#define LINE_STEPS 4096u /* the stepper's steps in one step of the operation */

/* A walk of the line with interrupts off: it counts the runs and their cost, and on its second
 * pass appends them to the batch that has room for all of them. The stepper moves one way along
 * each axis, so the pixels that the clip keeps are consecutive: the walk ends at the first pixel
 * outside after one inside, and keeps the stepper's state at the first one inside, where the
 * second pass starts. */
typedef struct {
    bool append;
    bool entered; /* a pixel was inside the clip */
    uint32_t count, cost;
    GfxJob first; /* the job at that pixel */
} RunWalk;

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

/* Records the run gathered in job->bounds, if there is one. Busy leaves it for the next step.
 * In a walk the run is counted, and appended once the walk has its reservation. */
static Cons32DeviceStatus run_record(GfxJob *job, RunWalk *walk)
{
    const GfxBox *run = &job->bounds;
    Gfx2Transfer fill = {GFX2_OP_FILL, 0, GFX2_SLOT_RASTER, 0,
                         CONS32_PACK_XY(run->left, run->top),
                         CONS32_PACK_XY(run->right - run->left, run->bottom - run->top),
                         job->color, gfx_state.logic, 0};

    if (gfx_empty(run)) {
        return CONS32_DEVICE_OK;
    }
    if (walk != NULL) {
        walk->count++;
        walk->cost += gfx2_charge(&fill);
        if (walk->append) {
            gfx2_append(&fill);
        }
        job->bounds = gfx_box(0, 0, 0, 0);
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

/* Up to LINE_STEPS pixels of the stepper, or all of them in a walk. The pixel at (job->x,
 * job->y) is taken only once the run before it is recorded, so a busy batch repeats nothing. */
static Cons32DeviceStatus line_runs(GfxJob *job, RunWalk *walk)
{
    const GfxBox *clip = &gfx_state.clip;

    for (uint32_t n = 0; (walk != NULL || n < LINE_STEPS) && job->length != 0; n++) {
        int32_t x = job->x;
        int32_t y = job->y;
        bool inside = x >= clip->left && x < clip->right && y >= clip->top && y < clip->bottom;
        if (walk != NULL && inside != walk->entered) {
            if (!inside) {
                job->length = 0; /* the line has left the clip and does not come back */
                break;
            }
            walk->entered = true;
            walk->first = *job;
        }
        if (!(inside && run_joins(job, x, y))) {
            Cons32DeviceStatus status = run_record(job, walk);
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
    return job->length != 0 ? CONS32_DEVICE_PENDING : run_record(job, walk);
}

/* The stepped line of a caller with interrupts off, which cannot wait for a frame between two
 * parts of it: all its runs in one batch, or CONS32_DEVICE_BUSY with none recorded. A line with
 * more runs than an empty batch holds is busy every time. The first pass steps the job itself up
 * to the clip's far side, and the second only the pixels inside, from the kept state. A line
 * that misses the clip has no second pass. */
static Cons32DeviceStatus line_whole(GfxJob *job)
{
    RunWalk walk;
    Cons32DeviceStatus status = CONS32_DEVICE_OK;

    walk.append = false;
    walk.entered = false;
    walk.count = 0;
    walk.cost = 0;
    (void)line_runs(job, &walk);
    if (walk.count != 0) {
        status = gfx2_reserve(walk.count, walk.cost, false);
        if (status == CONS32_DEVICE_OK) {
            walk.append = true;
            (void)line_runs(&walk.first, &walk);
        }
    }
    job->kind = GFX_NONE;
    return status;
}

Cons32DeviceStatus gfx2_line_step(void)
{
    GfxJob *job = &gfx_state.job;

    return job->index != 0 ? line_runs(job, NULL) : line_transfer(job);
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
    gfx_state.job.index = window_line(&gfx_state.job.original, &gfx_state.clip) ? 0u : 1u;
    if (gfx_state.job.index != 0 && __builtin_rdctx(7) == 0) {
        return line_whole(&gfx_state.job);
    }
    return gfx2_draw_start();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
