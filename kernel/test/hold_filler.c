/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lend_fixture.h"

#include "../graphics_lend.h"
#include "../seq_internal.h"

/* The borrower of the hold tests (graphics_hold_test.c): with 1024 x 768 buffering on it writes
 * marks into its front and draw pages and into a word of every memory and register of the save
 * list, may open a graphics sequencer job, and then fills its draw page until told to check its
 * pages again. The lender's scribble writes other values over all of them. */

#define MARKS 22u
#define PAGE_LAST (1024u * 768u / 4u - 1u)
#define PROGRESS_WORD 70000u /* the draw-page word the borrower keeps writing */
#define LENDER_KEY 77u

typedef struct Mark {
    volatile uint32_t *at;
    uint32_t value;
} Mark;

static Mark marks[MARKS];
static const uint32_t page_words[3] = {0, 1000, PAGE_LAST};
static volatile uint32_t *const window = (volatile uint32_t *)CONS32_HIRES_FRAMEBUFFER;
static volatile int32_t started, handle, with_job;
volatile int32_t hold_fx_go, hold_fx_pages_ok, hold_fx_direct, hold_fx_blits;
volatile uint32_t hold_fx_progress, hold_fx_job_pages;

static void set_mark(uint32_t i, volatile uint32_t *at, uint32_t value)
{
    marks[i].at = at;
    marks[i].value = value;
}

/* Words of every memory and register of the save list, with the borrower's values. */
static void make_marks(void)
{
    volatile uint32_t *tile = (volatile uint32_t *)CONS32_TILE_RAM;
    volatile uint32_t *scratch = (volatile uint32_t *)CONS32_BLIT_SCRATCH;

    set_mark(0, tile, 0xA1000001u);
    set_mark(1, tile + 65535, 0xA1000002u);
    set_mark(2, (volatile uint32_t *)CONS32_MAP(1) + 8191, 0xA2000001u);
    set_mark(3, CONS32_SPRITE(127) + 15, 0xA3000001u);
    set_mark(4, CONS32_SCENE_PALETTE + 7, 0x00112233u);
    set_mark(5, CONS32_DISPLAY_COPPER_BANK(1) + 9, 0xA4000001u);
    set_mark(6, scratch + 65535, 0xA5000001u);
    set_mark(7, CONS32_GLYPH_MAP + 12287, 0xA6000001u);
    set_mark(8, (volatile uint32_t *)CONS32_GLYPH_RAM + 3, 0xA7000001u);
    set_mark(9, CONS32_PALETTE + 200, 0x00ABCDEFu);
    set_mark(10, CONS32_REGION(3, 0), CONS32_PACK_XY(10, 20));
    set_mark(11, CONS32_REGION(3, 3), CONS32_PACK_XY(5, 6));
    set_mark(12, CONS32_SCENE_COPPER_BANK(0) + 2, 0xA8000001u);
    set_mark(13, CONS32_GLYPH_CONTROL, 1u);
    set_mark(14, CONS32_GLYPH_FONT, 7u);
    set_mark(15, CONS32_GLYPH_ORIGIN, CONS32_PACK_XY(3, 4));
    set_mark(16, CONS32_BLIT_MODE, 1u);
    set_mark(17, CONS32_BLIT_END_XY, CONS32_PACK_XY(5, 6));
    set_mark(18, CONS32_BLIT_QUEUE_CONTROL, 1u);
    set_mark(19, CONS32_BLIT_COLOR, 0x42u);
    set_mark(20, CONS32_PRESENT_KEY, 99u);
    set_mark(21, CONS32_VIDEO_BACKDROP, 12u);
}

/* The lender's scribble: a value the borrower never wrote, still valid for a register. */
static uint32_t other(uint32_t i)
{
    return i >= 13 ? 0u : marks[i].value ^ 0x00FF00FFu;
}

bool hold_fx_marks_hold(void)
{
    for (uint32_t i = 0; i < MARKS; i++) {
        if (*marks[i].at != marks[i].value) {
            return false;
        }
    }
    return true;
}

static void wait_flip(void)
{
    uint32_t flips = *CONS32_RASTER_FLIPS_1024;

    *CONS32_RASTER_FLIP = CONS32_BUFFER_1024;
    for (uint32_t frames = 0; frames < 10 && *CONS32_RASTER_FLIPS_1024 == flips; frames++) {
        WaitFrame();
    }
}

static void buffer_on(void)
{
    *CONS32_RASTER_BUFFER_CONTROL = CONS32_BUFFER_1024;
    for (uint32_t frames = 0; frames < 10 && !(*CONS32_RASTER_BUFFER_STATUS & 2u); frames++) {
        WaitFrame();
    }
}

static void write_page(uint32_t base)
{
    for (uint32_t i = 0; i < 3; i++) {
        window[page_words[i]] = base | i;
    }
}

static bool page_holds(uint32_t base)
{
    for (uint32_t i = 0; i < 3; i++) {
        if (window[page_words[i]] != (base | i)) {
            return false;
        }
    }
    return true;
}

/* A long wait on a graphics sequencer job, which the hold must end. */
static const uint32_t wait_list[] = {0x20000001u, 100000000u, 0x50000004u, 0, 0, 0};

/* The borrower: buffered pages, front 0xF... and draw 0xD..., or with hold_fx_direct the direct
 * store 0xD..., every mark, a graphics job, then it fills its draw page until told to check its
 * pages. With hold_fx_blits it writes no marks and keeps the Blitter filling the page instead. */
static void filler(void)
{
    const SeqConfig config = {wait_list, 3, NULL, 0, 0, SEQ_AUTH_GRAPHICS, 0, 0};
    SeqStatusInfo status;

    if (GraphicsAcquire() != 0) {
        TaskExit(90);
    }
    if (!hold_fx_direct) {
        buffer_on();
        write_page(0xF0000000u);
        wait_flip();
    }
    write_page(0xD0000000u);
    for (uint32_t i = 0; i < MARKS && !hold_fx_blits; i++) {
        *marks[i].at = marks[i].value;
    }
    handle = with_job && seq_available() ? SeqOpen(&config) : 0;
    hold_fx_job_pages = handle > 0 ? seq_jobs[handle & 3].pages : 0u;
    started = 1;
    while (!hold_fx_go) {
        if (!hold_fx_blits) {
            window[PROGRESS_WORD] = hold_fx_progress++;
        } else if ((*CONS32_BLIT_STATUS & CONS32_BLIT_BUSY) == 0) {
            lend_fx_long_fill(); /* so a hold finds the Blitter at work */
        }
    }
    hold_fx_pages_ok = page_holds(0xD0000000u);
    if (!hold_fx_direct) {
        wait_flip();
        hold_fx_pages_ok = hold_fx_pages_ok && page_holds(0xF0000000u);
    }
    TaskExit(handle <= 0 || SeqStatus((uint32_t)handle, &status) == KERR_INVALID ? 7 : 8);
}

/* The lender's scribble over everything the borrower wrote, its pages included. */
void hold_fx_scribble(void)
{
    for (uint32_t i = 0; i < MARKS; i++) {
        *marks[i].at = other(i);
    }
    buffer_on();
    write_page(0x11000000u);
    wait_flip();
    write_page(0x22000000u);
}

int32_t hold_fx_start(void (*borrower)(void), volatile int32_t *ready)
{
    int32_t child;

    lend_fx_own_console();
    GraphicsAcquire();
    *CONS32_MODE = 0;
    *CONS32_VIDEO_RASTER = 1;
    *CONS32_PRESENT_KEY = LENDER_KEY;
    GraphicsLend(1);
    child = lend_fx_spawn_on_console(borrower, "filler", TASK_BACKGROUND);
    lend_fx_wait(ready, 3000);
    lend_fx_event(500); /* the lent event */
    return child;
}

int32_t hold_fx_start_filler(void)
{
    return hold_fx_start(&filler, &started);
}

void hold_fx_reset(bool job)
{
    with_job = job;
    hold_fx_direct = 0;
    hold_fx_blits = 0;
    hold_fx_job_pages = 0;
    started = 0;
    hold_fx_go = 0;
    hold_fx_pages_ok = 0;
    handle = 0;
    hold_fx_progress = 0;
    make_marks();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
