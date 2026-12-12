/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* Raster staging (spec/abi/libgfx-v3-frames.md#vram-map): 1 MiB of scratch VRAM for the rows of
 * gfx_raster_copy and for text images. A batch takes extents from one run of it and names them
 * through surfaces, so the device locks their 64 KiB pages against uploads from the batch's
 * commit until its frame is published. The batch after it therefore stages beside that run, and
 * the whole area is free again once nothing in flight names it. */

#define STAGE_BASE 0x400000u
#define STAGE_END 0x500000u
#define PAGE_MASK 0xffffu

typedef struct {
    uint32_t batch; /* the batch the run belongs to, 0 for none */
    uint32_t start, next, end; /* the run: taken from start to next, free up to end */
    uint32_t locked_from, locked_to; /* the pages of the last flushed run, */
    uint32_t stamp; /* and the newest fence when that was noticed */
} Stage;

static Stage stage;

void gfx2_stage_reset(void)
{
    Stage empty = {0, STAGE_BASE, STAGE_BASE, STAGE_BASE, 0, 0, 0};

    stage = empty;
}

/* A new batch: the run before it is locked until the frames issued so far are published, and
 * the new run is the larger free side of it. */
static void run_begin(uint32_t batch)
{
    if (stage.next != stage.start) {
        stage.locked_from = stage.start & ~PAGE_MASK;
        stage.locked_to = (stage.next + PAGE_MASK) & ~PAGE_MASK;
        stage.stamp = gfx2_state.issued;
    }
    if (stage.locked_from != stage.locked_to && gfx2_published(stage.stamp)) {
        stage.locked_from = stage.locked_to;
    }
    stage.batch = batch;
    stage.start = STAGE_BASE;
    stage.end = STAGE_END;
    if (stage.locked_from != stage.locked_to) {
        if (STAGE_END - stage.locked_to >= stage.locked_from - STAGE_BASE) {
            stage.start = stage.locked_to;
        } else {
            stage.end = stage.locked_from;
        }
    }
    stage.next = stage.start;
}

uint32_t gfx2_stage(uint32_t bytes)
{
    uint32_t batch = gfx2_batch_id();
    uint32_t extent = (bytes + 3u) & ~3u;

    if (batch == 0) {
        return 0;
    }
    if (batch != stage.batch) {
        run_begin(batch);
    }
    if (extent > stage.end - stage.next) {
        return 0;
    }
    stage.next += extent;
    return stage.next - extent;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
