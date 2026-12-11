/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* Lines draw the pixels of the peripherals v11 line (spec/devices/mmio-v11.md#line): the pixel
 * nearest the ideal line on each step of the major axis, exact halves toward +x and +y. The
 * Blitter draws them in buffered 1024 sessions and the CPU steps the same rule elsewhere, so both
 * paths, and both endpoint orders, give the same pixels. */

#define LINE_BATCH 16u
/* The most steps a Blitter line may walk so that 32 + N + 3 × 1,024 stays within a band. */
#define LINE_HARDWARE_STEPS (GFX_BAND_EDGES - 32u - 3u * 1024u)

static uint32_t span(int32_t from, int32_t to)
{
    return from > to ? (uint32_t)(from - to) : (uint32_t)(to - from);
}

/* The Blitter clips a line to the whole page, so it takes a line only when the session clip is
 * the whole page. */
bool gfx_line_hardware(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    const GfxBox *clip = &gfx_state.clip;
    uint32_t ax = span(x0, x1);
    uint32_t ay = span(y0, y1);
    uint32_t steps = (ax > ay ? ax : ay) + 1u;
    return gfx_state.raster == 1u && gfx_state.route != 0 && clip->left == 0 && clip->top == 0 &&
           clip->right == (int32_t)gfx_state.width && clip->bottom == (int32_t)gfx_state.height &&
           steps <= LINE_HARDWARE_STEPS;
}

GfxCommand gfx_line_command(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t color)
{
    GfxSurface raster = gfx_raster_surface();
    GfxCommand command = {
        {0, 0, 0},
        gfx_operand(&raster, x0, y0),
        0,
        color,
        gfx_state.logic,
        CONS32_PACK_XY(x1, y1),
        CONS32_BLIT_LINE,
    };
    return command;
}

Cons32DeviceStatus gfx_line_begin(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t color)
{
    if (!gfx_coordinates(x0, y0) || !gfx_coordinates(x1, y1) || color > 255u) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (gfx_empty(&gfx_state.clip)) {
        return CONS32_DEVICE_OK;
    }
    if (gfx_state.detached) {
        return gfx_state.pane ? gfx_pane_line(x0, y0, x1, y1, color)
                              : gfx2_line_begin(x0, y0, x1, y1, color);
    }

    gfx_job_begin(GFX_LINE);
    gfx_line_setup(&gfx_state.job, x0, y0, x1, y1, color);
    gfx_state.job.phase = gfx_line_hardware(x0, y0, x1, y1) ? 1u : 0u;
    return CONS32_DEVICE_PENDING;
}

/* Sets up the stepper for a line from (x0, y0) to (x1, y1) in job, on the CPU path (phase 0). */
void gfx_line_setup(GfxJob *job, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t color)
{
    job->x = x0;
    job->y = y0;
    job->original.left = x0;
    job->original.top = y0;
    job->original.right = x1;
    job->original.bottom = y1;
    job->dx = (int32_t)span(x0, x1);
    job->dy = (int32_t)span(y0, y1);
    job->step_x = x1 >= x0 ? 1 : -1;
    job->step_y = y1 >= y0 ? 1 : -1;
    job->y_major = job->dy > job->dx;
    job->error = job->y_major ? -job->dy : -job->dx;
    job->length = (uint32_t)(job->y_major ? job->dy : job->dx) + 1u;
    job->phase = 0;
    job->color = color;
}

/* One step of the stepper: the major axis moves, and the minor axis when the error passes 0,
 * or reaches it while stepping toward +x or +y. */
void gfx_line_advance(GfxJob *job)
{
    if (job->y_major) {
        job->y += job->step_y;
        job->error += 2 * job->dx;
        if (job->error > 0 || (job->error == 0 && job->step_x > 0)) {
            job->x += job->step_x;
            job->error -= 2 * job->dy;
        }
        return;
    }
    job->x += job->step_x;
    job->error += 2 * job->dy;
    if (job->error > 0 || (job->error == 0 && job->step_y > 0)) {
        job->y += job->step_y;
        job->error -= 2 * job->dx;
    }
}

Cons32DeviceStatus gfx_line_cpu(GfxJob *job)
{
    const GfxBox *clip = &gfx_state.clip;
    for (uint32_t n = 0; n < LINE_BATCH; ++n) {
        int32_t x = job->x;
        int32_t y = job->y;
        if (x >= clip->left && x < clip->right && y >= clip->top && y < clip->bottom) {
            gfx_plot(gfx_pixel_address(x, y), job->color);
        }
        if (--job->length == 0) {
            return CONS32_DEVICE_OK;
        }
        gfx_line_advance(job);
    }
    return CONS32_DEVICE_PENDING;
}

/* The caller holds interrupts off. A Blitter line is one admitted command. */
Cons32DeviceStatus gfx_line_step(void)
{
    GfxJob *job = &gfx_state.job;
    Cons32DeviceStatus status;
    if (job->admitted) {
        return gfx_guard(false);
    }
    if (job->phase == 1u) {
        const GfxBox *ends = &job->original;
        GfxCommand command =
            gfx_line_command(ends->left, ends->top, ends->right, ends->bottom, job->color);
        status = gfx_start_command(&command);
        if (status != CONS32_DEVICE_OK) {
            return status;
        }
        job->admitted = true;
        job->wait = CONS32_GFX_WAIT_BLIT;
        return CONS32_DEVICE_PENDING;
    }
    status = gfx_guard(false);
    return status == CONS32_DEVICE_OK ? gfx_line_cpu(job) : status;
}

Cons32DeviceStatus gfx_line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t color)
{
    Cons32DeviceStatus status = gfx_line_begin(x0, y0, x1, y1, color);
    return status == CONS32_DEVICE_PENDING ? gfx_run(NULL, NULL) : status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
