/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_CPU_GFX2_REPLAY_BENCH_H
#define CONS32_CPU_GFX2_REPLAY_BENCH_H

#include "cpu_gfx2_replay.h"
#include "gfx2_list_test.h"

/* The V2 machines the replay cases fork: a contract-9 CPU over a minimum-size V2 device array,
 * driven edge by edge through cons32_machine_step. The microprogram idles at word 0; word 1 is
 * one store of M0 to [A0] (video_list_begin_write), word 2 the same store in a loop, word 3 a
 * loop of loads of [A0] into A1 and word 4 WAIT_IRQ.
 *
 * The committed set is not trivial: a COPY between two VRAM surfaces, a FILL of the raster back
 * page and a DRAW of the backdrop program over a 64 x 32 VRAM target in four bands of 8 rows. Its
 * frame descriptor makes the raster pair valid with its flip bit, so each publication flips the
 * raster front index and changes the composed frame. FILL's colour is the set's argument. */

#define REPLAY_TARGET UINT32_C(0x00300000)
#define REPLAY_SOURCE UINT32_C(0x00310000)
#define REPLAY_COPY UINT32_C(0x00320000)
#define REPLAY_FREE_PAGE UINT32_C(0x00800000) /* No set references it. */
#define REPLAY_UPLOAD_WINDOW UINT32_C(0xf0270000)
#define REPLAY_STORE_LOOP 2u
#define REPLAY_LOAD_LOOP 3u
#define REPLAY_PARK 4u

#define REPLAY_CONTROL 0x304
#define REPLAY_COMMIT 0x30c
#define REPLAY_RELEASE 0x0b0
#define REPLAY_UPLOAD_DEST 0x340
#define REPLAY_UPLOAD_LENGTH 0x344
#define REPLAY_UPLOAD_CONTROL 0x348

static inline uint32_t replay_size(uint32_t width, uint32_t height)
{
    return height << 16 | width;
}

static inline void replay_program(Program *program)
{
    list_loop(program);
    Microinstruction store = {
        .alu = ALU_PASS_L, .mem = MEM_STORE, .seq = SEQ_JUMP, .cond = COND_ALWAYS};
    emit(program, store);
    store.target = REPLAY_STORE_LOOP;
    emit(program, store);
    Microinstruction load = {.alu = ALU_PASS_L, .mem = MEM_LOAD, .seq = SEQ_JUMP,
                             .cond = COND_ALWAYS, .target = REPLAY_LOAD_LOOP,
                             .dest_kind = DEST_A, .dest = 1};
    emit(program, load);
    program->control[REPLAY_PARK] = MICRO_WAIT_IRQ_WORD;
    program->next = REPLAY_PARK + 1;
}

/* A contract-9 CPU idling at word 0 over a reset minimum-size V2 device array. */
static inline void replay_v2_bench(Bench *bench)
{
    Program program;
    replay_program(&program);
    list_bench_init(bench, &program);
    ((Cpu *)bench->cpu)->exec.fault_control = 0;
    free(bench->devices);
    bench->devices = gfx2_machine();
    assert(cons32_cpu_configure(bench->cpu, 9) == 1);
}

/* Starts the loop at control word start on [address], storing value. */
static inline void replay_loop(Bench *bench, uint32_t start, uint32_t address, uint32_t value)
{
    Cpu *cpu = bench->cpu;
    replay_begin_store(cpu, address, value);
    cpu->exec.pc = start;
    cpu->exec.mir = cpu->control[start];
    cpu->exec.decoded = cpu->decoded_control[start];
}

/* Parks the CPU in Interrupt_Wait with every interrupt source disabled, so the machine loop's
 * batched run skips quiet edges up to each scheduled Graphics V2 event (cpu_gfx2_quiet_test.c). */
static inline void replay_park(Bench *bench)
{
    Cpu *cpu = bench->cpu;
    reg_write(bench->devices, IRQ_ENABLE, 0);
    assert(cpu->bus.command == CONS32_BUS_IDLE && cpu->exec.pc == 0);
    cpu->exec.pc = REPLAY_PARK;
    cpu->exec.mir = cpu->control[REPLAY_PARK];
    cpu->exec.decoded = cpu->decoded_control[REPLAY_PARK];
    cpu->exec.ie = 1;
    cpu->fetch.native_mode = 1;
    assert(list_bench_step(bench, NULL) == CONS32_RETIRED);
    assert(cpu->exec.phase == CONS32_INTERRUPT_WAIT);
}

static inline uint32_t replay_word(const Bench *bench, uint32_t word)
{
    return gfx2_word(bench->devices, word);
}

static inline void replay_steps(Bench *bench, uint32_t edges)
{
    for (uint32_t i = 0; i < edges; i++) {
        assert(list_bench_step(bench, NULL) != CONS32_TRAPPED);
    }
}

/* Steps until Graphics V2 word holds value, at most limit edges. */
static inline void replay_until(Bench *bench, uint32_t word, uint32_t value, uint32_t limit)
{
    for (uint32_t i = 0; i < limit && replay_word(bench, word) != value; i++) {
        assert(list_bench_step(bench, NULL) != CONS32_TRAPPED);
    }
    assert(replay_word(bench, word) == value);
}

/* A CPU write of a video page register, through the bus, ended by its ready edge. */
static inline void replay_cpu_reg(Bench *bench, uint32_t offset, uint32_t value)
{
    assert(video_list_cpu_write(bench, VIDEO_REG(offset), value) == CONS32_BUS_READY);
}

static inline void replay_surface(Bench *bench, uint32_t slot, uint32_t base, uint32_t size,
                                  uint32_t word3)
{
    gfx2_put_slot(bench->devices, slot, 0, base);
    gfx2_put_slot(bench->devices, slot, 1, size);
    gfx2_put_slot(bench->devices, slot, 2, size & 0xffffu);
    gfx2_put_slot(bench->devices, slot, 3, word3);
}

/* Writes the set into the working banks, through the host's bus between edges. */
static inline void replay_put_set(Bench *bench, uint32_t fill)
{
    static const uint32_t pages[4] = {0x00000000, 0x000C0000, 0x00180000, 0x001CB000};
    static const uint32_t backdrop[4] = {0x00000000, 0x4C080007, 0x00000000, 0x5C000000};
    const uint32_t list[] = {0x33000028, 0x35000029, 0x11000120, 0x22010001, 8,
                             0x20020000, 0, replay_size(64, 32), 0x23000000, 0};
    uint8_t *devices = bench->devices;
    for (uint32_t word = 0; word < 4; word++) {
        gfx2_put_slot(devices, 0, word, pages[word]);
        gfx2_put_slot(devices, 32, word, backdrop[word]);
    }
    gfx2_put_slot(devices, 0, 4, replay_size(640, 480));
    gfx2_put_slot(devices, 0, 5, GFX2_RASTER_VALID | GFX2_RASTER_FLIP);
    replay_surface(bench, 1, REPLAY_TARGET, replay_size(64, 32), 0x80000003);
    replay_surface(bench, 2, REPLAY_SOURCE, replay_size(64, 64), 0x80000003);
    replay_surface(bench, 3, REPLAY_COPY, replay_size(64, 64), 0x80000003);
    replay_surface(bench, 4, 0, replay_size(64, 64), 0x80001003); /* The raster back page. */
    gfx2_put_slot(devices, 40, 0, 2); /* COPY slot 2 to slot 3. */
    gfx2_put_slot(devices, 40, 1, 3);
    gfx2_put_slot(devices, 40, 6, replay_size(64, 64));
    gfx2_put_slot(devices, 41, 1, 4); /* FILL slot 4. */
    gfx2_put_slot(devices, 41, 6, replay_size(64, 64));
    gfx2_put_slot(devices, 41, 7, fill);
    for (uint32_t i = 0; i < sizeof list / sizeof *list; i++) {
        gfx2_put_list(devices, i, list[i]);
    }
    for (uint32_t i = 0; i < 4096; i++) {
        gfx2_vram(devices)[REPLAY_SOURCE + i] = (uint8_t)(i * 7 + 3);
    }
}

/* The set committed by the CPU and its copy window run out: the commit is PENDING. */
static inline void replay_commit_set(Bench *bench, uint32_t fill)
{
    replay_put_set(bench, fill);
    replay_cpu_reg(bench, REPLAY_COMMIT, 1);
    replay_until(bench, GFX2_COMMIT_STATE, GFX2_COMMIT_PENDING, GFX2_BANK_COPY_EDGES + 1);
}

/* The common start: the set committed and frames running continuously, the first one RUNNING. */
static inline void replay_running(Bench *bench)
{
    replay_v2_bench(bench);
    replay_commit_set(bench, 0x5a);
    replay_cpu_reg(bench, REPLAY_CONTROL, 0);
    replay_until(bench, GFX2_FRAME_STATE, GFX2_FRAME_RUNNING, GFX2_VBLANK_EDGES + 1);
}

/* The upload of length bytes into dest opened by the CPU, its result 0. */
static inline void replay_open(Bench *bench, uint32_t dest, uint32_t length)
{
    replay_cpu_reg(bench, REPLAY_UPLOAD_DEST, dest);
    replay_cpu_reg(bench, REPLAY_UPLOAD_LENGTH, length);
    replay_cpu_reg(bench, REPLAY_UPLOAD_CONTROL, 1);
    assert(replay_word(bench, GFX2_UPLOAD_STATE) == GFX2_UPLOAD_OPEN);
    assert(replay_word(bench, GFX2_UPLOAD_RESULT) == 0);
}

/* A push by the host's bus followed by one machine edge. */
static inline void replay_push(Bench *bench, uint32_t value)
{
    uint64_t reply = cons32_video_bus(bench->devices, CONS32_BUS_WRITE, REPLAY_UPLOAD_WINDOW,
                                      value, 15, 1);
    assert(reply == CONS32_BUS_READY);
    replay_steps(bench, 1);
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
