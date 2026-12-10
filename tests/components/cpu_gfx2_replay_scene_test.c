/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_gfx2_replay_bench.h"
#include "gfx2_v1_scene.h"
#include "gfx2_v1_scenes.h"

/* Exact replay of a drawn scene and of a V1 machine. Stage 4's sprite scene (gfx2_v1_scene_test.c,
 * scene_sprites_priority) is forked in the middle of its frame, and every machine publishes the
 * V1 reference. A V1 machine with the Blitter queue claimed by a running sequencer channel shows
 * the CPU block v8 path unchanged by the eight new words. */

#define SCRATCH CONS32_BLIT_SCRATCH_BASE
#define KICK UINT32_C(0x1005c108)

/* The sprite scene committed on a V2 machine of the equivalence suite's sizes, under a
 * contract-9 CPU in the replay program. */
static void scene_bench(Bench *bench, const uint8_t *v1)
{
    Program program;
    replay_program(&program);
    list_bench_init(bench, &program);
    ((Cpu *)bench->cpu)->exec.fault_control = 0;
    free(bench->devices);
    bench->devices = gfx2_machine_sized(GFX2_V1_INPUT, GFX2_V1_MAP, GFX2_V1_OUTPUT, GFX2_V1_VRAM);
    assert(cons32_cpu_configure(bench->cpu, 9) == 1);
    const Gfx2V1Options options = {48, false};
    gfx2_v1_build(v1, bench->devices, &options);
    assert(replay_word(bench, GFX2_COMMIT_STATE) == GFX2_COMMIT_PENDING);
}

static void replay_draws(void)
{
    uint8_t *v1 = v1_scene_machine();
    v1_scene_sprites(v1);
    const uint8_t *reference = gfx2_v1_reference(v1);
    uint32_t size = video_read(v1, VIDEO_SCENE_SIZE);
    Bench bench;
    scene_bench(&bench, v1);
    replay_cpu_reg(&bench, REPLAY_CONTROL, GFX2_CONTROL_ONCE);
    replay_until(&bench, GFX2_FRAME_STATE, GFX2_FRAME_RUNNING, GFX2_VBLANK_EDGES + 1);
    uint32_t cost = replay_word(&bench, GFX2_FRAME_COST);
    replay_until(&bench, GFX2_FRAME_REMAINING, cost / 2, cost);
    assert(!gfx2_v1_equal(reference, bench.devices, size));

    Replay replay;
    replay_fork(&replay, &bench);
    replay_run(&replay, REPLAY_EDGES);
    for (uint32_t i = 0; i < REPLAY_MACHINES; i++) {
        const uint8_t *devices = replay.machine[i].devices;
        assert(gfx2_word(devices, GFX2_FRAME_PUBLISHED) == 1);
        assert(gfx2_v1_equal(reference, devices, size));
    }
    replay_free(&replay);
    bench_free(&bench);
    free(v1);
}

/* A V1 Blitter descriptor in the scratch window: a 32 x 16 fill of the 640 buffer. */
static void queue_descriptor(Bench *bench)
{
    const uint32_t words[] = {0, CONS32_MMIO_BASE, 0, 0, 0, 0, UINT32_C(0x00100020), 0x5a,
                              0, 0, 2, 0};
    for (uint32_t i = 0; i < sizeof words / sizeof *words; i++) {
        le_write(bench->devices + CONS32_BLIT_SCRATCH_OFFSET + 4 * i, words[i]);
    }
}

/* Channel 0 claims the Blitter queue and drains it at the next vertical blank, two edges away. */
static void replay_v1(void)
{
    Bench bench;
    video_list_bench(&bench);
    video_list_blank_in(&bench, 2);
    assert(video_list_cpu_write(&bench, VIDEO_REG(0xa4), 1) == CONS32_BUS_READY);
    queue_descriptor(&bench);
    assert(video_list_cpu_write(&bench, VIDEO_REG(0x10c), 1) == CONS32_BUS_READY);
    assert(video_list_cpu_write(&bench, VIDEO_REG(0xac), 1) == CONS32_BUS_READY);
    const uint32_t list[] = {KICK, SCRATCH, 0, 0};
    video_list_program(&bench, 0, list, 4,
                       (ListConfig){.graphics_base = SCRATCH, .graphics_bytes = 64});
    video_list_wait(&bench, 0, LIST_DRAINING, 64);
    assert(!graphics_is_v2(bench.devices));
    assert(video_read(bench.devices, VIDEO_BLIT_QUEUE_STATUS) == 3);

    Replay replay;
    replay_fork(&replay, &bench);
    replay_run(&replay, REPLAY_EDGES);
    const uint8_t *devices = replay.machine[1].devices;
    assert(((const Cpu *)replay.machine[1].cpu)->list.channels[0].state == LIST_DONE);
    assert(video_read(devices, VIDEO_BLIT_QUEUE_STATUS) == 0x10000);
    assert(devices[CONS32_RASTER_640_PAGE0_OFFSET] == 0x5a);
    replay_free(&replay);
    bench_free(&bench);
}

void test_cpu_gfx2_replay_scene(void)
{
    replay_draws();
    replay_v1();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
