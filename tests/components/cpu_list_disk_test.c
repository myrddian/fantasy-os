/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_list_bus_test.h"

#include "../../hardware/devices/disk.h"
#include "../../hardware/devices/internal.h"
#include "list_system_disk.h"

#define DESTINATION UINT32_C(0x4000)
#define TEST_LBA UINT32_C(7)
#define CHANNEL_BASE (LIST_CONTROL_BASE + 0x100)
#define CONTROL (CHANNEL_BASE + 0x24)
#define BUSY_REPLY (CONS32_BUS_READY | CONS32_BUS_REFUSED | \
                    ((uint64_t)CONS32_REFUSAL_BUSY << CONS32_BUS_REFUSAL_SHIFT))
#define VALUE_REPLY (CONS32_BUS_READY | CONS32_BUS_REFUSED | \
                     ((uint64_t)CONS32_REFUSAL_VALUE << CONS32_BUS_REFUSAL_SHIFT))

static uint8_t *sector(Bench *bench)
{
    return bench->devices + CONS32_DISK_OFFSET + TEST_LBA * CONS32_SECTOR_BYTES;
}

static void disk_bench_init(Bench *bench)
{
    Program program;
    list_loop(&program);
    emit(&program, (Microinstruction){.alu = ALU_PASS_L, .mem = MEM_STORE,
                                      .seq = SEQ_JUMP, .cond = COND_ALWAYS});
    emit(&program, (Microinstruction){.alu = ALU_PASS_L, .mem = MEM_LOAD,
                                      .seq = SEQ_JUMP, .cond = COND_ALWAYS});
    list_bench_init(bench, &program);
    assert(cons32_disk_service(bench->devices, 32)); /* A scheduled media reply for this edge trace. */
    Cpu *cpu = bench->cpu;
    cpu->exec.fault_control = 0;
    for (uint32_t index = 0; index < CONS32_SECTOR_BYTES; index++) {
        sector(bench)[index] = (uint8_t)(75u * index + 43);
    }
}

static uint64_t cpu_access(Bench *bench, uint32_t command, uint32_t address, uint32_t data)
{
    Cpu *cpu = bench->cpu;
    /* Resume the CPU at the fixture's real load or store microinstruction. */
    assert(cpu->bus.command == CONS32_BUS_IDLE && cpu->list_bus.request.command == CONS32_BUS_IDLE);
    uint32_t pc = command == CONS32_BUS_WRITE ? 1 : 2;
    cpu->exec.pc = pc;
    cpu->exec.mir = cpu->control[pc];
    cpu->exec.decoded = cpu->decoded_control[pc];
    cpu->exec.a[0] = address;
    cpu->exec.m[0] = data;
    assert(list_bench_step(bench, NULL) == CONS32_ADVANCED);
    uint32_t edge[8];
    assert(list_bench_step(bench, edge) == CONS32_RETIRED);
    assert(edge[0] == command && edge[1] == address && edge[5] == 1);
    return (uint64_t)edge[7] << 32 | edge[6];
}

static uint64_t write_word(Bench *bench, uint32_t address, uint32_t data)
{
    return cpu_access(bench, CONS32_BUS_WRITE, address, data);
}

static void configure(Bench *bench, uint32_t channel, uint32_t data_base, uint32_t lba)
{
    uint32_t base = CHANNEL_BASE + 0x80 * channel;
    assert(write_word(bench, base + 0x10, data_base) == CONS32_BUS_READY);
    assert(write_word(bench, base + 0x14, CONS32_SECTOR_BYTES) == CONS32_BUS_READY);
    assert(write_word(bench, base + 0x18, LIST_AUTHORITY_DISK) == CONS32_BUS_READY);
    assert(write_word(bench, base + 0x50, lba) == CONS32_BUS_READY);
}

static void hard_run(Bench *bench, uint32_t count)
{
    uint32_t clocks, retired;
    assert(cons32_machine_run(bench->cpu, bench->ram, bench->rom, CONS32_RAM_BYTES, bench->devices,
                              count, 1, &clocks, &retired) == CONS32_RETIRED);
    assert(clocks == count && retired == count);
}

static void sector_edges_and_state(void)
{
    Bench bench;
    disk_bench_init(&bench);
    Cpu *cpu = bench.cpu;
    assert(cpu_access(&bench, CONS32_BUS_READ, LIST_CONTROL_BASE + 0x18, 0) ==
           (CONS32_BUS_READY | 7));
    configure(&bench, 0, DESTINATION, TEST_LBA);
    assert(write_word(&bench, CONTROL, 1) == VALUE_REPLY); /* ordinary START */
    assert(reg_read(bench.devices, DISK_STATUS) == DISK_IDLE);
    assert(write_word(&bench, CONTROL, 4) == CONS32_BUS_READY);
    ListChannel *job = &cpu->list.channels[0];
    assert(job->generation == 1 && job->phase == LIST_PHASE_DISK_WAIT && job->state == LIST_WAITING);
    assert(reg_read(bench.devices, DISK_WAIT) == 31 && list_disk_state_valid(&cpu->list, bench.devices,
                                                                            CONS32_RAM_BYTES));

    list_snapshot_replay(&bench, 30);
    assert(job->phase == LIST_PHASE_DISK_WAIT && reg_read(bench.devices, DISK_WAIT) == 1);
    assert(list_bench_step(&bench, NULL) == CONS32_RETIRED);
    assert(reg_read(bench.devices, IRQ_PENDING) == (1u << IRQ_DISK));
    assert(job->phase == LIST_PHASE_COPY_READ && job->state == LIST_RUNNING);
    assert(cpu->list_bus.request.command == CONS32_BUS_IDLE);

    for (uint32_t index = 0; index < 128; index++) {
        uint32_t edge[8];
        assert(list_bench_step(&bench, edge) == CONS32_RETIRED && edge[5] == 0);
        assert(list_bench_step(&bench, edge) == CONS32_RETIRED);
        assert(edge[0] == CONS32_BUS_READ && edge[1] == DISK_BASE + 4 * index);
        assert(edge[5] == 2 && edge[7] == 1 && job->progress == index);
        assert(list_bench_step(&bench, edge) == CONS32_RETIRED && edge[5] == 0);
        assert(list_bench_step(&bench, edge) == CONS32_RETIRED);
        assert(edge[0] == CONS32_BUS_WRITE && edge[1] == DESTINATION + 4 * index);
        assert(edge[5] == 2 && edge[7] == 0 && job->progress == index);
        assert(list_bench_step(&bench, edge) == CONS32_RETIRED);
        assert(edge[5] == 2 && edge[7] == 1 && job->progress == index + 1);
        assert(list_disk_state_valid(&cpu->list, bench.devices, CONS32_RAM_BYTES));
    }
    assert(job->state == LIST_DONE && job->pc == 1 && job->flags == (LIST_WORD0 | LIST_WORD1));
    assert(job->pair[0] == 0 && job->events == LIST_EVENT_DONE && job->desc_read == 0);
    assert(reg_read(bench.devices, IRQ_PENDING) == ((1u << IRQ_DISK) | (1u << IRQ_SEQUENCER)));
    for (uint32_t index = 0; index < CONS32_SECTOR_BYTES; index++) {
        assert(bench.ram[DESTINATION + index] == (uint8_t)(75u * index + 43));
        assert(sector(&bench)[index] == (uint8_t)(75u * index + 43));
    }
    assert(write_word(&bench, CHANNEL_BASE + 0x50, UINT32_MAX) == CONS32_BUS_READY);
    assert(list_disk_state_valid(&cpu->list, bench.devices, CONS32_RAM_BYTES));
    assert(write_word(&bench, DISK_COMMAND_ADDRESS, 0) == CONS32_BUS_READY);
    assert(reg_read(bench.devices, DISK_STATUS) == DISK_IDLE);
    bench_free(&bench);
}

static void claim_and_cancel(void)
{
    Bench bench;
    disk_bench_init(&bench);
    Cpu *cpu = bench.cpu;
    configure(&bench, 0, DESTINATION, TEST_LBA);
    configure(&bench, 1, DESTINATION + CONS32_SECTOR_BYTES, TEST_LBA + 1);
    assert(write_word(&bench, CONTROL, 4) == CONS32_BUS_READY);
    assert(write_word(&bench, CONTROL + 0x80, 4) == BUSY_REPLY);
    assert(cpu->list.channels[1].generation == 0);
    assert(write_word(&bench, DISK_LBA_ADDRESS, TEST_LBA + 1) == BUSY_REPLY);
    assert(write_word(&bench, DISK_COMMAND_ADDRESS, 0) == BUSY_REPLY);
    assert(write_word(&bench, DISK_BASE, UINT32_MAX) == BUSY_REPLY);
    assert(reg_read(bench.devices, DISK_LBA) == TEST_LBA);

    ListChannel *job = &cpu->list.channels[0];
    hard_run(&bench, reg_read(bench.devices, DISK_WAIT));
    assert(reg_read(bench.devices, DISK_STATUS) == DISK_COMPLETE);
    assert(write_word(&bench, DISK_LBA_ADDRESS, TEST_LBA + 1) == BUSY_REPLY);
    assert(write_word(&bench, DISK_COMMAND_ADDRESS, 0) == BUSY_REPLY);
    assert(write_word(&bench, DISK_BASE, UINT32_MAX) == BUSY_REPLY);
    assert(cpu_access(&bench, CONS32_BUS_READ, DISK_BASE, 0) ==
           (CONS32_BUS_READY | le_read(sector(&bench))));
    ListRequest purported;
    assert(list_request(&cpu->list, 0, &purported));
    purported.generation++;
    assert(list_disk_read_word(&cpu->list, bench.devices, &purported) == BUS_FAILURE);
    hard_run(&bench, 5);
    assert(job->progress == 1 && job->phase == LIST_PHASE_COPY_READ);
    assert(write_word(&bench, CONTROL, 2) == CONS32_BUS_READY);
    hard_run(&bench, 700);
    assert(job->state == LIST_CANCELLED && job->events == LIST_EVENT_CANCELLED && job->progress == 1);
    assert(job->pair[0] == UINT32_C(0x30000000) && job->desc_read == 0);
    assert(le_read(bench.ram + DESTINATION) == le_read(sector(&bench)));
    assert(le_read(bench.ram + DESTINATION + 4) == 0);
    assert(list_disk_state_valid(&cpu->list, bench.devices, CONS32_RAM_BYTES));
    assert(write_word(&bench, CONTROL + 0x80, 4) == BUSY_REPLY); /* ordinary ACK required */
    assert(write_word(&bench, DISK_COMMAND_ADDRESS, 0) == CONS32_BUS_READY);
    assert(write_word(&bench, CONTROL + 0x80, 4) == CONS32_BUS_READY);
    assert(write_word(&bench, CONTROL + 0x80, 2) == CONS32_BUS_READY);
    assert(reg_read(bench.devices, DISK_STATUS) == DISK_BUSY);
    hard_run(&bench, 40);
    assert(reg_read(bench.devices, DISK_STATUS) == DISK_COMPLETE);
    assert(le_read(bench.ram + DESTINATION + CONS32_SECTOR_BYTES) == 0);
    bench_free(&bench);
}

static void timed_move_overtakes_a_disk_write(void)
{
    Bench bench;
    disk_bench_init(&bench);
    Cpu *cpu = bench.cpu;
    configure(&bench, 0, DESTINATION, TEST_LBA);
    assert(write_word(&bench, CONTROL, 4) == CONS32_BUS_READY);
    hard_run(&bench, 31);
    assert(list_bench_step(&bench, NULL) == CONS32_RETIRED);
    list_bench_expect_port(&bench, CONS32_BUS_READ, DISK_BASE, 2);
    list_bench_timed(cpu, 2, cpu->exec.clocks + 1);

    uint32_t edge[8];
    assert(list_bench_step(&bench, edge) == CONS32_RETIRED);
    assert(edge[1] == DISK_BASE && edge[5] == 2 && edge[7] == 1);
    assert(cpu->list.channels[0].phase == LIST_PHASE_COPY_WRITE);
    list_bench_expect_port(&bench, CONS32_BUS_WRITE, VOICE, 4);
    assert(list_bench_step(&bench, edge) == CONS32_RETIRED);
    assert(edge[1] == VOICE && edge[5] == 4 && edge[7] == 1);
    assert(cpu->list.channels[0].progress == 0);
    assert(list_bench_step(&bench, NULL) == CONS32_RETIRED);
    list_bench_expect_port(&bench, CONS32_BUS_WRITE, DESTINATION, 2);
    bench_free(&bench);
}

static void bind_pcm(Bench *bench, uint32_t ring)
{
    uint32_t base = CHANNEL_BASE + 0x80;
    uint32_t descriptor = 0x5000;
    le_write(bench->ram + LIST_WORD, UINT32_C(0x40000000));
    le_write(bench->ram + descriptor, ring);
    le_write(bench->ram + descriptor + 4, 64);
    assert(write_word(bench, base, LIST_WORD) == CONS32_BUS_READY);
    assert(write_word(bench, base + 4, 1) == CONS32_BUS_READY);
    assert(write_word(bench, base + 8, descriptor) == CONS32_BUS_READY);
    assert(write_word(bench, base + 0x0c, 1) == CONS32_BUS_READY);
    assert(write_word(bench, base + 0x10, ring) == CONS32_BUS_READY);
    assert(write_word(bench, base + 0x14, 256) == CONS32_BUS_READY);
    assert(write_word(bench, base + 0x18, LIST_SOUND) == CONS32_BUS_READY);
    assert(write_word(bench, base + 0x24, 1) == CONS32_BUS_READY);
    hard_run(bench, 19);
    Cpu *cpu = bench->cpu;
    assert(cpu->list.stream_channel == 2 && cpu->list.channels[1].state == LIST_PRIMING);
}

static void critical_refill_overtakes_a_disk_write(void)
{
    const uint32_t ring = 0x6000;
    Bench bench;
    disk_bench_init(&bench);
    Cpu *cpu = bench.cpu;
    bind_pcm(&bench, ring);
    configure(&bench, 0, DESTINATION, TEST_LBA);
    assert(write_word(&bench, CONTROL, 4) == CONS32_BUS_READY);
    hard_run(&bench, 33);
    ListChannel *job = &cpu->list.channels[0];
    assert(job->phase == LIST_PHASE_COPY_WRITE && job->progress == 0);
    le_write(bench.ram + ring, UINT32_C(0x1617c9ca));
    assert(write_word(&bench, CHANNEL_BASE + 0x80 + 0x48, 1) == CONS32_BUS_READY);
    assert(cpu->list_bus.request.command == CONS32_BUS_IDLE);
    assert(list_bench_step(&bench, NULL) == CONS32_RETIRED);
    list_bench_expect_port(&bench, CONS32_BUS_READ, ring, 3);
    assert(cpu->list_bus.request.priority == LIST_CRITICAL);
    hard_run(&bench, 2);
    assert(sound_pcm_occupancy(bench.devices) == 1 && cpu->list.channels[1].pcm_head == 1);
    assert(job->progress == 0 && le_read(bench.ram + DESTINATION) == 0);
    hard_run(&bench, 3);
    assert(job->progress == 1 && le_read(bench.ram + DESTINATION) == le_read(sector(&bench)));
    bench_free(&bench);
}

static void reset_discards_pending_disk_write(void)
{
    Bench bench;
    disk_bench_init(&bench);
    Cpu *cpu = bench.cpu;
    configure(&bench, 0, DESTINATION, TEST_LBA);
    assert(write_word(&bench, CONTROL, 4) == CONS32_BUS_READY);
    hard_run(&bench, 40);
    assert(cpu->list.channels[0].progress == 1 && cpu->list_bus.waited == 1);
    list_bench_expect_port(&bench, CONS32_BUS_WRITE, DESTINATION + 4, 2);
    uint32_t prefix = le_read(sector(&bench));
    assert(le_read(bench.ram + DESTINATION) == prefix);
    assert(le_read(bench.ram + DESTINATION + 4) == 0 && le_read(sector(&bench) + 4) != 0);

    cons32_cpu_reset(cpu);
    cons32_devices_reset(bench.devices, CONS32_RAM_BYTES);
    assert(cpu->list.channels[0].state == LIST_IDLE && !cpu->list_bus.enabled);
    assert(reg_read(bench.devices, DISK_STATUS) == DISK_IDLE);
    cpu->list_bus.enabled = true;
    assert(list_bench_step(&bench, NULL) == CONS32_ADVANCED);
    hard_run(&bench, 700);
    assert(cpu->list.channels[0].state == LIST_IDLE && reg_read(bench.devices, IRQ_PENDING) == 0);
    assert(le_read(bench.ram + DESTINATION) == prefix && le_read(bench.ram + DESTINATION + 4) == 0);
    assert(le_read(sector(&bench)) == prefix);
    bench_free(&bench);
}

static void invalid_starts_preserve_device(void)
{
    Bench bench;
    disk_bench_init(&bench);
    Cpu *cpu = bench.cpu;
    configure(&bench, 0, CONS32_RAM_BYTES - CONS32_SECTOR_BYTES + 4, TEST_LBA);
    assert(write_word(&bench, CONTROL, 4) == VALUE_REPLY);
    configure(&bench, 0, DESTINATION + 1, TEST_LBA);
    assert(write_word(&bench, CONTROL, 4) == VALUE_REPLY);
    configure(&bench, 0, DESTINATION, CONS32_SECTOR_COUNT);
    assert(write_word(&bench, CONTROL, 4) == VALUE_REPLY);
    ListChannel *job = &cpu->list.channels[0];
    assert(job->generation == 0 && job->state == LIST_IDLE && job->events == 0);
    assert(reg_read(bench.devices, DISK_STATUS) == DISK_IDLE && reg_read(bench.devices, DISK_LBA) == 0);
    bench_free(&bench);
}

void test_cpu_list_disk(void)
{
    sector_edges_and_state();
    claim_and_cancel();
    timed_move_overtakes_a_disk_write();
    critical_refill_overtakes_a_disk_write();
    reset_discards_pending_disk_write();
    invalid_starts_preserve_device();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
