/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_CPU_LIST_VIDEO_TEST_H
#define CONS32_CPU_LIST_VIDEO_TEST_H

#include "cpu_list_bus_test.h"

#include "../../hardware/devices/video_internal.h"
#include "list_video.h"

#define VIDEO_REG(offset) (CONS32_VIDEO_BASE + (offset))
#define VIDEO_LIST_DATA UINT32_C(0x14000)
#define VIDEO_LIST_DESC UINT32_C(0x13000)
#define VIDEO_CHANNEL_REG(channel, reg) (LIST_CONTROL_BASE + 0x100 + 0x80 * (channel) + (reg))

static inline void video_list_bench(Bench *bench)
{
    Program program;
    list_loop(&program);
    emit(&program, (Microinstruction){
                       .alu = ALU_PASS_L, .mem = MEM_STORE, .seq = SEQ_JUMP, .cond = COND_ALWAYS});
    list_bench_init(bench, &program);
    ((Cpu *)bench->cpu)->exec.fault_control = 0;
}

static inline void video_list_begin_write(Bench *bench, uint32_t address, uint32_t value)
{
    Cpu *cpu = bench->cpu;
    assert(cpu->bus.command == CONS32_BUS_IDLE);
    cpu->exec.pc = 1;
    cpu->exec.mir = cpu->control[1];
    cpu->exec.decoded = cpu->decoded_control[1];
    cpu->exec.a[0] = address;
    cpu->exec.m[0] = value;
}

static inline uint64_t video_list_finish_write(Bench *bench, uint32_t address)
{
    for (uint32_t i = 0; i < 16; i++) {
        uint32_t report[8];
        assert(list_bench_step(bench, report) != CONS32_TRAPPED);
        if (report[0] == CONS32_BUS_WRITE && report[1] == address && report[5] == 1 &&
            (report[7] & 1) != 0) {
            return (uint64_t)report[7] << 32 | report[6];
        }
    }
    assert(!"CPU writes must have a ready edge");
    return 0;
}

static inline uint64_t video_list_cpu_write(Bench *bench, uint32_t address, uint32_t value)
{
    video_list_begin_write(bench, address, value);
    return video_list_finish_write(bench, address);
}

static inline ListChannel *video_list_channel(Bench *bench, uint32_t index)
{
    return &((Cpu *)bench->cpu)->list.channels[index];
}

static inline void video_list_program(Bench *bench, uint32_t channel, const uint32_t *words,
                                      uint32_t count, ListConfig config)
{
    config.list_base = LIST_WORD + 0x100 * channel;
    config.list_count = count / 2;
    config.authority = LIST_GRAPHICS;
    video_list_channel(bench, channel)->config = config;
    for (uint32_t i = 0; i < count; i++) {
        le_write(bench->ram + config.list_base + 4 * i, words[i]);
    }
    assert(video_list_cpu_write(bench, VIDEO_CHANNEL_REG(channel, 0x24), 1) == CONS32_BUS_READY);
}

static inline void video_list_wait(Bench *bench, uint32_t index, uint32_t state, uint32_t limit)
{
    for (uint32_t i = 0; i < limit && video_list_channel(bench, index)->state != state; i++) {
        assert(list_bench_step(bench, NULL) != CONS32_TRAPPED);
    }
    const ListChannel *channel = video_list_channel(bench, index);
    if (channel->state != state) {
        fprintf(stderr,
                "channel %u wanted %u, got %u phase %u pc %u error %u after up to %u edges\n",
                index, state, channel->state, channel->phase, channel->pc, channel->error, limit);
    }
    assert(channel->state == state);
}

static inline void video_list_blank_in(Bench *bench, uint32_t edges)
{
    video_write(bench->devices, VIDEO_ACCUMULATOR, VIDEO_CLOCK_HZ - edges * VIDEO_REFRESH_HZ);
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
