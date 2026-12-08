/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_list_video_test.h"

#include "../../hardware/devices/disk.h"
#include "list_internal.h"
#include "list_system_console.h"

#define TEXT_ROW UINT32_C(0xf00570a0)
#define GLYPH_ROW (CONS32_GLYPH_MAP_BASE + 512)
#define MODE_ADDRESS UINT32_C(0xf0056000)
#define SOURCE UINT32_C(0x8000)

static uint64_t launch_row(Bench *bench, uint32_t index, uint32_t address, uint32_t bytes)
{
    ListChannel *channel = video_list_channel(bench, index);
    channel->config = (ListConfig){
        .data_base = SOURCE, .data_bytes = bytes, .authority = LIST_AUTHORITY_CONSOLE,
        .system_target = address,
    };
    for (uint32_t i = 0; i < bytes / 4; i++) {
        le_write(bench->ram + SOURCE + 4 * i, UINT32_C(0x07aa0720) + i);
    }
    return video_list_cpu_write(bench, VIDEO_CHANNEL_REG(index, 0x24), 4);
}

static void exact_text_row(void)
{
    Bench bench;
    video_list_bench(&bench);
    Cpu *cpu = bench.cpu;
    uint8_t *text = bench.devices + CONS32_TEXT_OFFSET + 160;
    assert(launch_row(&bench, 0, TEXT_ROW + 4, 160) == BUS_REFUSAL(VALUE));
    assert(launch_row(&bench, 0, TEXT_ROW, 160) == CONS32_BUS_READY);
    uint64_t start = cpu->exec.clocks;
    for (uint32_t i = 0; i < 199; i++) {
        list_bench_step(&bench, NULL);
        assert(list_console_state_valid(&cpu->list, bench.devices, CONS32_RAM_BYTES));
    }
    ListChannel *channel = video_list_channel(&bench, 0);
    assert(channel->state == LIST_RUNNING && channel->progress == 39);
    assert(le_read(text + 156) == UINT32_C(0x07200720));
    list_bench_expect_port(&bench, CONS32_BUS_WRITE, TEXT_ROW + 156, 2);
    list_snapshot_replay(&bench, 1);
    assert(cpu->exec.clocks == start + 200 && channel->state == LIST_DONE && channel->progress == 40);
    assert(channel->pc == 1 && channel->pair[0] == 0 && channel->desc[1] == 0);
    assert(memcmp(text, bench.ram + SOURCE, 160) == 0);
    assert(video_list_cpu_write(&bench, VIDEO_CHANNEL_REG(0, 0x50), GLYPH_ROW) == CONS32_BUS_READY);
    assert(list_console_state_valid(&cpu->list, bench.devices, CONS32_RAM_BYTES));
    bench_free(&bench);
}

static void glyph_guards(void)
{
    Bench bench;
    video_list_bench(&bench);
    Cpu *cpu = bench.cpu;
    assert(video_list_cpu_write(&bench, VIDEO_REG(0x9c), 1) == CONS32_BUS_READY);
    assert(launch_row(&bench, 0, GLYPH_ROW, 512) == BUS_REFUSAL(BUSY));
    assert(video_list_cpu_write(&bench, VIDEO_REG(0x9c), 0) == CONS32_BUS_READY);
    assert(video_list_cpu_write(&bench, VIDEO_REG(0xf0), 1) == CONS32_BUS_READY);
    assert(launch_row(&bench, 0, GLYPH_ROW, 512) == CONS32_BUS_READY);
    assert(list_console_glyph_claimed(&cpu->list));
    assert(launch_row(&bench, 1, TEXT_ROW, 160) == BUS_REFUSAL(BUSY));
    assert(video_list_cpu_write(&bench, GLYPH_ROW, 0x211) == BUS_REFUSAL(BUSY));
    assert(video_list_cpu_write(&bench, VIDEO_REG(0xf4), 1) == BUS_REFUSAL(BUSY));
    assert(video_list_cpu_write(&bench, VIDEO_REG(0x9c), 1) == BUS_REFUSAL(BUSY));
    assert(video_list_cpu_write(&bench, VIDEO_REG(0x10), 1) == BUS_REFUSAL(BUSY));
    ListChannel *channel = video_list_channel(&bench, 0);
    assert(video_list_cpu_write(&bench, VIDEO_REG(VIDEO_GRAPHICS_RELEASE_REG), 1) == CONS32_BUS_READY);
    assert(channel->state == LIST_CANCELLED && channel->progress < 128);
    assert(!list_console_glyph_claimed(&cpu->list));
    assert(list_console_state_valid(&cpu->list, bench.devices, CONS32_RAM_BYTES));
    assert(video_list_cpu_write(&bench, GLYPH_ROW, 0xff23) == CONS32_BUS_READY);
    assert(launch_row(&bench, 0, GLYPH_ROW, 512) == CONS32_BUS_READY);
    uint64_t start = cpu->exec.clocks;
    video_list_wait(&bench, 0, LIST_DONE, 768);
    assert(cpu->exec.clocks == start + 768 && channel->progress == 128);
    assert(memcmp(bench.devices + CONS32_GLYPH_MAP_OFFSET + 512, bench.ram + SOURCE, 512) == 0);
    bench_free(&bench);
}

static void start_sound(Bench *bench)
{
    ListChannel *sound = video_list_channel(bench, 2);
    sound->config = (ListConfig){
        .list_base = UINT32_C(0x1000), .list_count = 1, .desc_base = UINT32_C(0x2000),
        .desc_count = 1, .data_base = UINT32_C(0x4000), .data_bytes = 256, .authority = LIST_SOUND,
    };
    le_write(bench->ram + 0x1000, UINT32_C(0x40000000));
    le_write(bench->ram + 0x2000, 0x4000);
    le_write(bench->ram + 0x2004, 64);
    le_write(bench->ram + 0x2008, 64);
    le_write(bench->ram + 0x4000, UINT32_C(0x7fff8000));
    assert(video_list_cpu_write(bench, VIDEO_CHANNEL_REG(2, 0x24), 1) == CONS32_BUS_READY);
    video_list_wait(bench, 2, LIST_PRIMING, 64);
    assert(video_list_cpu_write(bench, VIDEO_CHANNEL_REG(2, 0x48), 64) == CONS32_BUS_READY);
}

static void competing_copies(void)
{
    Bench bench;
    video_list_bench(&bench);
    Cpu *cpu = bench.cpu;
    assert(launch_row(&bench, 0, TEXT_ROW, 160) == CONS32_BUS_READY);
    assert(video_list_cpu_write(&bench, MODE_ADDRESS, 1) == BUS_REFUSAL(BUSY));
    assert(video_list_cpu_write(&bench, TEXT_ROW, 0x876) == BUS_REFUSAL(BUSY));
    ListChannel *disk = video_list_channel(&bench, 1);
    disk->config = (ListConfig){.data_base = 0xc000, .data_bytes = CONS32_SECTOR_BYTES,
                                .authority = LIST_AUTHORITY_DISK, .system_target = 7};
    uint8_t *sector = bench.devices + CONS32_DISK_OFFSET + 7 * CONS32_SECTOR_BYTES;
    memset(sector, 0x9e, CONS32_SECTOR_BYTES);
    assert(video_list_cpu_write(&bench, VIDEO_CHANNEL_REG(1, 0x24), 4) == CONS32_BUS_READY);
    start_sound(&bench);
    assert(cpu->list.stream_channel == 3 && list_channel_active(disk));
    assert(list_channel_active(video_list_channel(&bench, 0)));
    video_list_wait(&bench, 0, LIST_DONE, 2048);
    video_list_wait(&bench, 1, LIST_DONE, 2048);
    assert(memcmp(bench.devices + CONS32_TEXT_OFFSET + 160, bench.ram + SOURCE, 160) == 0);
    assert(memcmp(sector, bench.ram + 0xc000, CONS32_SECTOR_BYTES) == 0);
    assert(sound_pcm_underruns(bench.devices) == 0);
    bench_free(&bench);
}

void test_cpu_list_console(void)
{
    exact_text_row();
    glyph_guards();
    competing_copies();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
