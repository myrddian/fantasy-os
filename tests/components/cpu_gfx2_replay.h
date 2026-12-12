/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_CPU_GFX2_REPLAY_H
#define CONS32_CPU_GFX2_REPLAY_H

#include "cpu_list_video_test.h"

#include "../../hardware/devices/gfx2_internal.h"

/* Exact replay (snapshot format v19, §Exact replay; plan ruling H10). A fork saves the CPU words
 * with cons32_cpu_save and copies RAM and the device array, which is payload v11 word for word,
 * and asserts the joint check. Four machines then continue from it:
 *
 *   0  the uninterrupted machine: the bench's own CPU, RAM and devices, copied byte for byte;
 *   1  restored with cons32_cpu_restore and stepped edge by edge beside machine 0, every edge's
 *      event, eight bus words, Graphics V2 words, IRQ_PENDING and REFRESH_AGE compared;
 *   2  restored and run with cons32_machine_run in batches that end on each checkpoint;
 *   3  restored and run with one cons32_machine_run over the whole span.
 *
 * At every checkpoint machines 0 to 2 are compared whole: the saved CPU words, RAM, the device
 * array and the composed frame. Machine 3 is compared at the end. */

#define REPLAY_EDGES UINT32_C(600000)
#define REPLAY_MACHINES 4
#define REPLAY_NO_STORE UINT32_MAX

typedef struct {
    void *cpu;
    uint8_t *ram, *devices;
} ReplayMachine;

/* Called after every stepped edge with machine 0, which machine 1 equals on that edge. */
typedef void (*ReplayWatch)(void *context, uint32_t edge, uint32_t event, const uint32_t *bus,
                            const ReplayMachine *machine);

typedef struct {
    ReplayMachine machine[REPLAY_MACHINES];
    const uint8_t *rom;
    uint32_t bytes;   /* The device array's size, from its configuration words. */
    uint32_t graphics; /* CONS32_GRAPHICS_V1 or CONS32_GRAPHICS_V2. */
    uint64_t *words;  /* The CPU block of the fork. */
    uint8_t *rgb[2];
    /* A CPU store started on every machine, between edges, store_edge edges after the fork:
     * the same write on the same edge everywhere. REPLAY_NO_STORE for none. */
    uint32_t store_edge, store_address, store_value;
    ReplayWatch watch;
    void *context;
} Replay;

static inline uint32_t replay_device_bytes(const uint8_t *devices)
{
    uint32_t config[5];
    if (!cons32_devices_config(devices, config)) {
        return CONS32_DEVICE_BYTES;
    }
    return cons32_devices_bytes(config[0], config[1], config[2], config[3], config[4]);
}

static inline void *replay_alloc(size_t bytes)
{
    void *memory = malloc(bytes);
    assert(memory != NULL);
    return memory;
}

/* Starts the store of video_list_begin_write on a CPU in the idle loop with the bus idle. */
static inline void replay_begin_store(void *state, uint32_t address, uint32_t value)
{
    Cpu *cpu = state;
    assert(cpu->bus.command == CONS32_BUS_IDLE && cpu->exec.pc == 0);
    cpu->exec.pc = 1;
    cpu->exec.mir = cpu->control[1];
    cpu->exec.decoded = cpu->decoded_control[1];
    cpu->exec.a[0] = address;
    cpu->exec.m[0] = value;
}

/* The fork: the joint check on the saved pair, then the four machines. */
static inline void replay_fork(Replay *replay, const Bench *bench)
{
    *replay = (Replay){.rom = bench->rom, .store_edge = REPLAY_NO_STORE};
    replay->bytes = replay_device_bytes(bench->devices);
    replay->graphics = graphics_is_v2(bench->devices) ? CONS32_GRAPHICS_V2 : CONS32_GRAPHICS_V1;
    replay->words = replay_alloc(8 * CONS32_CPU_SNAPSHOT_WORDS);
    cons32_cpu_save(bench->cpu, replay->words);
    assert(cons32_devices_valid(bench->devices) == 1);
    assert(cons32_machine_state_valid(bench->cpu, bench->devices, CONS32_RAM_BYTES) == 1);
    uint64_t *resumed = replay_alloc(8 * CONS32_CPU_SNAPSHOT_WORDS);
    for (uint32_t i = 0; i < REPLAY_MACHINES; i++) {
        ReplayMachine *machine = &replay->machine[i];
        machine->cpu = replay_alloc(cons32_cpu_size());
        machine->ram = replay_alloc(CONS32_RAM_BYTES);
        machine->devices = replay_alloc(replay->bytes);
        memcpy(machine->ram, bench->ram, CONS32_RAM_BYTES);
        memcpy(machine->devices, bench->devices, replay->bytes);
        if (i == 0) {
            memcpy(machine->cpu, bench->cpu, cons32_cpu_size());
            continue;
        }
        assert(cons32_cpu_restore(machine->cpu, replay->words) == 1);
        assert(cons32_machine_state_valid(machine->cpu, machine->devices, CONS32_RAM_BYTES) == 1);
        cons32_cpu_save(machine->cpu, resumed);
        assert(memcmp(resumed, replay->words, 8 * CONS32_CPU_SNAPSHOT_WORDS) == 0);
    }
    free(resumed);
    replay->rgb[0] = replay_alloc(CONS32_COMPOSE_MAX_BYTES);
    replay->rgb[1] = replay_alloc(CONS32_COMPOSE_MAX_BYTES);
}

static inline void replay_free(Replay *replay)
{
    for (uint32_t i = 0; i < REPLAY_MACHINES; i++) {
        free(replay->machine[i].cpu);
        free(replay->machine[i].ram);
        free(replay->machine[i].devices);
    }
    free(replay->rgb[0]);
    free(replay->rgb[1]);
    free(replay->words);
}

/* The state one edge may change that a whole-machine comparison would only see later. */
static inline void replay_edge_same(const Replay *replay, const ReplayMachine *a,
                                    const ReplayMachine *b)
{
    assert(reg_read(a->devices, IRQ_PENDING) == reg_read(b->devices, IRQ_PENDING));
    assert(((const Cpu *)a->cpu)->refresh_age == ((const Cpu *)b->cpu)->refresh_age);
    if (replay->graphics == CONS32_GRAPHICS_V2) {
        const uint8_t *words_a = a->devices + CONS32_V2_GFX_WORDS_OFFSET;
        const uint8_t *words_b = b->devices + CONS32_V2_GFX_WORDS_OFFSET;
        assert(memcmp(words_a, words_b, 4 * 256) == 0);
    }
}

/* The CPU words, RAM, the device array and the composed frame of two machines are equal. */
static inline void replay_same(Replay *replay, const ReplayMachine *a, const ReplayMachine *b)
{
    uint64_t *words = replay_alloc(2 * 8 * CONS32_CPU_SNAPSHOT_WORDS);
    cons32_cpu_save(a->cpu, words);
    cons32_cpu_save(b->cpu, words + CONS32_CPU_SNAPSHOT_WORDS);
    assert(memcmp(words, words + CONS32_CPU_SNAPSHOT_WORDS, 8 * CONS32_CPU_SNAPSHOT_WORDS) == 0);
    free(words);
    assert(memcmp(a->ram, b->ram, CONS32_RAM_BYTES) == 0);
    assert(memcmp(a->devices, b->devices, replay->bytes) == 0);
    uint32_t size[4];
    assert(cons32_video_compose(a->devices, replay->rgb[0], CONS32_COMPOSE_MAX_BYTES, &size[0],
                                &size[1]) == 1);
    assert(cons32_video_compose(b->devices, replay->rgb[1], CONS32_COMPOSE_MAX_BYTES, &size[2],
                                &size[3]) == 1);
    assert(size[0] == size[2] && size[1] == size[3]);
    assert(memcmp(replay->rgb[0], replay->rgb[1], 3 * size[0] * size[1]) == 0);
}

static inline void replay_store_due(Replay *replay, uint32_t done, uint32_t first, uint32_t last)
{
    if (done != replay->store_edge) {
        return;
    }
    for (uint32_t i = first; i <= last; i++) {
        replay_begin_store(replay->machine[i].cpu, replay->store_address, replay->store_value);
    }
}

/* Machines 0 and 1 stepped count edges, compared on every edge. Returns the last event and adds
 * the retired edges to *retired. */
static inline uint32_t replay_step(Replay *replay, uint32_t done, uint32_t count,
                                   uint32_t *retired)
{
    ReplayMachine *a = &replay->machine[0];
    ReplayMachine *b = &replay->machine[1];
    uint32_t event = CONS32_IDLE;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t bus[2][8];
        event = cons32_machine_step(a->cpu, a->ram, replay->rom, CONS32_RAM_BYTES, a->devices,
                                    bus[0]);
        uint32_t restored = cons32_machine_step(b->cpu, b->ram, replay->rom, CONS32_RAM_BYTES,
                                                b->devices, bus[1]);
        assert(event == restored && memcmp(bus[0], bus[1], sizeof bus[0]) == 0);
        assert(event != CONS32_TRAPPED);
        replay_edge_same(replay, a, b);
        *retired += event == CONS32_RETIRED;
        if (replay->watch != NULL) {
            replay->watch(replay->context, done + i, event, bus[0], a);
        }
    }
    return event;
}

static inline uint32_t replay_batch(Replay *replay, uint32_t index, uint32_t count,
                                    uint32_t *retired)
{
    ReplayMachine *machine = &replay->machine[index];
    uint32_t clocks = 0;
    uint32_t event = cons32_machine_run(machine->cpu, machine->ram, replay->rom, CONS32_RAM_BYTES,
                                        machine->devices, count, 1, &clocks, retired);
    assert(clocks == count);
    return event;
}

/* The checkpoints: single edges after the fork, then growing spans, so a comparison lands just
 * after it and then every 100,000 edges. The store edge also ends a span. */
static inline uint32_t replay_chunk(const Replay *replay, uint32_t index, uint32_t done,
                                    uint32_t edges)
{
    static const uint32_t chunks[] = {1, 1, 2, 4, 25, 100, 1000, 4000, 20000, 75000};
    uint32_t count = sizeof chunks / sizeof *chunks;
    uint32_t chunk = index < count ? chunks[index] : UINT32_C(100000);
    if (replay->store_edge > done && replay->store_edge - done < chunk) {
        chunk = replay->store_edge - done;
    }
    return chunk > edges - done ? edges - done : chunk;
}

/* Machine 3: one cons32_machine_run, split only at the store edge. */
static inline void replay_single_run(Replay *replay, uint32_t edges)
{
    uint32_t retired = 0;
    uint32_t done = 0;
    if (replay->store_edge < edges) {
        replay_batch(replay, 3, replay->store_edge, &retired);
        done = replay->store_edge;
        replay_store_due(replay, done, 3, 3);
    }
    replay_batch(replay, 3, edges - done, &retired);
    replay_same(replay, &replay->machine[0], &replay->machine[3]);
}

/* Runs the four machines edges edges from the fork and compares them as described above. */
static inline void replay_run(Replay *replay, uint32_t edges)
{
    uint32_t done = 0;
    for (uint32_t index = 0; done < edges; index++) {
        replay_store_due(replay, done, 0, 2);
        uint32_t chunk = replay_chunk(replay, index, done, edges);
        uint32_t stepped = 0;
        uint32_t batched = 0;
        uint32_t event = replay_step(replay, done, chunk, &stepped);
        assert(replay_batch(replay, 2, chunk, &batched) == event && batched == stepped);
        done += chunk;
        replay_same(replay, &replay->machine[0], &replay->machine[1]);
        replay_same(replay, &replay->machine[0], &replay->machine[2]);
    }
    replay_single_run(replay, edges);
    for (uint32_t i = 1; i < REPLAY_MACHINES; i++) {
        ReplayMachine *machine = &replay->machine[i];
        assert(cons32_machine_state_valid(machine->cpu, machine->devices, CONS32_RAM_BYTES) == 1);
    }
}

/* The fork-and-compare check of a bench with no store and no watch. */
static inline void replay_check(const Bench *bench, uint32_t edges)
{
    Replay replay;
    replay_fork(&replay, bench);
    replay_run(&replay, edges);
    replay_free(&replay);
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
