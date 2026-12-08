/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_test.h"
#include "microword.h"

void program_init(Program *program)
{
    for (uint32_t i = 0; i < CONS32_CONTROL_WORDS; i++) {
        program->control[i] = MICRO_HALT_WORD;
    }
    for (uint32_t i = 0; i < CONS32_DISPATCH_WORDS; i++) {
        program->dispatch[i] = CONS32_DISPATCH_UNSET;
    }
    program->next = 0;
}

uint32_t emit(Program *program, Microinstruction word)
{
    assert(program->next < CONS32_CONTROL_WORDS);
    program->control[program->next] = mw(word);
    return program->next++;
}

void emit_constant(Program *program, uint32_t a, uint32_t value)
{
    uint32_t bit = 0;
    while (bit < 32) {
        if (!(value >> bit & 1u)) {
            bit++;
            continue;
        }
        uint32_t width = 0;
        while (bit + width < 32 && (value >> (bit + width) & 1u)) {
            width++;
        }
        emit(program, (Microinstruction){.alu = ALU_DEPOSIT, .a = a, .m = 15, .dest_kind = DEST_A,
                                         .dest = a, .position = bit, .width = width});
        bit += width;
    }
}

void bench_init_profile(Bench *bench, const Program *program, uint32_t profile)
{
    *bench = (Bench){0};
    bench->cpu = calloc(1, cons32_cpu_size());
    bench->ram = calloc(CONS32_RAM_BYTES, 1);
    bench->rom = calloc(CONS32_ROM_BYTES, 1);
    bench->devices = calloc(CONS32_DEVICE_BYTES, 1);
    assert(bench->cpu && bench->ram && bench->rom && bench->devices);
    cons32_devices_reset(bench->devices, CONS32_RAM_BYTES);
    cons32_cpu_init(bench->cpu);
    assert(cons32_cpu_load_program_profile(bench->cpu, program->control, program->dispatch, profile) == 1);
}

void bench_init(Bench *bench, const Program *program)
{
    bench_init_profile(bench, program, CONS32_BUS_PROFILE_V5_1);
}

void bench_free(Bench *bench)
{
    free(bench->devices);
    free(bench->rom);
    free(bench->ram);
    free(bench->cpu);
}

static uint64_t respond(Bench *bench, const BusEvent *request)
{
    if (request->command == CONS32_BUS_IDLE) {
        return 0;
    }
    if (request->address >= CONS32_MMIO_BASE && request->address < CONS32_MMIO_END) {
        uint32_t profile = (uint32_t)bench_observe(bench, CONS32_BUS_PROFILE);
        return cons32_devices_bus_profile(bench->devices, request->command, request->address,
                                          request->data, request->lanes, profile);
    }
    if (request->address >= CONS32_GFX_BASE && request->address < CONS32_GFX_END) {
        uint32_t profile = (uint32_t)bench_observe(bench, CONS32_BUS_PROFILE);
        return cons32_video_bus_profile(bench->devices, request->command, request->address,
                                        request->data, request->lanes, request->waited, profile);
    }
    return cons32_memory_cycle(bench->ram, bench->rom, CONS32_RAM_BYTES, request->command,
                               request->address, request->data, request->lanes, request->waited);
}

uint32_t run_edges(Bench *bench, uint32_t n)
{
    uint32_t edges = 0;
    while (edges < n) {
        BusEvent event = {0};
        event.command = cons32_cpu_bus_request(bench->cpu, &event.address, &event.data,
                                               &event.lanes, &event.waited);
        event.response = respond(bench, &event);
        if (cons32_cpu_tick_bus(bench->cpu, event.response) == CONS32_IDLE) {
            break;
        }
        cons32_devices_tick(bench->devices);
        edges++;
        event.clock = cons32_cpu_observe(bench->cpu, CONS32_CLOCKS);
        if (event.command != CONS32_BUS_IDLE) {
            assert(bench->logged < BUS_LOG_WORDS);
            bench->log[bench->logged++] = event;
        }
    }
    return edges;
}

uint64_t bench_observe(const Bench *bench, enum cons32_signal signal)
{
    return cons32_cpu_observe(bench->cpu, signal);
}

uint32_t bench_a(const Bench *bench, uint32_t index)
{
    return cons32_cpu_read_scratch(bench->cpu, CONS32_A, index);
}

uint32_t bench_ready(const Bench *bench, uint32_t command, BusEvent *out, uint32_t capacity)
{
    uint32_t count = 0;
    for (uint32_t i = 0; i < bench->logged; i++) {
        const BusEvent *event = &bench->log[i];
        if (event->command == command && (event->response & CONS32_BUS_READY)) {
            if (count < capacity) {
                out[count] = *event;
            }
            count++;
        }
    }
    return count;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
