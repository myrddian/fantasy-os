/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_gfx2_replay_bench.h"

#include "refresh.h"

/* Exact replay of the upload and refresh states (snapshot format v19, §Exact replay): an upload
 * OPEN at FIFO levels 0, 1 and 16, DRAINING at each drain distance, a CPU push held by the full
 * FIFO, and the REFRESH_AGE values around a forced refresh. A frame runs throughout. The CPU
 * parks for the OPEN and DRAINING forks, so the batched runs skip quiet edges. */

#define UPLOAD_WORDS 64u
#define RAM_WORD UINT32_C(0x800)

static void replay_upload_open(void)
{
    Bench bench;
    replay_running(&bench);
    replay_open(&bench, REPLAY_FREE_PAGE, 4 * UPLOAD_WORDS);
    replay_park(&bench);
    replay_check(&bench, REPLAY_EDGES);
    replay_push(&bench, 0x11);
    assert(replay_word(&bench, GFX2_UPLOAD_LEVEL) == 1);
    replay_check(&bench, REPLAY_EDGES);
    uint32_t pushed = 1;
    while (replay_word(&bench, GFX2_UPLOAD_LEVEL) < GFX2_UPLOAD_FIFO_WORDS) {
        replay_push(&bench, 0x11 + pushed++);
    }
    assert(replay_word(&bench, GFX2_UPLOAD_STATE) == GFX2_UPLOAD_OPEN);
    replay_check(&bench, REPLAY_EDGES);
    bench_free(&bench);
}

/* Four words pushed, the last of them filling the length: DRAINING, forked at each distance. */
static void replay_upload_draining(void)
{
    Bench bench;
    replay_running(&bench);
    replay_open(&bench, REPLAY_FREE_PAGE, 16);
    replay_park(&bench);
    for (uint32_t i = 0; i < 4; i++) {
        replay_push(&bench, UINT32_C(0xd0000000) + i);
    }
    assert(replay_word(&bench, GFX2_UPLOAD_STATE) == GFX2_UPLOAD_DRAINING);
    for (uint32_t distance = 0; distance < 2; distance++) {
        replay_until(&bench, GFX2_UPLOAD_NEXT_DRAIN, 2 - distance, 2);
        assert(replay_word(&bench, GFX2_UPLOAD_STATE) == GFX2_UPLOAD_DRAINING);
        replay_check(&bench, REPLAY_EDGES);
    }
    bench_free(&bench);
}

/* The FIFO kept full by the host while the CPU's push is latched: forked once the CPU has been
 * presented and told to wait with sixteen words queued. */
static void replay_upload_held(void)
{
    Bench bench;
    replay_running(&bench);
    replay_open(&bench, REPLAY_FREE_PAGE, 4 * UPLOAD_WORDS);
    uint32_t pushed = 0;
    while (replay_word(&bench, GFX2_UPLOAD_LEVEL) < GFX2_UPLOAD_FIFO_WORDS) {
        replay_push(&bench, pushed++);
    }
    video_list_begin_write(&bench, REPLAY_UPLOAD_WINDOW, UINT32_C(0xc0ffee));
    bool held = false;
    for (uint32_t i = 0; i < 16 && !held; i++) {
        if (replay_word(&bench, GFX2_UPLOAD_LEVEL) < GFX2_UPLOAD_FIFO_WORDS) {
            assert(cons32_video_bus(bench.devices, CONS32_BUS_WRITE, REPLAY_UPLOAD_WINDOW,
                                    pushed++, 15, 1) == CONS32_BUS_READY);
        }
        uint32_t bus[8];
        assert(list_bench_step(&bench, bus) != CONS32_TRAPPED);
        held = bus[0] == CONS32_BUS_WRITE && bus[1] == REPLAY_UPLOAD_WINDOW && bus[5] == 1 &&
               (bus[7] & 1) == 0 && replay_word(&bench, GFX2_UPLOAD_LEVEL) == 16;
    }
    assert(held);
    replay_check(&bench, REPLAY_EDGES);
    bench_free(&bench);
}

/* Refresh edges on machine 0 and whether the first edge after the fork was a forced stall. */
typedef struct {
    uint32_t refreshes, first_age;
    uint64_t stalls;
} Refreshes;

static void watch_refresh(void *context, uint32_t edge, uint32_t event, const uint32_t *bus,
                          const ReplayMachine *machine)
{
    Refreshes *seen = context;
    const Cpu *cpu = machine->cpu;
    (void)event;
    (void)bus;
    seen->refreshes += cpu->refresh_age == 0;
    if (edge == 0) {
        seen->first_age = cpu->refresh_age;
        seen->stalls = cpu->refresh_stall_edges;
    }
}

static void replay_refresh_fork(const Bench *bench, uint32_t age)
{
    const Cpu *cpu = bench->cpu;
    assert(cpu->refresh_age == age);
    Refreshes seen = {0, UINT32_MAX, 0};
    uint64_t stalls = cpu->refresh_stall_edges;
    Replay replay;
    replay_fork(&replay, bench);
    replay.watch = watch_refresh;
    replay.context = &seen;
    replay_run(&replay, REPLAY_EDGES);
    /* A saturated bus is refreshed by force at least every 115 edges. */
    assert(seen.refreshes >= REPLAY_EDGES / 115);
    if (age >= REFRESH_DEADLINE - 1) {
        assert(seen.first_age == 0 && seen.stalls == stalls + (age == REFRESH_DEADLINE - 1));
    }
    replay_free(&replay);
}

static void replay_until_age(Bench *bench, uint32_t age, uint32_t limit)
{
    const Cpu *cpu = bench->cpu;
    for (uint32_t i = 0; i < limit && cpu->refresh_age != age; i++) {
        replay_steps(bench, 1);
    }
    assert(cpu->refresh_age == age);
}

/* RAM loads back to back: REFRESH_AGE 0, 63 and 111, the edge before a forced refresh that
 * denies the next load. */
static void replay_refresh_loads(void)
{
    static const uint32_t ages[] = {0, 63, REFRESH_DEADLINE - 1};
    Bench bench;
    replay_running(&bench);
    replay_loop(&bench, REPLAY_LOAD_LOOP, RAM_WORD, 0);
    for (uint32_t i = 0; i < sizeof ages / sizeof *ages; i++) {
        replay_until_age(&bench, ages[i], 4 * REFRESH_DEADLINE);
        replay_refresh_fork(&bench, ages[i]);
    }
    bench_free(&bench);
}

/* Working-bank stores inside a copy window hold the latch for three presented edges, so the age
 * passes the deadline. The longest a v9 access holds the latch leaves 113 as the highest age a
 * run stores; 114, the highest a snapshot may hold, is set on that state. */
static void replay_refresh_bank(void)
{
    Bench bench;
    replay_running(&bench);
    replay_put_set(&bench, 0xa5);
    replay_cpu_reg(&bench, REPLAY_COMMIT, 1);
    /* Each store is a latch edge and three presented edges. Started on an age of 2 modulo 4, the
     * latch edge of one store falls on age 111 and the store's waits on 112 and 113. */
    while (((Cpu *)bench.cpu)->refresh_age % 4 != 2) {
        replay_steps(&bench, 1);
    }
    replay_loop(&bench, REPLAY_STORE_LOOP, GFX2_DESCRIPTOR_BANK + 64 * 100, 0x77);
    replay_until_age(&bench, REFRESH_DEADLINE + 1, REFRESH_DEADLINE);
    assert(replay_word(&bench, GFX2_LONG_ACCESS) == 1);
    replay_refresh_fork(&bench, REFRESH_DEADLINE + 1);
    ((Cpu *)bench.cpu)->refresh_age = REFRESH_DEADLINE + 2;
    replay_refresh_fork(&bench, REFRESH_DEADLINE + 2);
    bench_free(&bench);
}

void test_cpu_gfx2_replay_bus(void)
{
    replay_upload_open();
    replay_upload_draining();
    replay_upload_held();
    replay_refresh_loads();
    replay_refresh_bank();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
