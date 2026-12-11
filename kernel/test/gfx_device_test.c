/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include "../gfx_device.h"
#include "../irq_span.h"
#include "../seq_internal.h"
#include "../vcon.h"

#include <cons32_gfx2.h>

/* The kernel's device layer (kernel/gfx_device*.c, spec/abi/kernel-v9.md). Detection runs on both
 * machines; the other tests are V2's and pass at once on a V1 machine, whose behaviour the
 * existing graphics tests cover. make test-kernel-v2 runs them on a V2 machine. */

#define SYSTEM_FEATURES 0xF005E018u
#define ORIGIN CONS32_PACK_XY(-4, 2)
#define CLIP_ORIGIN CONS32_PACK_XY(8, 6)
#define CLIP_SIZE CONS32_PACK_XY(613, 409)
#define FILL_BASE 0x600000u /* VRAM no display page uses: the kernel v8 save reserve */
#define FILL_SIZE CONS32_PACK_XY(1024, 512)
#define FILL_OP 0x35000020u /* FILL with the transfer descriptor in slot 32 */
#define SURFACE_8BPP_VALID 0x80000003u
#define STEP_CLOCKS 4000u /* a lock span's step, as the borrow's (graphics_lend.c) */
#define OWNER_EXIT 23
#define LOG_WIDTH 80
#define LOG_LINE "graphics: the device has not settled in 64 frames; still waiting"

bool test_gfx_device_detect(void)
{
    uint32_t features = 0;

    if (seq_available()) {
        __builtin_mmio_read32((const volatile uint32_t *)SYSTEM_FEATURES, &features);
    }
    return gfx_device_v2 == ((features & CONS32_FEATURE_GRAPHICS_V2) != 0);
}

static void prepare_console(void)
{
    *CONS32_MODE = 1;
    *CONS32_VIDEO_RASTER = 0;
    *CONS32_PRESENT_CONTROL = 0;
    *CONS32_PRESENT_ORIGIN = ORIGIN;
    *CONS32_PRESENT_CLIP_ORIGIN = CLIP_ORIGIN;
    *CONS32_PRESENT_CLIP_SIZE = CLIP_SIZE;
    *CONS32_PRESENT_KEY = 15;
}

static bool console_restored(void)
{
    return *CONS32_MODE == 1 && *CONS32_VIDEO_RASTER == 0 && *CONS32_PRESENT_CONTROL == 0 &&
           *CONS32_PRESENT_ORIGIN == ORIGIN && *CONS32_PRESENT_CLIP_ORIGIN == CLIP_ORIGIN &&
           *CONS32_PRESENT_CLIP_SIZE == CLIP_SIZE && *CONS32_PRESENT_KEY == 15;
}

static bool regions_reset(void)
{
    return *CONS32_REGION(0, 0) == 0 && *CONS32_REGION(0, 1) == CONS32_PACK_XY(1024, 768) &&
           *CONS32_REGION(1, 1) == 0;
}

/* A V2 owner that runs ONCE with STOP clear, shows its glyph plane, moves region 0 and 1 and
 * writes its own seven display registers, then exits. */
static void v2_owner(void)
{
    if (GraphicsAcquire() != 0) {
        TaskExit(90);
    }
    *CONS32_GFX2_CONTROL = CONS32_GFX2_ONCE;
    *CONS32_GLYPH_CONTROL = 1;
    *CONS32_REGION(0, 1) = CONS32_PACK_XY(640, 480);
    *CONS32_REGION(1, 1) = CONS32_PACK_XY(16, 16);
    *CONS32_MODE = 0;
    *CONS32_VIDEO_RASTER = 1;
    *CONS32_PRESENT_CONTROL = 3;
    *CONS32_PRESENT_ORIGIN = CONS32_PACK_XY(43, 42);
    *CONS32_PRESENT_CLIP_ORIGIN = 0;
    *CONS32_PRESENT_CLIP_SIZE = CONS32_PACK_XY(1024, 768);
    *CONS32_PRESENT_KEY = 220;
    TaskExit(OWNER_EXIT);
}

static void acquirer(void)
{
    TaskExit(GraphicsAcquire());
}

static int32_t run_task(void (*fn)(void), const char *name)
{
    int32_t id = TaskSpawnFn(fn, name, TASK_BACKGROUND, 1);

    return id > 0 ? TaskWait(id) : -100;
}

bool test_gfx_device_release_v2(void)
{
    if (!gfx_device_v2) {
        return true;
    }
    prepare_console();
    *CONS32_GLYPH_CONTROL = 0;
    if (run_task(&v2_owner, "v2owner") != OWNER_EXIT) {
        return false;
    }
    bool released = (*CONS32_GFX2_CONTROL & CONS32_GFX2_STOP) != 0 &&
                    *CONS32_GLYPH_CONTROL == 0 && regions_reset() && console_restored();
    return released && run_task(&acquirer, "acquirer") == 0;
}

/* Builds and commits one FILL of 1024 x 512 bytes at FILL_BASE, about 598,000 edges: FRAME_BASE
 * 64, the FILL's 1 + 32 + 8 x 512 + 2 x 262,144, END 1, L_FRAME 4,096 and 524,288 / 8 bytes. It
 * starts at the first vertical blank after control is written, so ONCE runs it once and 0 every
 * vertical blank. False when the device does not accept it. */
static bool commit_fill(uint32_t control)
{
    volatile uint32_t *surface = CONS32_GFX2_SLOT(1);
    volatile uint32_t *fill = CONS32_GFX2_SLOT(32);

    gfx_device_zero_set();
    surface[0] = FILL_BASE;
    surface[1] = FILL_SIZE;
    surface[2] = 1024u;
    surface[3] = SURFACE_8BPP_VALID;
    fill[1] = 1;
    fill[6] = FILL_SIZE;
    fill[7] = 7;
    CONS32_GFX2_LIST[0] = FILL_OP;
    *CONS32_GFX2_CONTROL = CONS32_GFX2_STOP | CONS32_GFX2_ONCE;
    *CONS32_GFX2_COMMIT = 1;
    while (CONS32_GFX2_COMMIT_STATE(*CONS32_GFX2_STATUS) == CONS32_GFX2_COMMIT_VALIDATING) {
        TaskYield();
    }
    if (CONS32_GFX2_COMMIT_STATE(*CONS32_GFX2_STATUS) != CONS32_GFX2_COMMIT_PENDING) {
        return false;
    }
    *CONS32_GFX2_CONTROL = control;
    return true;
}

/* The settle of a device that never quiets, printing on a console of LOG_WIDTH x 3: false, with
 * ruling K5's line on the first row and nothing on the second. */
static bool settle_logs_once(void)
{
    uint8_t cells[LOG_WIDTH * 3 * VCON_CELL_BYTES];
    Task *self = sched_current();
    VConsole *saved = self->vcon;
    int32_t id = ConCreate(LOG_WIDTH, 3);

    if (id <= 0) {
        return false;
    }
    self->vcon = vcon_get(id);
    bool settled = gfx_device_settle();
    self->vcon = saved;
    ConCells(id, cells, sizeof cells);
    bool once = cells[LOG_WIDTH * VCON_CELL_BYTES] != LOG_LINE[0];
    for (uint32_t i = 0; LOG_LINE[i] != '\0'; i++) {
        once = once && cells[i * VCON_CELL_BYTES] == (uint8_t)LOG_LINE[i];
    }
    return ConFree(id) == 0 && !settled && once;
}

/* A frame of about 598,000 edges runs: the settle returns true after its publication, not before.
 * A list that runs at every vertical blank never lets the device be quiet: false after 64 blanks,
 * with one line printed, and quiet once a release has stopped it. */
bool test_gfx_device_settle_v2(void)
{
    if (!gfx_device_v2) {
        return true;
    }
    uint32_t published = *CONS32_GFX2_FRAME_PUBLISHED;
    if (!commit_fill(CONS32_GFX2_ONCE)) {
        return false;
    }
    WaitFrame();
    bool running = !gfx_device_quiet() && *CONS32_GFX2_FRAME_PUBLISHED == published;
    bool once = gfx_device_settle() && *CONS32_GFX2_FRAME_PUBLISHED == published + 1u;
    if (!running || !once || !commit_fill(0)) {
        return false;
    }
    bool free_running = settle_logs_once();
    gfx_device_release();
    bool stopped = gfx_device_settle() && gfx_device_quiet();
    gfx_device_zero_set();
    return free_running && stopped;
}

static bool bank_zero(volatile uint32_t *bank, uint32_t words)
{
    for (uint32_t i = 0; i < words; i++) {
        if (bank[i] != 0) {
            return false;
        }
    }
    return true;
}

/* The clocks of one zero step with interrupts off. */
static uint32_t step_clocks(void)
{
    uint32_t start, end;

    kernel_lock();
    SPAN_CLOCK(start);
    gfx_v2_zero_step(CONS32_GFX2_SLOT(0), GFX_ZERO_STEP_WORDS);
    SPAN_CLOCK(end);
    kernel_unlock();
    return end - start;
}

bool test_gfx_device_zero_set(void)
{
    if (!gfx_device_v2) {
        return true;
    }
    uint32_t clocks = step_clocks();

    CONS32_GFX2_SLOT(0)[0] = 0xA5u;
    CONS32_GFX2_SLOT(100)[7] = 0xA5u;
    CONS32_GFX2_SLOT(255)[15] = 0xA5u;
    CONS32_GFX2_LIST[0] = 0xA5u;
    CONS32_GFX2_LIST[1023] = 0xA5u;
    gfx_device_zero_set();
    return clocks < STEP_CLOCKS &&
           bank_zero(CONS32_GFX2_SLOT(0), CONS32_GFX2_SLOTS * CONS32_GFX2_SLOT_WORDS) &&
           bank_zero(CONS32_GFX2_LIST, CONS32_GFX2_LIST_WORDS);
}

/* A graphics job that claims 4,096 bytes of Blitter scratch, by the graphics owner, opened by
 * prepare (SeqPrepareGraphics) or not (SeqOpen): 1 for a handle, closed again, else the result. */
static int32_t open_scratch(bool prepared)
{
    static const uint32_t list[] = {0x50000003u, 0, 0, 0};
    static const uint32_t data[] = {0};
    SeqConfig config = {list, 2, NULL, 0, 4, SEQ_AUTH_GRAPHICS, 0, 4096u};

    config.scratch_base = (uint32_t)CONS32_BLIT_SCRATCH;
    int32_t handle = prepared ? SeqPrepareGraphics(&config, data) : SeqOpen(&config);
    if (handle > 0) {
        SeqClose((uint32_t)handle);
        return 1;
    }
    return handle;
}

/* Exits with 1 when both opens give expect, else 90. */
static void scratch_job(void)
{
    int32_t expect = gfx_device_v2 ? KERR_INVALID : 1;

    if (GraphicsAcquire() != 0) {
        TaskExit(90);
    }
    TaskExit(open_scratch(false) == expect && open_scratch(true) == expect ? 1 : 90);
}

/* Ruling K17: -4 on V2, and on V1 what the job gets today. A prepared job is not started at its
 * open, so its -4 on V2 is the kernel's and not the device's refusal. */
bool test_gfx_device_seq_scratch(void)
{
    if (!seq_available()) {
        return true;
    }
    return run_task(&scratch_job, "scratch") == 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
