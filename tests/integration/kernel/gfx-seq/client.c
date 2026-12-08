/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_gfx.h>
#include <kernel.h>

#include "../../../../kernel/seq_abi.h"

#define CHECK(ok) do { if (!(ok)) { Print("gfx-seq line %d\n", __LINE__); return false; } } while (0)
#define OK CONS32_DEVICE_OK
#define GENERATION(i) (*(const volatile uint32_t *)(0xf005e12cu + (i) * 0x80u))

typedef int32_t (*OpenFn)(const SeqConfig *);
typedef int32_t (*CloseFn)(uint32_t);

static void generations(uint32_t *out)
{
    for (uint32_t i = 0; i < 4; i++) {
        out[i] = GENERATION(i);
    }
}

static uint32_t changed(const uint32_t *before)
{
    uint32_t changes = 0;

    for (uint32_t i = 0; i < 4; i++) {
        if (GENERATION(i) != before[i]) {
            changes++;
        }
    }
    return changes;
}

static bool queued_fill(uint32_t flags)
{
    Cons32GfxBlit rectangle = {0, CONS32_GFX_RASTER, 0, 0, 0, 0, 1, 1, 5};

    CHECK(gfx_queue_begin() == OK);
    CHECK(gfx_queue_add(&rectangle, CONS32_GFX_QUEUE_FILL) == OK);
    CHECK(gfx_queue_submit(flags) == OK);
    CHECK(BlitWait() == 0);
    CHECK(CONS32_QUEUE_RESULT(*CONS32_BLIT_QUEUE_STATUS) == 0);
    CHECK(CONS32_QUEUE_COUNT(*CONS32_BLIT_QUEUE_STATUS) == 1);
    return true;
}

static bool saturated_queue(void)
{
    OpenFn open_job = (OpenFn)SymLookup("SeqOpen");
    CloseFn close_job = (CloseFn)SymLookup("SeqClose");
    uint32_t list[2] = {0, 0};
    SeqConfig config = {list, 1, NULL, 0, 0, 0, 0, 0};
    uint32_t jobs[4];
    uint32_t before[4];

    CHECK(open_job != NULL && close_job != NULL);
    for (uint32_t i = 0; i < 4; i++) {
        int32_t job = open_job(&config);

        CHECK(job > 0);
        jobs[i] = (uint32_t)job;
    }
    generations(before);
    CHECK(queued_fill(0));
    CHECK(changed(before) == 0);
    for (uint32_t i = 0; i < 4; i++) {
        CHECK(close_job(jobs[i]) == 0);
    }
    return true;
}

static bool close_with_queue(void)
{
    Cons32GfxBlit page = {0, CONS32_GFX_RASTER, 0, 0, 0, 0, 640, 480, 9};

    CHECK(gfx_queue_begin() == OK);
    CHECK(gfx_blit_mode(CONS32_GFX_REPLACE) == OK);
    for (uint32_t i = 0; i < 4; i++) {
        CHECK(gfx_queue_add(&page, CONS32_GFX_QUEUE_FILL) == OK);
    }
    CHECK(gfx_queue_submit(0) == OK);
    CHECK((*CONS32_BLIT_STATUS & CONS32_BLIT_BUSY) != 0);
    CHECK(gfx_close() == OK);
    CHECK((*CONS32_BLIT_STATUS & CONS32_BLIT_BUSY) == 0);
    uint32_t status = *CONS32_BLIT_QUEUE_STATUS;
    WaitFrame();
    CHECK(*CONS32_BLIT_QUEUE_STATUS == status);
    return true;
}

static bool exercise(bool sequencer, bool guarded)
{
    uint32_t before[4];
    uint32_t fence;

    CHECK(gfx_open(CONS32_GFX_BUFFERED_640, 0) == OK);
    CHECK(gfx_pixel(0, 0, 3) == OK);
    CHECK(gfx_blit_mode(CONS32_GFX_XOR) == OK);
    if (sequencer) {
        generations(before);
    }
    CHECK(queued_fill(0));
    CHECK(CONS32_FRAMEBUFFER[0] == (3 ^ 5));
    if (sequencer) {
        CHECK(changed(before) == (guarded ? 1u : 0u));
    }
    if (guarded) {
        CHECK(gfx_blit_mode(CONS32_GFX_XOR) == OK);
        CHECK(saturated_queue());
        CHECK(CONS32_FRAMEBUFFER[0] == 3);
        generations(before);
    }
    uint32_t initial = CONS32_FRAMEBUFFER[0];
    CHECK(queued_fill(CONS32_GFX_AT_VBLANK));
    CHECK(CONS32_FRAMEBUFFER[0] == (initial ^ 5));
    if (sequencer) {
        CHECK(changed(before) == 0);
    }
    uint32_t flips = *CONS32_RASTER_FLIPS_640;
    CHECK(gfx_present(&fence) == OK && fence == flips + 1);
    CHECK(close_with_queue());
    return true;
}

int main(int argc, char **argv)
{
    bool sequencer = (*CONS32_IRQ_ENABLE & (1u << 8)) != 0;
    bool trial = argc > 1 && argv[1][0] == 't';
    bool guarded = trial && sequencer;

    if (!exercise(sequencer, guarded)) {
        return 1;
    }
    if (guarded) {
        Print("gfx-seq guarded backend\n");
    } else {
        Print(trial ? "gfx-seq older backend\n" : "gfx-seq CPU backend\n");
    }
    return 84;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
