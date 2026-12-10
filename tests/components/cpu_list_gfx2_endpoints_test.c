/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_list_gfx2_test.h"

#include "../../hardware/cpu/snapshot_list_check.h"

/* Sequencer endpoint retirement on a Graphics V2 machine (ruling T12): endpoint classes the
 * V2 selection keeps or drops, the unlisted-target equivalence, restore, WAIT and the array. */

#define MOVE_WORD(address) (UINT32_C(0x10000000) | ((address) & 0x0fffffffu))

typedef struct {
    uint32_t state, phase, error, error_address, edges;
    bool bus_request;
} Outcome;

/* Runs the channel until it errors, recording whether any bus request touched the window. */
static Outcome run_to_error(Bench *bench, uint32_t window, uint32_t bytes)
{
    Outcome out = {0};
    for (uint32_t i = 0; i < 64 && video_list_channel(bench, 0)->state != LIST_ERROR; i++) {
        uint32_t report[8];
        assert(list_bench_step(bench, report) != CONS32_TRAPPED);
        out.edges++;
        out.bus_request |= report[0] != CONS32_BUS_IDLE && report[1] - window < bytes;
    }
    const ListChannel *channel = video_list_channel(bench, 0);
    out.state = channel->state;
    out.phase = channel->phase;
    out.error = channel->error;
    out.error_address = channel->error_address;
    return out;
}

static Outcome move_outcome(uint32_t target)
{
    Bench bench;
    v2_bench(&bench);
    uint32_t words[] = {MOVE_WORD(target), 0, 0, 0};
    video_list_program(&bench, 0, words, 4, (ListConfig){0});
    Outcome out = run_to_error(&bench, target, 4);
    assert(out.state == LIST_ERROR && out.error == LIST_RANGE);
    assert_v1_words_zero(bench.devices);
    bench_free(&bench);
    return out;
}

static void expect_same(Outcome got, Outcome want, uint32_t address)
{
    assert(got.state == want.state && got.phase == want.phase && got.error == want.error);
    assert(got.edges == want.edges);
    assert(got.error_address == address);
}

static void v2_retired_moves(void)
{
    uint32_t unlisted = VIDEO_REG(0x008);
    Outcome want = move_outcome(unlisted);
    assert(want.error_address == unlisted);
    const uint32_t targets[] = {VIDEO_REG(0x004), VIDEO_REG(0x094), VIDEO_REG(0x108)};
    for (uint32_t i = 0; i < sizeof targets / sizeof targets[0]; i++) {
        expect_same(move_outcome(targets[i]), want, targets[i]);
    }
}

static Outcome copy_outcome(uint32_t target)
{
    Bench bench;
    v2_bench(&bench);
    start_copy(&bench, target, 4);
    Outcome out = run_to_error(&bench, target, 16);
    assert(out.state == LIST_ERROR && out.error == LIST_RANGE);
    assert(!out.bus_request);
    assert(video_list_channel(&bench, 0)->progress == 0);
    assert_v1_words_zero(bench.devices);
    bench_free(&bench);
    return out;
}

static void v2_retired_copies(void)
{
    uint32_t unlisted = UINT32_C(0xf0280000);
    Outcome want = copy_outcome(unlisted);
    const uint32_t targets[] = {
        CONS32_MMIO_BASE,   CONS32_GFX_BASE,    UINT32_C(0xf0200000), UINT32_C(0xf0240000),
        UINT32_C(0xf0248000), UINT32_C(0xf0250000), UINT32_C(0xf0254000), UINT32_C(0xf0256000),
        UINT32_C(0xf0260000), UINT32_C(0xf0264000), UINT32_C(0xf0270000)};
    for (uint32_t i = 0; i < sizeof targets / sizeof targets[0]; i++) {
        expect_same(copy_outcome(targets[i]), want, targets[i]);
    }
}

static void expect_copy_done(Bench *bench, uint32_t address, uint32_t count, uint32_t first)
{
    start_copy_from(bench, address, count, first);
    video_list_wait(bench, 0, LIST_DONE, 256);
    assert(cons32_devices_valid(bench->devices) == 1);
}

static void v2_kept_endpoints(void)
{
    Bench bench;
    v2_bench(&bench);
    expect_copy_done(&bench, CONS32_COPPER_BANK_BASE + 2 * CONS32_COPPER_BANK_BYTES, 2, 0x5a5a0001);
    assert(le_read(bench.devices + CONS32_V2_COPPER_BANK_OFFSET + 2 * CONS32_COPPER_BANK_BYTES +
                   4) == 0x5a5a0002);
    expect_copy_done(&bench, CONS32_COPPER_BANK_BASE + 3 * CONS32_COPPER_BANK_BYTES, 2, 0x5a5a0011);
    assert(le_read(bench.devices + CONS32_V2_COPPER_BANK_OFFSET + 3 * CONS32_COPPER_BANK_BYTES) ==
           0x5a5a0011);
    expect_copy_done(&bench, CONS32_GLYPH_MAP_BASE, 2, 0x5a5a0021);
    assert(le_read(bench.devices + CONS32_V2_GLYPH_MAP_OFFSET + 4) == 0x5a5a0022);
    expect_copy_done(&bench, CONS32_GLYPH_RAM_BASE, 2, 0x5a5a0031);
    assert(le_read(bench.devices + CONS32_V2_GLYPH_RAM_OFFSET) == 0x5a5a0031);

    /* The stage alias takes zero words (valid for every staged register). */
    start_copy_from(&bench, LIST_STAGE_BASE, 2, 0);
    uint32_t staged = 0;
    for (uint32_t i = 0; i < 256 && video_list_channel(&bench, 0)->state != LIST_DONE; i++) {
        assert(list_bench_step(&bench, NULL) != CONS32_TRAPPED);
        staged |= video_list_read(bench.devices, VIDEO_LIST_STAGE_COVERAGE);
    }
    assert(video_list_channel(&bench, 0)->state == LIST_DONE && (staged & 3u) == 3u);
    assert_v1_words_zero(bench.devices);
    bench_free(&bench);

    /* MOVE to DISPLAY_COPPER delivers its value. */
    v2_bench(&bench);
    uint32_t words[] = {MOVE_WORD(VIDEO_REG(0x09c)), 3, 0, 0};
    video_list_program(&bench, 0, words, 4, (ListConfig){0});
    video_list_wait(&bench, 0, LIST_DONE, 64);
    assert(video_extension_read(bench.devices, VIDEO_DISPLAY_COPPER_SELECT) == 3);
    bench_free(&bench);
}

static void v2_scratch_claim(void)
{
    ListConfig claim = {.list_base = LIST_WORD, .list_count = 1, .authority = LIST_GRAPHICS,
                        .graphics_base = CONS32_BLIT_SCRATCH_BASE, .graphics_bytes = 64};
    for (uint32_t v2 = 0; v2 < 2; v2++) {
        Bench bench;
        if (v2) {
            v2_bench(&bench);
        } else {
            video_list_bench(&bench);
        }
        video_list_channel(&bench, 0)->config = claim;
        le_write(bench.ram + LIST_WORD, 0);
        le_write(bench.ram + LIST_WORD + 4, 0);
        uint64_t result = video_list_cpu_write(&bench, VIDEO_CHANNEL_REG(0, 0x24), 1);
        assert(result == (v2 ? BUS_REFUSAL(VALUE) : CONS32_BUS_READY));
        bench_free(&bench);
    }
}

static uint32_t edges_to_done(Bench *bench)
{
    uint32_t words[] = {UINT32_C(0x20000003), 0, 0, 0};
    video_list_program(bench, 0, words, 4, (ListConfig){0});
    uint32_t edges = 0;
    while (video_list_channel(bench, 0)->state != LIST_DONE && edges < 64) {
        assert(list_bench_step(bench, NULL) != CONS32_TRAPPED);
        edges++;
    }
    assert(video_list_channel(bench, 0)->state == LIST_DONE);
    return edges;
}

static void v2_wait_blitter(void)
{
    Bench v1;
    video_list_bench(&v1);
    uint32_t idle = edges_to_done(&v1);
    bench_free(&v1);
    Bench v2;
    v2_bench(&v2);
    assert(edges_to_done(&v2) == idle);
    bench_free(&v2);
}

static void v2_array_untouched(void)
{
    Bench bench;
    v2_bench(&bench);
    uint32_t words[] = {MOVE_WORD(VIDEO_REG(0x09c)), 2, 0, 0};
    video_list_program(&bench, 0, words, 4, (ListConfig){0});
    assert(video_list_cpu_write(&bench, VIDEO_REG(0x09c), 1) == CONS32_BUS_READY);
    assert(video_list_cpu_write(&bench, VIDEO_REG(0x0f0), 0) == CONS32_BUS_READY);
    video_list_wait(&bench, 0, LIST_DONE, 64);
    assert(video_list_cpu_write(&bench, VIDEO_REG(0x0b0), 1) == CONS32_BUS_READY);
    assert(video_list_cpu_write(&bench, VIDEO_REG(0x0f0), 1) == CONS32_BUS_READY);
    assert(cons32_devices_valid(bench.devices) == 1);
    assert_v1_words_zero(bench.devices);
    bench_free(&bench);
}

/* Restore: a V1 snapshot is checked against a V2 device array. Moves and copies the V1
 * selection allows but V2 retires must fail, and the kept ones must pass. */
static void v2_restore_timed_move(void)
{
    const struct { uint32_t address, valid_v2; } cases[] = {
        {VIDEO_REG(0x09c), 1}, {VIDEO_REG(0x004), 0}, {VIDEO_REG(0x094), 0}, {VIDEO_REG(0x108), 0}};
    for (uint32_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        Bench bench;
        video_list_bench(&bench);
        Cpu *cpu = bench.cpu;
        ListChannel *job = &cpu->list.channels[0];
        cpu->exec.clocks = 100;
        cpu->list.cooldown_valid = true;
        cpu->list.last_timed_edge = cpu->list.timed_edge = 105;
        cpu->list.timed_channel = 1;
        cpu->list.timed_generation = job->generation;
        job->wait_mode = 5;
        job->wait_operand = 105;
        job->pair[0] = UINT32_C(0x20000005);
        job->pair[1] = 105;
        job->adjacent[0] = MOVE_WORD(cases[i].address);
        job->adjacent[1] = 0;
        job->config.authority = LIST_SOUND | LIST_GRAPHICS | 0x100;
        assert(snapshot_list_timing_valid(cpu, false));
        assert(snapshot_list_timing_valid(cpu, true) == (cases[i].valid_v2 != 0));
        bench_free(&bench);
    }
}

static void restore_copy(uint32_t target, bool valid_v2)
{
    Bench bench;
    video_list_bench(&bench);
    uint8_t *v2 = calloc(V2_BYTES, 1);
    assert(v2 != NULL);
    assert(cons32_devices_configure(v2, V2_BYTES, CONS32_GRAPHICS_V2, 65536, 16384, 32768,
                                    16777216) == V2_BYTES);
    cons32_devices_reset(v2, CONS32_RAM_BYTES);
    start_copy_from(&bench, target, 8, 0);
    Cpu *cpu = bench.cpu;
    const ListChannel *job = &cpu->list.channels[0];
    for (uint32_t i = 0; i < 128 && job->phase != LIST_PHASE_COPY_READ &&
                         job->phase != LIST_PHASE_COPY_WRITE;
         i++) {
        assert(list_bench_step(&bench, NULL) != CONS32_TRAPPED);
    }
    assert(job->phase == LIST_PHASE_COPY_READ || job->phase == LIST_PHASE_COPY_WRITE);
    assert(cons32_machine_state_valid(cpu, bench.devices, CONS32_RAM_BYTES) == 1);
    assert(cons32_cpu_configure(cpu, 9) == 1);
    assert(cons32_machine_state_valid(cpu, v2, CONS32_RAM_BYTES) == (valid_v2 ? 1 : 0));
    free(v2);
    bench_free(&bench);
}

static void v2_restore_pending_copy(void)
{
    const uint32_t retired[] = {UINT32_C(0xf0200000), UINT32_C(0xf0240000), UINT32_C(0xf0250000),
                                UINT32_C(0xf0254000), UINT32_C(0xf0256000), UINT32_C(0xf0248000)};
    for (uint32_t i = 0; i < sizeof retired / sizeof retired[0]; i++) {
        restore_copy(retired[i], false);
    }
    restore_copy(CONS32_COPPER_BANK_BASE + 2 * CONS32_COPPER_BANK_BYTES, true);
    restore_copy(CONS32_GLYPH_RAM_BASE, true);
}

void test_cpu_list_gfx2_endpoints(void)
{
    v2_restore_timed_move();
    v2_restore_pending_copy();
    v2_kept_endpoints();
    v2_retired_moves();
    v2_retired_copies();
    v2_scratch_claim();
    v2_wait_blitter();
    v2_array_untouched();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
