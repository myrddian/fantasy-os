/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "graphics_lend.h"

#include "gfx_device.h"

#include <cons32_gfx2.h>

/* The bind frame (spec/abi/kernel-v9.md#the-bind-frame, design ruling V9). Display bindings
 * change only at a publication, so before a task that was not showing the screen owns it, the
 * kernel publishes one frame that binds the task's raster pair and the scene pair and fills both
 * back pages with palette entry 0. The kernel is then the only writer of the working set
 * (§Arbitration of the working set). Called without the lock, on a quiet device. */

#define RASTER_1024_0 0x000000u
#define RASTER_1024_1 0x0C0000u
#define RASTER_640_0 0x220000u
#define RASTER_640_1 0x2E0000u
#define SCENE_0 0x180000u
#define SCENE_1 0x1CB000u
#define SCENE_SIZE 0x01E00280u /* 640 x 480 */
#define FRAME_FLAGS 0x33u      /* both pairs valid, both flipped */
#define SURFACE_RASTER_BACK 0x80001003u /* VALID, display role 1, VRAM, 8 bpp */
#define SURFACE_SCENE_BACK 0x80002003u  /* VALID, display role 2, VRAM, 8 bpp */
#define SLOT_RASTER 1u
#define SLOT_SCENE 2u
#define SLOT_FILL_RASTER 32u
#define SLOT_FILL_SCENE 33u
#define FILL(slot) (0x35000000u | (slot))
#define PUBLISH_BLANKS 8u /* a bind frame publishes at the fifth blank after its start */

void (*kernel_bind_hook)(uint32_t step);

void kernel_bind_step(uint32_t step)
{
    if (kernel_bind_hook != NULL) {
        kernel_bind_hook(step);
    }
}

static void write_surface(uint32_t slot, uint32_t width, uint32_t height, uint32_t word3)
{
    volatile uint32_t *s = CONS32_GFX2_SLOT(slot);

    s[1] = width | height << 16;
    s[2] = width;
    s[3] = word3;
}

static void write_fill(uint32_t slot, uint32_t surface, uint32_t width, uint32_t height)
{
    volatile uint32_t *t = CONS32_GFX2_SLOT(slot);

    t[1] = surface;
    t[6] = width | height << 16;
}

/* The working set over the zeroed banks, for a 1024 x 768 RASTER when high, else 640 x 480. */
static void write_set(bool high)
{
    volatile uint32_t *frame = CONS32_GFX2_SLOT(0);
    uint32_t width = high ? 1024u : 640u;
    uint32_t height = high ? 768u : 480u;

    frame[0] = high ? RASTER_1024_0 : RASTER_640_0;
    frame[1] = high ? RASTER_1024_1 : RASTER_640_1;
    frame[2] = SCENE_0;
    frame[3] = SCENE_1;
    frame[4] = SCENE_SIZE;
    frame[5] = FRAME_FLAGS;
    write_surface(SLOT_RASTER, width, height, SURFACE_RASTER_BACK);
    write_surface(SLOT_SCENE, 640u, 480u, SURFACE_SCENE_BACK);
    write_fill(SLOT_FILL_RASTER, SLOT_RASTER, width, height);
    write_fill(SLOT_FILL_SCENE, SLOT_SCENE, 640u, 480u);
    CONS32_GFX2_LIST[0] = FILL(SLOT_FILL_RASTER);
    CONS32_GFX2_LIST[1] = FILL(SLOT_FILL_SCENE);
}

/* Whether a commit that was pending has gone without a frame: a GRAPHICS_RELEASE discarded it
 * before it started, so nothing will publish it. GFX_STATUS is read first and FRAME_PUBLISHED
 * second: a publication between the two reads then shows as a changed FRAME_PUBLISHED, so an
 * idle device with nothing published can only mean a discard. */
static bool discarded(uint32_t published)
{
    uint32_t status = *CONS32_GFX2_STATUS;
    uint32_t now = *CONS32_GFX2_FRAME_PUBLISHED;

    return now == published && CONS32_GFX2_COMMIT_STATE(status) == CONS32_GFX2_COMMIT_NONE &&
           CONS32_GFX2_FRAME_STATE(status) == CONS32_GFX2_FRAME_IDLE;
}

/* Commits with STOP and ONCE, yields out the copy window, then clears STOP and waits a vertical
 * blank at a time for the publication; the start sets STOP again, so the frame runs once. The
 * copy window is BANK_COPY_EDGES, 5,120 edges, so the yields end within it whatever the caller's
 * priority (HOLD's is the system's). False when it is refused, or discarded before its start, or
 * not published within PUBLISH_BLANKS, so no wait is unbounded. */
static bool run_once(void)
{
    *CONS32_GFX2_CONTROL = CONS32_GFX2_STOP | CONS32_GFX2_ONCE;
    *CONS32_GFX2_COMMIT = 1;
    while (CONS32_GFX2_COMMIT_STATE(*CONS32_GFX2_STATUS) == CONS32_GFX2_COMMIT_VALIDATING) {
        TaskYield();
    }
    if (CONS32_GFX2_COMMIT_STATE(*CONS32_GFX2_STATUS) != CONS32_GFX2_COMMIT_PENDING) {
        return false;
    }
    uint32_t published = *CONS32_GFX2_FRAME_PUBLISHED;
    kernel_bind_step(1);
    *CONS32_GFX2_CONTROL = CONS32_GFX2_ONCE;
    for (uint32_t blanks = 0; *CONS32_GFX2_FRAME_PUBLISHED == published; blanks++) {
        if (blanks == PUBLISH_BLANKS || discarded(published)) {
            return false;
        }
        WaitFrame();
    }
    kernel_bind_step(2);
    return true;
}

/* raster_mode is a RASTER register value: bit 0 set for 1024 x 768. The working set is zero
 * again afterwards, so the new owner finds it zero (ruling K12). */
bool kernel_bind_frame(uint32_t raster_mode)
{
    gfx_device_zero_set();
    write_set((raster_mode & 1u) != 0);
    kernel_bind_step(0);
    bool bound = run_once();
    gfx_device_zero_set();
    return bound;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
