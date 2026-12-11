/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_gfx2_replay_bench.h"

/* Exact replay of the commit and frame states (snapshot format v19, §Exact replay): inside a
 * copy window, after a GRAPHICS_RELEASE in it, with a bank access decided in it, with a frame
 * RUNNING or COMPLETE with and without a commit PENDING, and with a start DEFERRED. Every fork
 * replays REPLAY_EDGES edges, which cross at least two vertical blanks. */

#define BANK_WORD (GFX2_DESCRIPTOR_BANK + 64 * 100)
#define FRAME_START_BIT (UINT32_C(1) << IRQ_FRAME_START)
#define PUBLISHED_BIT (UINT32_C(1) << IRQ_FRAME_PUBLISHED)

/* Forks 1, 2,560 and 5,119 edges after a COMMIT made while a frame runs. The CPU parks on the
 * first of those edges, so the batched runs skip quiet edges. */
static void replay_copy_window_edges(void)
{
    static const uint32_t after[] = {1, 2560, 5119};
    Bench bench;
    replay_running(&bench);
    replay_put_set(&bench, 0xa5);
    replay_cpu_reg(&bench, REPLAY_COMMIT, 1);
    assert(replay_word(&bench, GFX2_COPY_WINDOW) == GFX2_BANK_COPY_EDGES);
    replay_park(&bench);
    uint32_t done = 1;
    for (uint32_t i = 0; i < sizeof after / sizeof *after; i++) {
        replay_steps(&bench, after[i] - done);
        done = after[i];
        assert(replay_word(&bench, GFX2_COPY_WINDOW) == GFX2_BANK_COPY_EDGES - done);
        assert(replay_word(&bench, GFX2_COMMIT_STATE) == GFX2_COMMIT_VALIDATING);
        replay_check(&bench, REPLAY_EDGES);
    }
    bench_free(&bench);
}

/* A refused set committed, then GRAPHICS_RELEASE written inside its window: the fork holds word
 * 17, and the window ends with the commit discarded and no COMMIT_RESULT. */
static void replay_copy_window_release(void)
{
    Bench bench;
    replay_running(&bench);
    replay_put_set(&bench, 0xa5);
    gfx2_put_list(bench.devices, 0, UINT32_C(0xff000000));
    replay_cpu_reg(&bench, REPLAY_COMMIT, 1);
    replay_steps(&bench, 100);
    uint32_t result = replay_word(&bench, GFX2_COMMIT_RESULT);
    uint32_t refusals = replay_word(&bench, GFX2_COMMIT_REFUSALS);
    replay_cpu_reg(&bench, REPLAY_RELEASE, 1);
    replay_steps(&bench, 1);
    assert(replay_word(&bench, GFX2_RELEASE_IN_WINDOW) == 1);
    assert(replay_word(&bench, GFX2_COMMIT_STATE) == GFX2_COMMIT_VALIDATING);

    Replay replay;
    replay_fork(&replay, &bench);
    replay_run(&replay, REPLAY_EDGES);
    const uint8_t *devices = replay.machine[1].devices;
    assert(gfx2_word(devices, GFX2_COMMIT_STATE) == GFX2_COMMIT_NONE);
    assert(gfx2_word(devices, GFX2_RELEASE_IN_WINDOW) == 0);
    assert(gfx2_word(devices, GFX2_COMMIT_RESULT) == result);
    assert(gfx2_word(devices, GFX2_COMMIT_REFUSALS) == refusals);
    replay_free(&replay);
    bench_free(&bench);
}

/* The edge on which the bank write completes and the waits it took. */
typedef struct {
    uint32_t edge, waited, window;
} BankWrite;

static void watch_bank_write(void *context, uint32_t edge, uint32_t event, const uint32_t *bus,
                             const ReplayMachine *machine)
{
    BankWrite *write = context;
    (void)event;
    if (bus[0] == CONS32_BUS_WRITE && bus[1] == BANK_WORD && (bus[7] & 1) != 0) {
        *write = (BankWrite){edge, bus[4], gfx2_word(machine->devices, GFX2_COPY_WINDOW)};
    }
}

/* A working-bank write first presented inside the window, forked with word 18 set: latched one
 * edge before the window ends (distance 1), and on the edge after it ends (distance 0). In both
 * machines the write completes on the first edge after the fork with two wait edges. */
static void replay_long_access(uint32_t distance)
{
    Bench bench;
    replay_running(&bench);
    replay_put_set(&bench, 0xa5);
    replay_cpu_reg(&bench, REPLAY_COMMIT, 1);
    replay_until(&bench, GFX2_COPY_WINDOW, distance + 3, GFX2_BANK_COPY_EDGES);
    video_list_begin_write(&bench, BANK_WORD, UINT32_C(0x600df00d));
    replay_steps(&bench, 3);
    const Cpu *cpu = bench.cpu;
    assert(replay_word(&bench, GFX2_COPY_WINDOW) == distance);
    assert(replay_word(&bench, GFX2_LONG_ACCESS) == 1);
    assert(cpu->bus.command == CONS32_BUS_WRITE && cpu->bus.address == BANK_WORD);

    BankWrite write = {UINT32_MAX, 0, 0};
    Replay replay;
    replay_fork(&replay, &bench);
    replay.watch = watch_bank_write;
    replay.context = &write;
    replay_run(&replay, REPLAY_EDGES);
    assert(write.edge == 0 && write.waited == 2 && write.window == 0);
    assert(gfx2_word(replay.machine[1].devices, GFX2_LONG_ACCESS) == 0);
    replay_free(&replay);
    bench_free(&bench);
}

/* Publications seen on machine 0: each flips the raster front index and raises source 10 on its
 * edge. Nothing acknowledges the source, so bit 10 is set exactly when it was set at the fork or
 * a publication has been seen. */
typedef struct {
    uint32_t published, front, count;
    bool raised;
} Publications;

static void watch_publications(void *context, uint32_t edge, uint32_t event,
                               const uint32_t *bus, const ReplayMachine *machine)
{
    Publications *seen = context;
    (void)edge;
    (void)event;
    (void)bus;
    uint32_t published = gfx2_word(machine->devices, GFX2_FRAME_PUBLISHED);
    uint32_t front = gfx2_word(machine->devices, GFX2_RASTER_FRONT);
    if (published != seen->published) {
        assert(published == seen->published + 1 && front != seen->front);
        seen->count++;
    } else {
        assert(front == seen->front);
    }
    bool raised = (reg_read(machine->devices, IRQ_PENDING) & PUBLISHED_BIT) != 0;
    assert(raised == (seen->raised || seen->count != 0));
    seen->published = published;
    seen->front = front;
}

static void replay_frame_fork(const Bench *bench)
{
    Publications seen = {gfx2_word(bench->devices, GFX2_FRAME_PUBLISHED),
                         gfx2_word(bench->devices, GFX2_RASTER_FRONT), 0,
                         (reg_read(bench->devices, IRQ_PENDING) & PUBLISHED_BIT) != 0};
    Replay replay;
    replay_fork(&replay, bench);
    replay.watch = watch_publications;
    replay.context = &seen;
    replay_run(&replay, REPLAY_EDGES);
    assert(seen.count >= 2);
    uint32_t bits = FRAME_START_BIT | PUBLISHED_BIT;
    assert((reg_read(replay.machine[1].devices, IRQ_PENDING) & bits) == bits);
    replay_free(&replay);
}

/* Forks with the frame RUNNING at half its cost and at FRAME_REMAINING 1, COMPLETE one edge
 * before a vertical blank, and just after that vertical blank publishes it with source 10
 * pending, the CPU parked. With pending set, a second commit is PENDING behind it. */
static void replay_frame_states(bool pending)
{
    Bench bench;
    replay_running(&bench);
    reg_write(bench.devices, IRQ_PENDING, 0);
    if (pending) {
        replay_commit_set(&bench, 0xa5);
    }
    replay_park(&bench);
    uint32_t cost = replay_word(&bench, GFX2_FRAME_COST);
    assert(cost > 2 * (GFX2_BANK_COPY_EDGES + 1));
    replay_until(&bench, GFX2_FRAME_REMAINING, cost / 2, cost);
    replay_frame_fork(&bench);
    replay_until(&bench, GFX2_FRAME_REMAINING, 1, cost);
    assert(replay_word(&bench, GFX2_FRAME_STATE) == GFX2_FRAME_RUNNING);
    replay_frame_fork(&bench);
    replay_steps(&bench, gfx2_edges_to_vblank(bench.devices) - 1);
    assert(gfx2_edges_to_vblank(bench.devices) == 1);
    assert(replay_word(&bench, GFX2_FRAME_STATE) == GFX2_FRAME_COMPLETE);
    uint32_t commit = pending ? GFX2_COMMIT_PENDING : GFX2_COMMIT_NONE;
    assert(replay_word(&bench, GFX2_COMMIT_STATE) == commit);
    assert((reg_read(bench.devices, IRQ_PENDING) & PUBLISHED_BIT) == 0);
    replay_frame_fork(&bench);
    replay_steps(&bench, 1);
    assert(replay_word(&bench, GFX2_FRAME_PUBLISHED) == 1);
    assert(reg_read(bench.devices, IRQ_PENDING) & PUBLISHED_BIT);
    replay_frame_fork(&bench);
    bench_free(&bench);
}

/* An upload OPEN, opened before the COMMIT, into a page the pending set references defers its
 * start. The fork aborts the upload on the same edge in every machine, and the next vertical
 * blank starts the frame. */
static void replay_deferred(void)
{
    Bench bench;
    replay_v2_bench(&bench);
    replay_cpu_reg(&bench, REPLAY_CONTROL, GFX2_CONTROL_STOP);
    replay_open(&bench, REPLAY_SOURCE, 4096);
    replay_push(&bench, 1);
    replay_push(&bench, 2);
    replay_commit_set(&bench, 0x5a);
    replay_cpu_reg(&bench, REPLAY_CONTROL, 0);
    replay_until(&bench, GFX2_DEFERRED, 1, GFX2_VBLANK_EDGES + 1);
    replay_steps(&bench, 1);
    assert(replay_word(&bench, GFX2_FRAME_STATE) == GFX2_FRAME_IDLE);
    assert(replay_word(&bench, GFX2_UPLOAD_STATE) == GFX2_UPLOAD_OPEN);

    Replay replay;
    replay_fork(&replay, &bench);
    replay.store_edge = 1000;
    replay.store_address = VIDEO_REG(REPLAY_UPLOAD_CONTROL);
    replay.store_value = 2;
    replay_run(&replay, REPLAY_EDGES);
    const uint8_t *devices = replay.machine[1].devices;
    assert(gfx2_word(devices, GFX2_DEFERRED) == 0);
    assert(gfx2_word(devices, GFX2_UPLOAD_STATE) == GFX2_UPLOAD_IDLE);
    assert(gfx2_word(devices, GFX2_FRAME_STARTED) >= 2);
    replay_free(&replay);
    bench_free(&bench);
}

void test_cpu_gfx2_replay(void)
{
    replay_copy_window_edges();
    replay_copy_window_release();
    replay_long_access(1);
    replay_long_access(0);
    replay_frame_states(false);
    replay_frame_states(true);
    replay_deferred();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
