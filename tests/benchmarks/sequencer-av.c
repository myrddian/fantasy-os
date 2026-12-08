/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#define _POSIX_C_SOURCE 200809L

#include "cons32_machine.h"
#include "cpu_state.h"
#include "cpu_test.h"
#include "sequencer-av-data.h"
#include "sequencer-av-trace.h"
#include "sound_internal.h"


#if CONS32_ABI_VERSION >= 19
#include "list_internal.h"
#include "sound_pcm.h"
#endif

#include <string.h>
#include <time.h>

/* An explicit developer fixture: the producer already has samples in main RAM. The CPU
 * comparator copies into alternating halves of two 16-bit sample channels, and writes the
 * same display stage to its ordinary working registers before each blank. */
enum { AUDIO_ENTRY = 1, VIDEO_ENTRY = 8 };

static void emit_program(Program *program)
{
    program_init(program);
    emit(program, (Microinstruction){.alu = ALU_ADD, .a = 0, .m = M_ONE,
                                     .dest_kind = DEST_A, .dest = 0, .seq = SEQ_JUMP});
    emit(program, (Microinstruction){.a = 4, .m = 0, .mem = MEM_STORE});
    emit(program, (Microinstruction){.a = 1, .mem = MEM_LOAD, .dest_kind = DEST_M_SPACE});
    emit(program, (Microinstruction){.a = 2, .m = 0, .mem = MEM_STORE});
    emit(program, (Microinstruction){.alu = ALU_ADD, .a = 1, .m = M_FOUR,
                                     .dest_kind = DEST_A, .dest = 1});
    emit(program, (Microinstruction){.alu = ALU_SUB, .a = 3, .m = M_ONE,
                                     .dest_kind = DEST_A, .dest = 3, .flags = true});
    emit(program, (Microinstruction){.seq = SEQ_JUMP, .cond = COND_NZ, .target = 2});
    emit(program, (Microinstruction){.seq = SEQ_JUMP});
    emit(program, (Microinstruction){.a = 1, .mem = MEM_LOAD, .dest_kind = DEST_A, .dest = 2});
    emit(program, (Microinstruction){.alu = ALU_ADD, .a = 1, .m = M_FOUR,
                                     .dest_kind = DEST_A, .dest = 1});
    emit(program, (Microinstruction){.a = 1, .mem = MEM_LOAD, .dest_kind = DEST_M_SPACE});
    emit(program, (Microinstruction){.a = 2, .m = 0, .mem = MEM_STORE});
    emit(program, (Microinstruction){.alu = ALU_ADD, .a = 1, .m = M_FOUR,
                                     .dest_kind = DEST_A, .dest = 1});
    emit(program, (Microinstruction){.alu = ALU_SUB, .a = 3, .m = M_ONE,
                                     .dest_kind = DEST_A, .dest = 3, .flags = true});
    emit(program, (Microinstruction){.seq = SEQ_JUMP, .cond = COND_NZ, .target = VIDEO_ENTRY});
    emit(program, (Microinstruction){.seq = SEQ_JUMP});
}

#if CONS32_ABI_VERSION >= 19
static AvBusTrace *trace;
#endif

static uint32_t batch(Bench *bench, uint32_t budget)
{
#if CONS32_ABI_VERSION >= 19
    if (trace != NULL) {
        for (uint32_t i = 0; i < budget; i++) {
            av_trace_edge(bench, trace, STAGE_WORDS);
        }
        return 0;
    }
#endif
    uint32_t clocks, retired;
    uint32_t event = cons32_machine_run(bench->cpu, bench->ram, bench->rom, CONS32_RAM_BYTES,
                                        bench->devices, budget, 1, &clocks, &retired);
    assert(event != CONS32_TRAPPED && clocks == budget);
    return retired;
}

static uint32_t run_cpu_copy(Bench *bench, uint32_t entry, uint32_t src, uint32_t words)
{
    Cpu *cpu = bench->cpu;
    assert(cpu->exec.pc == 0 && cpu->bus.command == CONS32_BUS_IDLE);
    cpu->exec.pc = entry;
    cpu->exec.mir = cpu->control[entry];
    cpu->exec.decoded = cpu->decoded_control[entry];
    cpu->exec.a[1] = src;
    cpu->exec.a[3] = words;
    /* Batches overshoot back into the useful loop by at most 31 edges. */
    uint32_t first = (uint32_t)cpu->exec.clocks;
    for (uint32_t i = 0; cpu->exec.pc != 0 && i <= words; i++) {
        batch(bench, 32);
    }
    assert(cpu->exec.pc == 0);
    return (uint32_t)cpu->exec.clocks - first;
}

static uint32_t feed_legacy(Bench *bench, uint32_t future)
{
    Cpu *cpu = bench->cpu;
    uint32_t edges = 0;
    for (uint32_t side = 0; side < 2; side++) {
        for (uint32_t i = 0; i < BLOCK; i += 2) {
            uint32_t word = (uint16_t)av_wave(future + i, side) |
                            ((uint32_t)(uint16_t)av_wave(future + i + 1, side) << 16);
            le_write(bench->ram + AUDIO_SOURCE + 2 * i, word);
        }
        cpu->exec.a[2] = SOUND_DATA;
        cpu->exec.a[4] = SOUND_ADDR;
        cpu->exec.m[0] = side * SRAM_RIGHT + 2 * (future % (2 * BLOCK));
        edges += run_cpu_copy(bench, AUDIO_ENTRY, AUDIO_SOURCE, BLOCK / 2);
    }
    return edges;
}

#if CONS32_ABI_VERSION >= 19
static void start_list(Bench *bench, uint32_t channel, uint32_t reg, uint32_t data)
{
    Cpu *cpu = bench->cpu;
    const ListDeviceView view = {.ram_bytes = CONS32_RAM_BYTES};
    assert(list_control_access(&cpu->list, bench->devices, &view, CONS32_BUS_WRITE,
                               LIST_CONTROL_BASE + 0x100 + 128 * channel + reg, data, 15,
                               CONS32_BUS_PROFILE_V5_1) == CONS32_BUS_READY);
}

static void start_pcm(Bench *bench)
{
    Cpu *cpu = bench->cpu;
    cpu->list.channels[0].config = (ListConfig){
        .list_base = LIST, .list_count = 1, .desc_base = DESCRIPTOR, .desc_count = 1,
        .data_base = RING, .data_bytes = 65536 * 4, .authority = LIST_SOUND,
    };
    le_write(bench->ram + LIST, UINT32_C(0x40000000));
    le_write(bench->ram + DESCRIPTOR, RING);
    le_write(bench->ram + DESCRIPTOR + 4, 65536);
    le_write(bench->ram + DESCRIPTOR + 8, CLIP);
    for (uint32_t i = 0; i < CLIP; i++) {
        le_write(bench->ram + RING + 4 * i, av_audio_word(i));
    }
    start_list(bench, 0, 0x24, 1);
    for (uint32_t i = 0; cpu->list.channels[0].state != LIST_STREAM_BOUND && i < 64; i++) {
        batch(bench, 1);
    }
    assert(cpu->list.channels[0].state == LIST_STREAM_BOUND);
    start_list(bench, 0, 0x48, CLIP);
}

static void start_stage(Bench *bench, uint32_t frame)
{
    Cpu *cpu = bench->cpu;
    for (uint32_t i = 0; list_channel_active(&cpu->list.channels[1]) && i < 64; i++) {
        batch(bench, 1);
    }
    assert(!list_channel_active(&cpu->list.channels[1]));
    cpu->list.channels[1].config = (ListConfig){
        .list_base = LIST + 32, .list_count = 3, .desc_base = DESCRIPTOR + 16, .desc_count = 1,
        .data_base = STAGE, .data_bytes = 4 * STAGE_WORDS, .authority = LIST_GRAPHICS,
    };
    le_write(bench->ram + LIST + 32, UINT32_C(0x30000000));
    le_write(bench->ram + LIST + 40, UINT32_C(0x80000000));
    le_write(bench->ram + LIST + 44, frame);
    le_write(bench->ram + DESCRIPTOR + 16, STAGE);
    le_write(bench->ram + DESCRIPTOR + 20, LIST_STAGE_BASE);
    le_write(bench->ram + DESCRIPTOR + 24, STAGE_WORDS);
    start_list(bench, 1, 0x24, 1);
}
#endif

static uint64_t nanoseconds(void)
{
    struct timespec now;
    assert(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return (uint64_t)now.tv_sec * UINT64_C(1000000000) + (uint64_t)now.tv_nsec;
}

static int compare_ns(const void *lhs, const void *rhs)
{
    uint64_t a = *(const uint64_t *)lhs;
    uint64_t b = *(const uint64_t *)rhs;
    return (a > b) - (a < b);
}

typedef struct {
    bool active, audio_only, resident;
    uint64_t timing[FRAMES], total_ns;
    uint32_t audio_edges, video_edges, misses, audio_hash;
} AvRun;

static void configure_bench(Bench *bench, const AvRun *run)
{
    bench->devices[CONS32_SCENE_OFFSET] = 1;
    av_sound_write(bench, SOUND_ADDR + 8, 0xffff);
    batch(bench, 1);
#if CONS32_ABI_VERSION >= 19
    cons32_machine_seq_reset(bench->cpu, bench->devices);
    if (run->active) {
        start_pcm(bench);
    }
#endif
    if (!run->active) {
        av_start_legacy(bench, run->resident ? CLIP : 2 * BLOCK, run->resident);
    }
    /* Match guest clock phase on all paths after STREAM's descriptor setup. */
    uint32_t warm = (uint32_t)bench_observe(bench, CONS32_CLOCKS);
    assert(warm <= 32);
    batch(bench, 32 - warm);
}

static void run_frames(Bench *bench, AvRun *run, uint8_t *pixels)
{
    for (uint32_t i = 0; i < FRAMES; i++) {
        uint64_t start = nanoseconds();
        av_prepare_stage(bench, i);
#if CONS32_ABI_VERSION >= 19
        if (run->active && !run->audio_only) {
            start_stage(bench, i + 1);
        }
#endif
        if (!run->active || run->audio_only) {
            run->video_edges += run_cpu_copy(bench, VIDEO_ENTRY, VIDEO_SOURCE, STAGE_WORDS);
        }
        if (!run->active && !run->resident && i != 0 && !(i & 1u) && (i + 2) < FRAMES) {
            run->audio_edges += feed_legacy(bench, i * SAMPLES + BLOCK);
        }
        uint32_t left = (uint32_t)cons32_machine_vblank_clocks(bench->devices, 1);
        batch(bench, left);
        run->timing[i] = nanoseconds() - start;
        run->total_ns += run->timing[i];
#if CONS32_ABI_VERSION >= 19
        const Cpu *cpu = bench->cpu;
        if (run->active && !run->audio_only &&
            (cpu->list.channels[1].events & LIST_EVENT_PUBLISHED) == 0) {
            run->misses++;
        }
#endif
        av_verify_frame(bench, pixels, i);
        run->audio_hash = av_verify_audio(bench, i * SAMPLES, run->audio_hash);
    }
}

static void report(Bench *bench, AvRun *run, uint32_t elapsed, uint32_t useful)
{
    qsort(run->timing, FRAMES, sizeof(run->timing[0]), compare_ns);
#if CONS32_ABI_VERSION >= 19
    const Cpu *cpu = bench->cpu;
    if (run->active) {
        assert(cpu->list.channels[0].state == LIST_DONE);
        assert((cpu->list.channels[0].events & LIST_EVENT_UNDERRUN) == 0 &&
               sound_pcm_underruns(bench->devices) == 0);
    }
    if (run->active && !run->audio_only) {
        assert(cpu->list.channels[1].events & LIST_EVENT_PUBLISHED);
        assert(cpu->list.channels[1].generation == FRAMES);
    }
#endif
    const char *name = run->audio_only ? "pcm" : run->active ? "active" : run->resident ? "resident" : "cpu";
    assert(run->misses == 0);
#if CONS32_ABI_VERSION >= 19
    if (trace != NULL) {
        av_trace_report(trace, CLIP, FRAMES * STAGE_WORDS);
        run->total_ns = 0;
    }
#endif
    printf("av\t%u\t%s\t%u\t%u\t%u\t%u\t%u\t%u\t%08x\t%.3f\t%.3f\n",
           CONS32_ABI_VERSION, name, FRAMES, elapsed, bench_a(bench, 0) - useful,
           run->audio_edges, run->video_edges, run->misses, run->audio_hash,
           run->total_ns != 0 ? 1000.0 * elapsed / (double)run->total_ns : 0,
           run->total_ns != 0 ? (double)run->timing[(99 * FRAMES + 99) / 100 - 1] / 1e6 : 0);
}

int main(int argc, char **argv)
{
    AvRun run = {
        .resident = argc == 2 && strcmp(argv[1], "resident") == 0,
        .active = argc == 2 && strcmp(argv[1], "active") == 0,
        .audio_only = argc == 2 && strcmp(argv[1], "pcm") == 0,
        .audio_hash = UINT32_C(2166136261),
    };
    run.active = run.active || run.audio_only;
#if CONS32_ABI_VERSION < 19
    assert(!run.active);
#else
    AvBusTrace counts = {.fifo_min = UINT32_MAX};
    if (argc == 3 && strcmp(argv[1], "active") == 0 && strcmp(argv[2], "trace") == 0) {
        run.active = true;
        trace = &counts;
    }
#endif
    Program program;
    Bench bench;
    emit_program(&program);
    bench_init(&bench, &program);
    uint8_t *pixels = malloc(CONS32_COMPOSE_MAX_BYTES);
    assert(pixels != NULL);
    configure_bench(&bench, &run);
    uint32_t useful = bench_a(&bench, 0);
    uint32_t first = (uint32_t)bench_observe(&bench, CONS32_CLOCKS);
    run_frames(&bench, &run, pixels);
    uint32_t elapsed = (uint32_t)bench_observe(&bench, CONS32_CLOCKS) - first;
    report(&bench, &run, elapsed, useful);
    free(pixels);
    bench_free(&bench);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
