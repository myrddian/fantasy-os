/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "graphics_lend.h"

#include "seq_internal.h"

/* The save of a held borrower (ADR 0028 §3 and A3, spec/abi/kernel-v6.md#the-save-list): every
 * graphics memory and register it could write, copied into a pool run per memory and back. The
 * copies run in MOVEW steps of SAVE_STEP_WORDS under the lock, with interrupts on between steps.
 * A step is about 3,100 clocks, at 12 a word on the device path. An interrupt that came during a
 * step is served the moment the step ends, before interrupts read as on again, which makes the
 * longest measured span about 6,000 clocks (make bench-console); a step of 384 words measured up
 * to 8,452 that way. A word that a device refuses, as a Copper bank before the vertical blank
 * that frees it, is tried again after a frame, and one still refused after SAVE_TRIES frames is
 * counted: the save then ends the borrower, and a restore leaves it held. */

#define SAVE_STEP_WORDS 256u
#define SAVE_TRIES 8u  /* frames a refused step is retried for */
#define SAVE_FRAMES 8u /* frames a buffered mode or a flip is waited for */
#define PAGE_BYTES (1024u * 768u)
#define VIDEO_RENDER_BUSY 1u
#define DRAIN_LOG_MS 1000u /* a drain this long is logged */

typedef struct SaveMemory {
    volatile uint32_t *at;
    uint32_t bytes;
} SaveMemory;

/* The save list's memories (bus memory v3, v4 and v7, peripherals v11). Sprite RAM and the scene
 * palette lie next to each other, as do the four Copper banks. */
static const SaveMemory memories[HOLD_MEMORIES] = {
    {(volatile uint32_t *)CONS32_TILE_RAM, 262144u},
    {(volatile uint32_t *)CONS32_MAP(0), 65536u},   /* both maps */
    {(volatile uint32_t *)CONS32_SPRITE(0), 9216u}, /* sprite RAM and the scene palette */
    {CONS32_SCENE_COPPER_BANK(0), 32768u},          /* the scene and display Copper banks */
    {(volatile uint32_t *)CONS32_BLIT_SCRATCH, 262144u},
    {CONS32_GLYPH_MAP, 49152u},
    {(volatile uint32_t *)CONS32_GLYPH_RAM, CONS32_GLYPH_RAM_BYTES},
    {CONS32_PALETTE, 1024u},                          /* the raster palette */
    {CONS32_REGION(0, 0), 16u * CONS32_REGION_COUNT}, /* the region table */
};

/* The register words, restored in this order once the memories are back: the scene and
 * presentation registers, the glyph registers, the Blitter's arguments, BLIT_MODE, BLIT_END_XY
 * and BLIT_QUEUE_CONTROL, the Copper selects, then the mode and the raster. */
static __device uint32_t *const registers[HOLD_REGISTERS] = {
    CONS32_VIDEO_SCENE_SIZE,
    CONS32_VIDEO_BACKDROP,
    CONS32_BG_CONTROL(0),
    CONS32_BG_SCROLL(0),
    CONS32_BG_CONTROL(1),
    CONS32_BG_SCROLL(1),
    CONS32_BG1_MATRIX,
    CONS32_BG1_MATRIX + 1,
    CONS32_BG1_MATRIX + 2,
    CONS32_BG1_MATRIX + 3,
    CONS32_BG1_REF_X,
    CONS32_BG1_REF_Y,
    CONS32_PRESENT_CONTROL,
    CONS32_PRESENT_ORIGIN,
    CONS32_PRESENT_CLIP_ORIGIN,
    CONS32_PRESENT_CLIP_SIZE,
    CONS32_PRESENT_KEY,
    CONS32_GLYPH_CONTROL,
    CONS32_GLYPH_FONT,
    CONS32_GLYPH_ORIGIN,
    CONS32_BLIT_SRC,
    CONS32_BLIT_DST,
    CONS32_BLIT_SRC_XY,
    CONS32_BLIT_DST_XY,
    CONS32_BLIT_SRC_STRIDE,
    CONS32_BLIT_DST_STRIDE,
    CONS32_BLIT_SIZE,
    CONS32_BLIT_COLOR,
    CONS32_BLIT_MODE,
    CONS32_BLIT_END_XY,
    CONS32_BLIT_QUEUE_CONTROL,
    CONS32_SCENE_COPPER,
    CONS32_DISPLAY_COPPER,
    CONS32_MODE,
    CONS32_VIDEO_RASTER,
};

static uint32_t pages_of(uint32_t bytes)
{
    return (bytes + PAGE_SIZE - 1u) / PAGE_SIZE;
}

static uint32_t run_pages(const GraphicsHold *h, uint32_t i)
{
    if (i < HOLD_MEMORIES) {
        return pages_of(memories[i].bytes);
    }
    return i == HOLD_MEMORIES || h->buffered ? pages_of(PAGE_BYTES) : 0u;
}

/* Takes a pool run for each memory and page, all or none, each under the lock on its own, since
 * a pool scan is long (G1-R3). False when one does not fit, having freed the rest, or when h is
 * abandoned, whose drop frees what was taken. Called without the lock. */
bool save_take_runs(GraphicsHold *h)
{
    for (uint32_t i = 0; i < HOLD_RUNS; i++) {
        uint32_t pages = run_pages(h, i);
        bool live;

        if (pages == 0) {
            continue;
        }
        kernel_lock();
        live = !h->abandoned;
        if (live) {
            h->runs[i] = PagesAlloc(pages);
            if (h->runs[i] == 0) {
                save_free_runs(h);
                live = false;
            }
        }
        kernel_unlock();
        if (!live) {
            return false;
        }
    }
    return true;
}

void save_free_runs(GraphicsHold *h)
{
    for (uint32_t i = 0; i < HOLD_RUNS; i++) {
        if (h->runs[i] != 0) {
            PagesFree(h->runs[i], run_pages(h, i));
            h->runs[i] = 0;
        }
    }
}

/* The same with a window (kernel_window) after each run's free, for a task's end. Called with the
 * lock held. */
void save_free_runs_windowed(GraphicsHold *h)
{
    for (uint32_t i = 0; i < HOLD_RUNS; i++) {
        if (h->runs[i] != 0) {
            PagesFree(h->runs[i], run_pages(h, i));
            h->runs[i] = 0;
            kernel_window();
        }
    }
}

/* The same with each run freed under the lock on its own, for a hold that is ending. Called
 * without the lock. */
void save_free_runs_in_steps(GraphicsHold *h)
{
    for (uint32_t i = 0; i < HOLD_RUNS; i++) {
        kernel_lock();
        if (h->runs[i] != 0) {
            PagesFree(h->runs[i], run_pages(h, i));
            h->runs[i] = 0;
        }
        kernel_unlock();
    }
}

/* Called with the lock held, before the release clears the Copper selects and buffered modes. */
void save_capture_registers(GraphicsHold *h)
{
    for (uint32_t i = 0; i < HOLD_REGISTERS; i++) {
        h->registers[i] = *registers[i];
    }
    h->buffer_control = *CONS32_RASTER_BUFFER_CONTROL;
    h->buffer_status = *CONS32_RASTER_BUFFER_STATUS;
    h->buffered = (h->buffer_control & CONS32_BUFFER_1024) != 0;
}

/* Called with the lock held, after the memories. A flip that was pending at the hold is asked
 * for again, so the program's wait for it ends. */
void save_restore_registers(const GraphicsHold *h)
{
    uint32_t pending = (h->buffer_status >> 8) & h->buffer_control & 3u;

    for (uint32_t i = 0; i < HOLD_REGISTERS; i++) {
        *registers[i] = h->registers[i];
    }
    *CONS32_RASTER_BUFFER_CONTROL = h->buffer_control;
    if ((pending & CONS32_BUFFER_1024) != 0) {
        *CONS32_RASTER_FLIP = CONS32_BUFFER_1024;
    }
    if ((pending & CONS32_BUFFER_640) != 0) {
        *CONS32_RASTER_FLIP = CONS32_BUFFER_640;
    }
}

/* One step: n words under the lock, unless h is abandoned, so a borrower's end, which gives the
 * lender its display back, never meets a step half done. Returns the words a device refused, and
 * n with live false when h is abandoned. */
static uint32_t step(volatile uint32_t *to, const volatile uint32_t *from, uint32_t n,
                     GraphicsHold *h, bool *live)
{
    uint32_t left = n;

    kernel_lock();
    *live = !h->abandoned;
    if (*live) {
        left = __builtin_movew(to, from, n);
    }
    kernel_unlock();
    return left;
}

/* Copies words in steps, retrying a refused step a frame later, and counts in h->refused what a
 * device still refuses. False once h is abandoned. */
bool save_copy(volatile uint32_t *to, const volatile uint32_t *from, uint32_t words,
               GraphicsHold *h)
{
    uint32_t done = 0;
    bool live;

    while (done < words) {
        uint32_t n = words - done < SAVE_STEP_WORDS ? words - done : SAVE_STEP_WORDS;
        uint32_t left = step(to + done, from + done, n, h, &live);

        for (uint32_t tries = 0; live && left != 0 && tries < SAVE_TRIES; tries++) {
            WaitFrame();
            left = step(to + done + n - left, from + done + n - left, left, h, &live);
        }
        if (!live) {
            return false;
        }
        h->refused += left;
        done += n;
    }
    return true;
}

volatile uint32_t *save_run(const GraphicsHold *h, uint32_t i)
{
    return (volatile uint32_t *)h->runs[i];
}

uint32_t save_test_lose;

/* Copies the memories into the runs, or back for restore. */
bool save_memories(GraphicsHold *h, bool restore)
{
    h->refused += save_test_lose;
    save_test_lose = 0;
    for (uint32_t i = 0; i < HOLD_MEMORIES; i++) {
        uint32_t words = memories[i].bytes / 4u;
        bool copied = restore ? save_copy(memories[i].at, save_run(h, i), words, h)
                              : save_copy(save_run(h, i), memories[i].at, words, h);

        if (!copied) {
            return false;
        }
    }
    return true;
}

/* Sleeps until no ended graphics sequencer job drains. A job ended with STOP drains once its
 * STOP and any Blitter entry it started have retired, which the Blitter's own bound limits, so
 * the wait is not bounded here: a copy must not start while a job can still write. A drain that
 * lasts DRAIN_LOG_MS is a sequencer fault, so it is named once on the caller's console instead of
 * being a silent wait. */
void save_wait_drained(void)
{
    for (uint32_t waited = 0;; waited += MS_PER_TICK) {
        bool draining;

        kernel_lock();
        draining = seq_graphics_draining();
        kernel_unlock();
        if (!draining) {
            return;
        }
        if (waited == DRAIN_LOG_MS) {
            Print("graphics: a sequencer job has not drained in %u ms; still waiting\n", waited);
        }
        TaskSleep(MS_PER_TICK);
    }
}

/* The Blitter idle, no graphics sequencer job draining, a vertical blank past, which ends the
 * buffered modes and Copper lists a release cleared, and no scene render, which would refuse
 * writes to tile RAM and the maps. Called without the lock. */
void save_settle(void)
{
    BlitWait();
    save_wait_drained();
    WaitFrame();
    for (uint32_t frames = 0; frames < SAVE_FRAMES; frames++) {
        if ((*CONS32_VIDEO_STATUS & 3u) != VIDEO_RENDER_BUSY) {
            break;
        }
        WaitFrame();
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
