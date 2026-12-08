/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>
#include <stddef.h>
#include <stdint.h>

#include "cons32.h"

/* LENDER, for tests/integration/kernel/lend.sh: screen lending (spec/abi/kernel-v6.md#lending-the-
 * screen) through the real exports, run from SHELL on the system console. It takes the screen,
 * lends it and starts a borrower thread on a console of its own, which fills its draw page. The
 * test pushes Ctrl+Alt+F12 through MCP; the lender then sees the borrower held, waits for a key so
 * the test can read MCP task_list, scribbles over the borrower's state and resumes it, and the
 * borrower checks its pages. Each step prints one line, and the last gives the measured edges of
 * the save and the restore, which the test reports but never checks. */

#define LENDER_KEY 77u
#define PAGE_LAST (1024u * 768u / 4u - 1u)
#define PROGRESS_WORD 70000u
#define EVENT_TYPE(e) ((uint32_t)(e) >> 24)

static volatile uint32_t *const window = (volatile uint32_t *)CONS32_HIRES_FRAMEBUFFER;
static volatile uint32_t *const scratch = (volatile uint32_t *)CONS32_BLIT_SCRATCH;
static volatile int32_t started, go, pages_ok, direct;
static volatile uint32_t stamp, progress;

static void wait_frames(int32_t (*done)(void))
{
    int32_t frames;

    for (frames = 0; frames < 10 && !done(); frames++) {
        WaitFrame();
    }
}

static uint32_t flips_before;

static int32_t buffered(void)
{
    return (*CONS32_RASTER_BUFFER_STATUS & CONS32_BUFFER_1024) != 0;
}

static int32_t flipped(void)
{
    return *CONS32_RASTER_FLIPS_1024 != flips_before;
}

static void flip(void)
{
    flips_before = *CONS32_RASTER_FLIPS_1024;
    *CONS32_RASTER_FLIP = CONS32_BUFFER_1024;
    wait_frames(&flipped);
}

static void write_page(uint32_t base)
{
    window[0] = base;
    window[PAGE_LAST] = base | 1u;
}

static int32_t page_holds(uint32_t base)
{
    return window[0] == base && window[PAGE_LAST] == (base | 1u);
}

/* The borrower: a thread of this program on its own console. */
static void borrower(void)
{
    if (GraphicsAcquire() != 0) {
        TaskExit(90);
    }
    if (!direct) {
        *CONS32_RASTER_BUFFER_CONTROL = CONS32_BUFFER_1024;
        wait_frames(&buffered);
        write_page(0xF0000000u);
        flip();
    }
    write_page(0xD0000000u);
    scratch[100] = 0x5A5A0001u;
    CONS32_PALETTE[200] = 0x00ABCDEFu;
    started = 1;
    while (!go) {
        window[PROGRESS_WORD] = progress++;
        stamp = TimeEdges();
    }
    pages_ok = page_holds(0xD0000000u);
    if (!direct) {
        flip();
        pages_ok = pages_ok && page_holds(0xF0000000u);
    }
    TaskExit(7);
}

/* The next type-9 event. Key events, such as the hold key's Ctrl and Alt, are skipped. */
static uint32_t graphics_event(void)
{
    for (;;) {
        int32_t e = GetEvent();

        if (e < 0 || EVENT_TYPE(e) == CONS32_EVENT_GRAPHICS) {
            return (uint32_t)e;
        }
    }
}

/* With the argument "direct" the borrower draws on the direct store, which then the lender
 * scribbles over too, and only that page is saved. */
int main(int argc, char **argv)
{
    KTaskInfo info;
    int32_t console;
    int32_t child;
    uint32_t event, saved, held_at, mark, resume_edges;
    int32_t resumed;

    direct = argc > 1 && argv[1][0] == 'd';
    GraphicsAcquire();
    *CONS32_MODE = 0;
    *CONS32_VIDEO_RASTER = 1;
    *CONS32_PRESENT_KEY = LENDER_KEY;
    GraphicsLend(1);
    console = ConCreate(0, 0);
    ConChildren(console);
    child = TaskSpawnFn(&borrower, "borrower", TASK_BACKGROUND, 0);
    ConChildren(0);
    event = graphics_event();
    cons32_print("LENDER lent %d\n", event == (0x09000001u | ((uint32_t)child << 8)));
    while (!started) {
        TaskSleep(10);
    }
    cons32_print("LENDER waiting\n");
    event = graphics_event();
    held_at = TimeEdges();
    saved = held_at - stamp;
    mark = progress;
    TaskSleep(50);
    cons32_print("LENDER held %d state %d frozen %d key %d\n",
                 event == (0x09000002u | ((uint32_t)child << 8)),
                 TaskInfo(child, &info) == 0 ? (int32_t)info.state : -1, progress == mark,
                 *CONS32_PRESENT_KEY == LENDER_KEY);
    GetChar();
    scratch[100] = 0;
    CONS32_PALETTE[200] = 0;
    write_page(0x11000000u);
    resume_edges = TimeEdges();
    resumed = GraphicsResume(child);
    resume_edges = TimeEdges() - resume_edges;
    cons32_print("LENDER resume %d restored %d\n", resumed,
                 scratch[100] == 0x5A5A0001u && CONS32_PALETTE[200] == 0x00ABCDEFu);
    go = 1;
    cons32_print("LENDER child %d pages %d\n", TaskWait(child), pages_ok);
    cons32_print("LENDER edges save %u restore %u\n", saved, resume_edges);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
