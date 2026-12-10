/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_CPU_TEST_H
#define CONS32_CPU_TEST_H

#include "components.h"
#include "cons32_devices.h"

/* Component checks must run in release builds too. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

void test_alu_v1(void);
void test_decode_v1(void);
void test_memory_endpoint(void);
void test_ram_top_and_unmapped(void);
void test_ram_size_parameter(void);
void test_ram_size_register(void);
void test_sequencer(void);
void test_cpu_list_engine(void);
void test_cpu_list_bus(void);
void test_cpu_list_schedule(void);
void test_cpu_list_quiet(void);
void test_cpu_list_pcm(void);
void test_cpu_list_disk(void);
void test_cpu_list_timing(void);
void test_cpu_list_sample(void);
void test_cpu_list_stage(void);
void test_cpu_list_queue(void);
void test_cpu_list_video_guards(void);
void test_cpu_list_gfx2(void);
void test_cpu_list_gfx2_endpoints(void);
void test_cpu_gfx2_window(void);
void test_cpu_gfx2_quiet(void);
void test_cpu_gfx2_replay(void);
void test_cpu_gfx2_replay_bus(void);
void test_cpu_gfx2_replay_scene(void);
void test_cpu_contract(void);
void test_cpu_machine_valid(void);
void test_cpu_refresh(void);
void test_cpu_refresh_mixed(void);
void test_cpu_refresh_list(void);
void test_cpu_list_console(void);
void test_bus(void);
void test_stack(void);
void test_coherence(void);
void test_packed_native(void);
void test_packed_boundaries(void);
void test_return_stack(void);
void test_snapshot(void);
void test_snapshot_v8(void);
void test_irq(void);
void test_fault(void);
void test_mret(void);
void test_cpu_refusal(void);
void test_clock_context(void);
void test_device_refusal(void);
void test_bus_idle(void);

/* A microprogram under construction. emit() appends at next and returns the word's address. */
typedef struct {
    uint64_t control[CONS32_CONTROL_WORDS];
    uint16_t dispatch[CONS32_DISPATCH_WORDS];
    uint32_t next;
} Program;

void program_init(Program *program);
uint32_t emit(Program *program, Microinstruction word);
/* Sets A[a] to value with one DEPOSIT per run of ones. A[a] must be zero and M15 all ones. */
void emit_constant(Program *program, uint32_t a, uint32_t value);

/* One bus edge as the host loop saw it: the presented request and the sampled response. */
typedef struct {
    uint64_t clock, response;
    uint32_t command, address, data, lanes, waited;
} BusEvent;

#define BUS_LOG_WORDS 512u

/* A CPU with RAM, ROM and devices, stepped the way the Odin machine loop steps it. */
typedef struct {
    void *cpu;
    uint8_t *ram, *rom, *devices;
    BusEvent log[BUS_LOG_WORDS];
    uint32_t logged;
} Bench;

void bench_init(Bench *bench, const Program *program);
void bench_init_profile(Bench *bench, const Program *program, uint32_t profile);
void bench_free(Bench *bench);
/*
 * Runs up to n edges: request, then cons32_memory_cycle or cons32_devices_bus, then
 * cons32_cpu_tick_bus, then cons32_devices_tick. Stops early on an idle tick. Returns the edges run.
 */
uint32_t run_edges(Bench *bench, uint32_t n);
uint64_t bench_observe(const Bench *bench, enum cons32_signal signal);
uint32_t bench_a(const Bench *bench, uint32_t index);
/* cpu_snapshot_v8_test.c: the bench's saved block holds value in word index and restores under
 * contract 8, and is refused with word 6,016 changed to 9 (snapshot format v19, CPU block v8). */
void snapshot_contract_9_refuses(const Bench *bench, uint32_t index, uint64_t value);
/* Ready responses logged for one command, in order. Returns how many were copied to out. */
uint32_t bench_ready(const Bench *bench, uint32_t command, BusEvent *out, uint32_t capacity);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
