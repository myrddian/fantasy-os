/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cons32_machine.h"
#include "cpu_state.h"
#include "list_internal.h"
#include "sequencer-present-frame.h"
#include "video_internal.h"

#include <inttypes.h>
#include <string.h>

enum {
    FRAMES = 12, DESC = 0x61000, LIST = 0x61100, LEAD = 8192,
    COPY_ENTRY = 1, START_ENTRY = 8,
};

#define PALETTE UINT32_C(0xf0252000)
#define START_REG (LIST_CONTROL_BASE + UINT32_C(0x124))

typedef struct {
    uint32_t cpu_writes, stage_writes, list_reads;
    uint32_t last_write, arm, start;
} Transfer;

typedef struct {
    uint32_t useful, min_ready, max_ready, cpu_writes, stage_writes, list_reads, hash;
} Results;

static void program(Program *prog)
{
    program_init(prog);
    emit(prog, (Microinstruction){.alu = ALU_ADD, .a = 0, .m = M_ONE,
                                   .dest_kind = DEST_A, .dest = 0, .seq = SEQ_JUMP});
    assert(prog->next == COPY_ENTRY);
    emit(prog, (Microinstruction){.a = 1, .mem = MEM_LOAD, .dest_kind = DEST_M_SPACE});
    emit(prog, (Microinstruction){.a = 2, .m = 0, .mem = MEM_STORE});
    emit(prog, (Microinstruction){.alu = ALU_ADD, .a = 1, .m = M_FOUR,
                                   .dest_kind = DEST_A, .dest = 1});
    emit(prog, (Microinstruction){.alu = ALU_ADD, .a = 2, .m = M_FOUR,
                                   .dest_kind = DEST_A, .dest = 2});
    emit(prog, (Microinstruction){.alu = ALU_SUB, .a = 3, .m = M_ONE,
                                   .dest_kind = DEST_A, .dest = 3, .flags = true});
    emit(prog, (Microinstruction){.seq = SEQ_JUMP, .cond = COND_NZ, .target = COPY_ENTRY});
    emit(prog, (Microinstruction){.seq = SEQ_JUMP});
    assert(prog->next == START_ENTRY);
    emit(prog, (Microinstruction){.a = 2, .m = 0, .mem = MEM_STORE});
    emit(prog, (Microinstruction){.seq = SEQ_JUMP});
}

static uint32_t clock_now(const Bench *bench)
{
    return (uint32_t)bench_observe(bench, CONS32_CLOCKS);
}

static void batch(Bench *bench, uint32_t edges)
{
    uint32_t clocks, retired;
    uint32_t event = cons32_machine_run(bench->cpu, bench->ram, bench->rom, CONS32_RAM_BYTES,
                                        bench->devices, edges, 1, &clocks, &retired);
    assert(event != CONS32_TRAPPED && clocks == edges);
}

static void trace_edge(Bench *bench, Transfer *transfer)
{
    uint32_t bus[8];
    uint32_t event = cons32_machine_step(bench->cpu, bench->ram, bench->rom, CONS32_RAM_BYTES,
                                         bench->devices, bus);
    if (event == CONS32_TRAPPED || event == CONS32_IDLE) {
        const Cpu *cpu = bench->cpu;
        fprintf(stderr, "CPU stopped at %u (micro-PC %u, fault %u, bus address %08" PRIx32
                        ", reply %08" PRIx32 ")\n", clock_now(bench), cpu->exec.pc,
                cpu->exec.fault, bus[1], bus[7]);
    }
    assert(event != CONS32_TRAPPED && event != CONS32_IDLE);
    if ((bus[7] & 7) != 0) {
        assert((bus[7] & 7) == 1);
        if (bus[0] == CONS32_BUS_WRITE) {
            if (bus[5] == 1) {
                transfer->cpu_writes++;
            } else {
                assert(bus[5] == 2 && bus[1] >= LIST_STAGE_BASE &&
                       bus[1] < LIST_STAGE_BASE + 4 * STAGE_WORDS);
                transfer->stage_writes++;
            }
            transfer->last_write = clock_now(bench);
        } else if (bus[5] == 2) {
            transfer->list_reads++;
        }
    }
    Cpu *cpu = bench->cpu;
    if (transfer->arm == 0 && cpu->list.channels[0].state == LIST_ARMED) {
        transfer->arm = clock_now(bench);
    }
}

static void enter(Bench *bench, uint32_t entry, uint32_t source, uint32_t dst, uint32_t words)
{
    Cpu *cpu = bench->cpu;
    assert(cpu->exec.pc == 0 && cpu->bus.command == CONS32_BUS_IDLE);
    cpu->exec.pc = entry;
    cpu->exec.mir = cpu->control[entry];
    cpu->exec.decoded = cpu->decoded_control[entry];
    cpu->exec.a[1] = source;
    cpu->exec.a[2] = dst;
    cpu->exec.a[3] = words;
    cpu->exec.m[0] = 1;
}

static void cpu_copy(Bench *bench, Transfer *transfer, uint32_t source, uint32_t dst, uint32_t count)
{
    const Cpu *cpu = bench->cpu;
    enter(bench, COPY_ENTRY, source, dst, count);
    for (uint32_t i = 0; i < 16 * count && cpu->exec.pc != 0; i++) {
        trace_edge(bench, transfer);
    }
    assert(cpu->exec.pc == 0 && cpu->bus.command == CONS32_BUS_IDLE);
}

static void cpu_update(Bench *bench, Transfer *transfer, uint32_t words)
{
    if (words == STAGE_WORDS) {
        cpu_copy(bench, transfer, DATA, CONS32_VIDEO_BASE + 0x80, 5);
        cpu_copy(bench, transfer, DATA + 5 * 4, CONS32_VIDEO_BASE + 0xf0, 3);
        cpu_copy(bench, transfer, DATA + 8 * 4, CONS32_VIDEO_BASE + 0x200, 64);
    }
    cpu_copy(bench, transfer, DATA + 4 * PALETTE_WORD, PALETTE,
             words == STAGE_WORDS ? COLORS : words);
}

static void stage_start(Bench *bench, uint32_t frame)
{
    const Cpu *cpu = bench->cpu;
    assert(!list_channel_active(&cpu->list.channels[0]));
    le_write(bench->ram + LIST + 12, frame);
    enter(bench, START_ENTRY, 0, START_REG, 0);
}

static void stage_update(Bench *bench, Transfer *transfer, uint32_t frame, uint32_t limit)
{
    stage_start(bench, frame);
    while (limit-- != 0 && transfer->arm == 0) {
        trace_edge(bench, transfer);
    }
}

static void setup(Bench *bench, const Program *prog)
{
    bench_init(bench, prog);
    cons32_machine_seq_reset(bench->cpu, bench->devices);
    Cpu *cpu = bench->cpu;
    cpu->list.channels[0].config = (ListConfig){
        .list_base = LIST, .list_count = 3, .desc_base = DESC, .desc_count = 1,
        .data_base = DATA, .data_bytes = 4 * STAGE_WORDS, .authority = LIST_GRAPHICS,
    };
    le_write(bench->ram + LIST, UINT32_C(0x30000000));
    le_write(bench->ram + LIST + 8, UINT32_C(0x80000000));
    le_write(bench->ram + DESC, DATA);
    le_write(bench->ram + DESC + 4, LIST_STAGE_BASE);
    le_write(bench->ram + DESC + 8, STAGE_WORDS);
    present_seed_scene(bench);
    Transfer warm = {0};
    present_prepare(bench, 0, COLORS);
    cpu_update(bench, &warm, STAGE_WORDS);
    batch(bench, (uint32_t)cons32_machine_vblank_clocks(bench->devices, 1));
}

static void one_frame(Bench *bench, uint8_t *pixels, Results *results, uint32_t frame,
                      uint32_t words, bool stage)
{
    const Cpu *cpu = bench->cpu;
    uint32_t useful = bench_a(bench, 0);
    uint32_t span = (uint32_t)cons32_machine_vblank_clocks(bench->devices, 1);
    present_prepare(bench, frame, words);
    batch(bench, span - LEAD);
    Transfer transfer = {.start = clock_now(bench)};
    uint32_t target = video_read(bench->devices, VIDEO_FRAME) + 1;
    if (stage) {
        stage_update(bench, &transfer, target, LEAD);
        assert(transfer.arm != 0 && transfer.stage_writes == STAGE_WORDS);
    } else {
        cpu_update(bench, &transfer, words);
    }
    assert(transfer.cpu_writes == (stage ? 1u : words));
    uint32_t ready = (stage ? transfer.arm : transfer.last_write) - transfer.start;
    results->min_ready = ready < results->min_ready ? ready : results->min_ready;
    results->max_ready = ready > results->max_ready ? ready : results->max_ready;
    results->cpu_writes += transfer.cpu_writes;
    results->stage_writes += transfer.stage_writes;
    assert(video_read(bench->devices, VIDEO_FRAME) + 1 == target);
    uint32_t remaining = (uint32_t)cons32_machine_vblank_clocks(bench->devices, 1);
    batch(bench, remaining - 1);
    present_verify_pixels(bench, pixels, frame - 1, words, 0);
    batch(bench, 1);
    assert(video_read(bench->devices, VIDEO_FRAME) == target);
    if (stage) {
        assert(cpu->list.channels[0].events & LIST_EVENT_PUBLISHED);
    }
    results->hash = present_verify_pixels(bench, pixels, frame, words, results->hash);
    results->useful += bench_a(bench, 0) - useful;
    results->list_reads += transfer.list_reads;
}

static void measure(const Program *prog, uint8_t *pixels, uint32_t words, bool stage)
{
    Bench bench;
    setup(&bench, prog);
    Results result = {.min_ready = UINT32_MAX, .hash = UINT32_C(2166136261)};
    uint32_t start = clock_now(&bench);
    for (uint32_t frame = 1; frame <= FRAMES; frame++) {
        one_frame(&bench, pixels, &result, frame, words, stage);
    }
    printf("%s\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%08" PRIx32 "\n",
           stage ? "stage" : "cpu", words, FRAMES, clock_now(&bench) - start, result.useful,
           result.min_ready, result.max_ready, result.cpu_writes, result.stage_writes,
           result.list_reads, result.hash);
    bench_free(&bench);
}

static void stage_deadline(const Program *prog, uint8_t *pixels, uint32_t lead, bool publish)
{
    Bench bench;
    setup(&bench, prog);
    const Cpu *cpu = bench.cpu;
    const ListChannel *channel = &cpu->list.channels[0];
    uint32_t span = (uint32_t)cons32_machine_vblank_clocks(bench.devices, 1);
    uint32_t target = video_read(bench.devices, VIDEO_FRAME) + 1;
    present_prepare(&bench, 1, 1);
    batch(&bench, span - lead);
    Transfer transfer = {.start = clock_now(&bench)};
    stage_update(&bench, &transfer, target, lead - 1);
    assert(cons32_machine_vblank_clocks(bench.devices, 1) == 1);
    assert((transfer.arm != 0) == publish && transfer.stage_writes == STAGE_WORDS);
    assert(video_read(bench.devices, VIDEO_FRAME) == target - 1);
    present_verify_pixels(&bench, pixels, 0, 1, 0);
    trace_edge(&bench, &transfer);
    assert(video_read(bench.devices, VIDEO_FRAME) == target);
    uint32_t hash = present_verify_pixels(&bench, pixels, publish ? 1 : 0, 1,
                                          UINT32_C(2166136261));
    assert(((channel->events & LIST_EVENT_PUBLISHED) != 0) == publish);
    assert(publish ? channel->error == 0 : channel->state == LIST_ERROR && channel->error == LIST_LATE);
    printf("stage\t%u\t%u\t%u\t%u\t%u\t%08" PRIx32 "\n", lead, transfer.stage_writes,
           transfer.arm != 0 ? transfer.arm - transfer.start : 0, (uint32_t)publish,
           channel->error, hash);
    bench_free(&bench);
}

static void cpu_deadline(const Program *prog, uint8_t *pixels, uint32_t lead, bool publish)
{
    Bench bench;
    setup(&bench, prog);
    uint32_t span = (uint32_t)cons32_machine_vblank_clocks(bench.devices, 1);
    uint32_t target = video_read(bench.devices, VIDEO_FRAME) + 1;
    present_prepare(&bench, 1, 1);
    batch(&bench, span - lead);
    Transfer transfer = {.start = clock_now(&bench)};
    enter(&bench, COPY_ENTRY, DATA + 4 * PALETTE_WORD, PALETTE, 1);
    for (uint32_t i = 1; i < lead; i++) {
        trace_edge(&bench, &transfer);
    }
    assert(transfer.cpu_writes == 0 && video_read(bench.devices, VIDEO_FRAME) == target - 1);
    present_verify_pixels(&bench, pixels, 0, 1, 0);
    trace_edge(&bench, &transfer);
    assert(transfer.cpu_writes == (uint32_t)publish);
    assert(video_read(bench.devices, VIDEO_FRAME) == target);
    uint32_t hash = present_verify_pixels(&bench, pixels, publish ? 1 : 0, 1,
                                          UINT32_C(2166136261));
    printf("cpu\t%u\t%u\t%u\t%u\t0\t%08" PRIx32 "\n", lead, transfer.cpu_writes,
           transfer.last_write != 0 ? transfer.last_write - transfer.start : 0, (uint32_t)publish,
           hash);
    bench_free(&bench);
}

int main(int argc, char **argv)
{
    const uint32_t counts[] = {1, 4, 16, 64, 128, 160, 166, 167, 168, 192, 256, STAGE_WORDS};
    Program prog;
    program(&prog);
    uint8_t *pixels = malloc(CONS32_COMPOSE_MAX_BYTES);
    assert(pixels != NULL);
    if (argc == 2 && strcmp(argv[1], "deadline") == 0) {
        puts("path\tlaunch_lead\twrites_by_blank\tready_after_launch\tpublished\terror\tpixel_fnv");
        stage_deadline(&prog, pixels, 1667, true);
        stage_deadline(&prog, pixels, 1666, false);
        cpu_deadline(&prog, pixels, 6, true);
        cpu_deadline(&prog, pixels, 5, false);
    } else if (argc == 1) {
        puts("path\twords\tframes\tedges\tbackground_increments\tmin_ready\tmax_ready\t"
             "cpu_writes\tstage_writes\tlist_reads_through_arm\tpixel_fnv");
        for (uint32_t i = 0; i < sizeof(counts) / sizeof(*counts); i++) {
            measure(&prog, pixels, counts[i], false);
            measure(&prog, pixels, counts[i], true);
        }
    } else {
        fprintf(stderr, "Usage: %s [deadline]\n", argv[0]);
        free(pixels);
        return 2;
    }
    free(pixels);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
