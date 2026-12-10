/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_list_video_test.h"

#include "../../hardware/devices/gfx2_internal.h"

/* A contract-9 CPU parked in Interrupt_Wait over a V2 machine with an upload draining, a copy
 * window open and a frame RUNNING. One batched run, which skips quiet edges, and the same edges
 * stepped one at a time leave identical CPU, RAM and device state at every checkpoint, across
 * drain edges, the end of the copy window, a completion edge and the vertical-blank
 * publish and start. */

#define V2_BYTES UINT32_C(53095296)
#define EDGES UINT32_C(600000)
#define PAGE (CONS32_VIDEO_BASE)
#define UPLOAD_WINDOW UINT32_C(0xf0270000)
#define PUSHED_WORDS 5

static void bus_write(Bench *bench, uint32_t address, uint32_t value)
{
    uint64_t reply = cons32_devices_bus(bench->devices, CONS32_BUS_WRITE, address, value, 15);
    assert(reply == CONS32_BUS_READY);
}

static void device_edge(Bench *bench)
{
    cons32_devices_tick(bench->devices);
}

static uint32_t gfx_word(const Bench *bench, uint32_t word)
{
    return le_read(bench->devices + CONS32_V2_GFX_WORDS_OFFSET + 4 * word);
}

static void v2_bench(Bench *bench)
{
    video_list_bench(bench);
    free(bench->devices);
    bench->devices = calloc(V2_BYTES, 1);
    assert(bench->devices != NULL);
    assert(cons32_devices_configure(bench->devices, V2_BYTES, CONS32_GRAPHICS_V2, 65536, 16384,
                                    32768, 16777216) == V2_BYTES);
    cons32_devices_reset(bench->devices, CONS32_RAM_BYTES);
    assert(cons32_cpu_configure(bench->cpu, 9) == 1);
}

static void park(Bench *bench)
{
    Cpu *cpu = bench->cpu;
    cpu->exec.mir = MICRO_WAIT_IRQ_WORD;
    assert(cons32_decode(cpu->exec.mir, &cpu->exec.decoded));
    cpu->exec.ie = 1;
    cpu->fetch.native_mode = 1;
    assert(list_bench_step(bench, NULL) == CONS32_RETIRED);
    assert(cpu->exec.phase == CONS32_INTERRUPT_WAIT);
}

/* A frame RUNNING, a window open and PUSHED_WORDS draining, all before a vertical blank. */
static void prepare(Bench *bench)
{
    uint32_t edges = (16000000 - le_read(bench->devices + CONS32_V2_VIDEO_OFFSET + 4 * 25) + 59) / 60;
    bus_write(bench, PAGE + 0x304, 0);
    for (uint32_t i = 0; i < edges + 100; i++) {
        device_edge(bench);
    }
    assert(gfx_word(bench, GFX2_FRAME_STATE) == GFX2_FRAME_RUNNING);
    bus_write(bench, PAGE + 0x340, 0);
    bus_write(bench, PAGE + 0x344, 4096);
    bus_write(bench, PAGE + 0x348, 1);
    bus_write(bench, PAGE + 0x30c, 1);
    for (uint32_t i = 0; i < PUSHED_WORDS; i++) {
        uint64_t reply = cons32_video_bus(bench->devices, CONS32_BUS_WRITE, UPLOAD_WINDOW, i, 15, 1);
        assert(reply == CONS32_BUS_READY);
        device_edge(bench);
    }
    assert(gfx_word(bench, GFX2_COPY_WINDOW) != 0 && gfx_word(bench, GFX2_UPLOAD_NEXT_DRAIN) != 0);
    assert(cons32_machine_state_valid(bench->cpu, bench->devices, CONS32_RAM_BYTES));
    reg_write(bench->devices, IRQ_ENABLE, 0);
}

static void same_state(const Bench *a, const Bench *b)
{
    assert(memcmp(a->cpu, b->cpu, cons32_cpu_size()) == 0);
    assert(memcmp(a->ram, b->ram, CONS32_RAM_BYTES) == 0);
    assert(memcmp(a->devices, b->devices, V2_BYTES) == 0);
}

static void clone(Bench *to, const Bench *from)
{
    memcpy(to->cpu, from->cpu, cons32_cpu_size());
    memcpy(to->ram, from->ram, CONS32_RAM_BYTES);
    memcpy(to->devices, from->devices, V2_BYTES);
}

/* Runs both benches for count edges and compares them. */
static void advance(Bench *step, Bench *run, uint32_t count)
{
    uint32_t event = CONS32_IDLE;
    for (uint32_t i = 0; i < count; i++) {
        event = list_bench_step(step, NULL);
        assert(event != CONS32_TRAPPED);
    }
    uint32_t clocks = 0;
    uint32_t retired = 0;
    assert(cons32_machine_run(run->cpu, run->ram, run->rom, CONS32_RAM_BYTES, run->devices, count,
                              1, &clocks, &retired) == event);
    assert(clocks == count && retired == 0);
    same_state(step, run);
}

/* Chunks of one edge, around the drain distances and the window and frame lengths, and long
 * spans, so a checkpoint lands before, on and after each scheduled event. */
static void checkpoints(Bench *step, Bench *run)
{
    static const uint32_t chunks[] = {1, 1, 2, 1, 3, 5, 7, 4, 4000, 1, 90, 1, 1, 1, 1000, 8,
                                      361, 5119, 1, 2, 77, 100000, 1, 1, 3, 20000, 4097, 1, 2};
    uint32_t done = 0;
    for (uint32_t i = 0; done < EDGES; i++) {
        uint32_t chunk = chunks[i % (sizeof chunks / sizeof *chunks)];
        chunk = chunk > EDGES - done ? EDGES - done : chunk;
        advance(step, run, chunk);
        done += chunk;
    }
}

static void machine_run_matches_step(void)
{
    Bench step, run;
    v2_bench(&step);
    v2_bench(&run);
    park(&step);
    prepare(&step);
    clone(&run, &step);
    uint32_t started = gfx_word(&step, GFX2_FRAME_STARTED);
    checkpoints(&step, &run);
    /* The window ended, the upload finished, the frame completed and the vertical blank passed. */
    assert(gfx_word(&step, GFX2_COPY_WINDOW) == 0 && gfx_word(&step, GFX2_UPLOAD_NEXT_DRAIN) == 0);
    assert(gfx_word(&step, GFX2_UPLOAD_DRAINED) == PUSHED_WORDS);
    assert(gfx_word(&step, GFX2_FRAME_STARTED) > started && gfx_word(&step, GFX2_FRAME_PUBLISHED) > 0);
    assert(cons32_machine_state_valid(run.cpu, run.devices, CONS32_RAM_BYTES));
    bench_free(&run);
    bench_free(&step);
}

void test_cpu_gfx2_quiet(void)
{
    machine_run_matches_step();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
