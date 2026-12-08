/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_gfx.h>
#include <kernel.h>

#include "../../../kernel/seq_abi.h"

enum { PALETTE_ENTRY = 17, TILE_FIRST = 2048, TILE_WORDS = 16384, SEQ_DONE = 9 };
#define OWNER_COLOR 0x123456u
#define QUEUED_COLOR 0x654321u
#define LESSEE_COLOR 0x317ac8u
#define TILE_MARK 0x87654321u
#define WAIT_EDGE 0x20000000u
#define PROGRAM "/BIN/TST/PREPLSE"
#define CHECK(ok) do { if (!(ok)) { Print("Prepared lease check failed at line %d\n", __LINE__); \
                                  return 1; } } while (0)
#define OK(call) CHECK((call) == CONS32_DEVICE_OK)

typedef int32_t (*OpenFn)(const SeqConfig *);
typedef int32_t (*JobFn)(uint32_t);
typedef int32_t (*StatusFn)(uint32_t, SeqStatusInfo *);

static uint32_t tile_words[TILE_WORDS];

/* A separately loaded application owns this LIBGFX session. It leaves the lease in place across
 * the prior owner's target blank and verifies its palette color stays set. */
static int32_t paint_scene(void)
{
    uint32_t rgb;
    for (uint32_t poll = 0; poll < 100u && SceneLessee() != TaskId(); poll++) {
        TaskSleep(10);
    }
    CHECK(SceneLessee() == TaskId());
    OK(gfx_open(CONS32_GFX_DEFAULT, 0));
    OK(gfx_scene_palette_set(PALETTE_ENTRY, LESSEE_COLOR));
    for (uint32_t frame = 0; frame < 28u; frame++) {
        OK(gfx_wait_frame(NULL));
    }
    OK(gfx_scene_palette_get(PALETTE_ENTRY, &rgb));
    CHECK(rgb == LESSEE_COLOR);
    OK(gfx_close());
    CHECK(SceneReturn() == 0);
    return 0;
}

static int32_t start_lessee(void)
{
    return TaskRunWith(PROGRAM, "paint", TASK_INTERACTIVE, 0);
}

static int32_t display_handoff(void)
{
    Cons32GfxDisplayBank bank;
    Cons32GfxPreparedStatus status;
    uint32_t job;
    int32_t child = start_lessee();

    CHECK(child > 0);
    OK(gfx_scene_palette_set(PALETTE_ENTRY, OWNER_COLOR));
    OK(gfx_display_capture(&bank));
    bank.palette[PALETTE_ENTRY] = QUEUED_COLOR;
    uint32_t target = *CONS32_VIDEO_FRAME + 24u;
    OK(gfx_display_prepare(&bank, target, &job));
    OK(gfx_prepared_start(job));
    for (uint32_t frame = 0; frame < 8u; frame++) {
        OK(gfx_wait_frame(NULL));
        OK(gfx_prepared_status(job, &status));
        if (status.state == CONS32_GFX_PREPARED_ARMED) {
            break;
        }
    }
    CHECK(status.state == CONS32_GFX_PREPARED_ARMED && !status.published);
    CHECK(SceneLease(child) == KERR_BUSY && SceneLessee() == 0);
    CHECK(CONS32_SCENE_PALETTE[PALETTE_ENTRY] == OWNER_COLOR);
    OK(gfx_prepared_close(job));
    CHECK(SceneLease(child) == 0);
    CHECK(TaskWait(child) == 0 && SceneLessee() == 0);
    CHECK((int32_t)(*CONS32_VIDEO_FRAME - target) >= 0);
    CHECK(CONS32_SCENE_PALETTE[PALETTE_ENTRY] == LESSEE_COLOR);
    Print("Prepared display lease handoff passed\n");
    return 0;
}

static int32_t tile_handoff(void)
{
    Cons32GfxPreparedStatus status;
    uint32_t job;
    int32_t child = start_lessee();

    CHECK(child > 0);
    tile_words[TILE_WORDS - 1u] = TILE_MARK;
    OK(gfx_tile_upload_prepare(TILE_FIRST, (const uint8_t *)tile_words, sizeof(tile_words), &job));
    OK(gfx_prepared_start(job));
    OK(gfx_prepared_status(job, &status));
    CHECK(status.state == CONS32_GFX_PREPARED_RUNNING && status.words < TILE_WORDS);
    CHECK(SceneLease(child) == KERR_BUSY && SceneLessee() == 0);
    OK(gfx_prepared_wait(job, 1000, &status));
    CHECK(status.state == CONS32_GFX_PREPARED_DONE && status.words == TILE_WORDS);
    CHECK(SceneLease(child) == 0);
    OK(gfx_prepared_close(job));
    CHECK(TaskWait(child) == 0 && SceneLessee() == 0);
    const volatile uint32_t *tiles = (const volatile uint32_t *)CONS32_TILE_RAM;
    CHECK(tiles[TILE_FIRST * 8u + TILE_WORDS - 1u] == TILE_MARK);
    Print("Prepared tile lease handoff passed\n");
    return 0;
}

static int32_t staged_handoff(void)
{
    OpenFn open_raw = (OpenFn)SymLookup("SeqOpen");
    JobFn start = (JobFn)SymLookup("SeqStartGraphics");
    JobFn close = (JobFn)SymLookup("SeqClose");
    StatusFn status_raw = (StatusFn)SymLookup("SeqStatus");
    Cons32GfxPreparedStatus status;
    SeqStatusInfo raw_state;
    uint32_t job;
    int32_t child = start_lessee();

    CHECK(child > 0 && open_raw && start && close && status_raw);
    const uint32_t list[] = {WAIT_EDGE, TimeEdges() + 16000000u, 0, 0};
    const SeqConfig config = {list, 2, NULL, 0, 0, SEQ_AUTH_GRAPHICS, 0, 0};
    int32_t raw = open_raw(&config);
    CHECK(raw > 0);
    OK(gfx_tile_upload_prepare(TILE_FIRST, (const uint8_t *)tile_words, 32u, &job));
    CHECK(SceneLease(child) == 0 && SceneLessee() == child);
    CHECK(gfx_prepared_start(job) == CONS32_GFX_REFUSED);
    CHECK(start(job) == KERR_BUSY);
    OK(gfx_prepared_status(job, &status));
    CHECK(status.state == CONS32_GFX_PREPARED_STAGED && status.words == 0);
    CHECK(status_raw((uint32_t)raw, &raw_state) == 0 && raw_state.state < SEQ_DONE);
    CHECK(TaskWait(child) == 0 && SceneLessee() == 0);
    CHECK(close((uint32_t)raw) == 0);
    OK(gfx_prepared_start(job));
    OK(gfx_prepared_wait(job, 1000, &status));
    CHECK(status.state == CONS32_GFX_PREPARED_DONE && status.words == 8u);
    OK(gfx_prepared_close(job));
    Print("Staged and raw jobs lease handoff passed\n");
    return 0;
}

int32_t main(int32_t argc, char **argv)
{
    if (argc > 1 && argv[1][0] == 'p') {
        return paint_scene();
    }
    OK(gfx_open(CONS32_GFX_BUFFERED_640, CONS32_GFX_TEXT_OVERLAY));
    int32_t failure = display_handoff() || tile_handoff() || staged_handoff();
    OK(gfx_close());
    return failure;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
