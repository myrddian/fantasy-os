/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_list_video_test.h"

/* The Graphics V2 copy window ends on the same edge in a batched run, which skips quiet edges,
 * and in a run stepped edge by edge. */

#define V2_BYTES UINT32_C(53095296)
#define COMMIT_STATE_WORD 2
#define COPY_WINDOW_WORD 16

static uint8_t *v2_devices(void)
{
    uint8_t *devices = calloc(V2_BYTES, 1);
    assert(devices != NULL);
    assert(cons32_devices_configure(devices, V2_BYTES, CONS32_GRAPHICS_V2, 65536, 16384, 32768,
                                    16777216) == V2_BYTES);
    cons32_devices_reset(devices, CONS32_RAM_BYTES);
    return devices;
}

static uint32_t gfx_word(const uint8_t *devices, uint32_t word)
{
    return le_read(devices + CONS32_V2_GFX_WORDS_OFFSET + 4 * word);
}

static void clone(Bench *to, const Bench *from)
{
    memcpy(to->cpu, from->cpu, cons32_cpu_size());
    memcpy(to->ram, from->ram, CONS32_RAM_BYTES);
    memcpy(to->devices, from->devices, V2_BYTES);
}

static void v2_bench(Bench *bench)
{
    video_list_bench(bench);
    free(bench->devices);
    bench->devices = v2_devices();
    assert(cons32_cpu_configure(bench->cpu, 9) == 1);
}

/* Edges until the commit leaves VALIDATING, stepped one at a time. */
static uint32_t stepped_edges(Bench *bench)
{
    uint32_t edges = 0;
    while (gfx_word(bench->devices, COMMIT_STATE_WORD) == 1) {
        assert(list_bench_step(bench, NULL) != CONS32_TRAPPED);
        edges++;
        assert(edges <= 6000);
    }
    return edges;
}

static void batched_matches(const Bench *start, uint32_t edges)
{
    Bench batch;
    v2_bench(&batch);
    clone(&batch, start);
    uint32_t clocks = 0;
    uint32_t retired = 0;
    (void)cons32_machine_run(batch.cpu, batch.ram, batch.rom, CONS32_RAM_BYTES, batch.devices,
                             edges - 1, 1, &clocks, &retired);
    assert(clocks == edges - 1 && gfx_word(batch.devices, COMMIT_STATE_WORD) == 1);
    (void)cons32_machine_run(batch.cpu, batch.ram, batch.rom, CONS32_RAM_BYTES, batch.devices, 1,
                             1, &clocks, &retired);
    assert(gfx_word(batch.devices, COMMIT_STATE_WORD) == 2);
    bench_free(&batch);
}

static void commit_by_cpu(void)
{
    Bench scalar;
    v2_bench(&scalar);
    assert(video_list_cpu_write(&scalar, VIDEO_REG(0x30c), 1) == CONS32_BUS_READY);
    assert(gfx_word(scalar.devices, COPY_WINDOW_WORD) == 5120);
    assert(cons32_machine_state_valid(scalar.cpu, scalar.devices, CONS32_RAM_BYTES));
    Bench start;
    v2_bench(&start);
    clone(&start, &scalar);
    assert(stepped_edges(&scalar) == 5120);
    batched_matches(&start, 5120);
    bench_free(&start);
    bench_free(&scalar);
}

/* A COMMIT transaction whose edge has not ticked: never restorable, yet run the same both ways. */
static void inside_an_edge(void)
{
    Bench scalar;
    v2_bench(&scalar);
    assert(cons32_devices_bus(scalar.devices, CONS32_BUS_WRITE, VIDEO_REG(0x30c), 1, 15) ==
           CONS32_BUS_READY);
    assert(gfx_word(scalar.devices, COPY_WINDOW_WORD) == 0);
    assert(cons32_devices_valid(scalar.devices) == 1);
    assert(!cons32_machine_state_valid(scalar.cpu, scalar.devices, CONS32_RAM_BYTES));
    Bench start;
    v2_bench(&start);
    clone(&start, &scalar);
    assert(stepped_edges(&scalar) == 5121);
    batched_matches(&start, 5121);
    bench_free(&start);
    bench_free(&scalar);
}

void test_cpu_gfx2_window(void)
{
    commit_by_cpu();
    inside_an_edge();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
