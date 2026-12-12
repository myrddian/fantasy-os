/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_list_video_test.h"

/* The CPU bus contract: 8 is the reset default, 9 sets SYSTEM_FEATURES bit 3 and goes with a
 * Graphics V2 machine. */

#define SYSTEM_FEATURES (LIST_CONTROL_BASE + 0x18)
#define V2_BYTES UINT32_C(53095296)

/* The sequencer bus is off after a reset until the machine enables it. */
static uint32_t features(const Bench *bench)
{
    ((Cpu *)bench->cpu)->list_bus.enabled = true;
    uint32_t value = 0;
    assert(cons32_machine_seq_peek(bench->cpu, bench->devices, SYSTEM_FEATURES, &value) == 1);
    return value;
}

static void default_and_switch(void)
{
    Bench bench;
    video_list_bench(&bench);
    assert(features(&bench) == 7);
    assert(cons32_cpu_configure(bench.cpu, 9) == 1);
    assert(features(&bench) == 15);
    assert(cons32_cpu_configure(bench.cpu, 8) == 1);
    assert(features(&bench) == 7);
    bench_free(&bench);
}

static void rejects_other_values(void)
{
    Bench bench;
    video_list_bench(&bench);
    const uint32_t bad[] = {0, 7, 10, UINT32_MAX};
    for (uint32_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        assert(cons32_cpu_configure(bench.cpu, bad[i]) == 0);
        assert(features(&bench) == 7);
    }
    assert(cons32_cpu_configure(bench.cpu, 9) == 1);
    assert(cons32_cpu_configure(bench.cpu, 10) == 0);
    assert(features(&bench) == 15);
    bench_free(&bench);
}

static void reset_and_load_keep_it(void)
{
    Bench bench;
    video_list_bench(&bench);
    assert(cons32_cpu_configure(bench.cpu, 9) == 1);
    cons32_cpu_reset(bench.cpu);
    assert(features(&bench) == 15);
    assert(cons32_cpu_load_program(bench.cpu, ((Cpu *)bench.cpu)->control,
                                   ((Cpu *)bench.cpu)->dispatch) == 1);
    assert(features(&bench) == 15);
    bench_free(&bench);
}

/* A contract-8 CPU saves exactly the words it always did: nothing of the contract is stored. */
static void contract_8_snapshot_unchanged(void)
{
    Bench bench;
    video_list_bench(&bench);
    uint64_t before[CONS32_CPU_SNAPSHOT_WORDS], after[CONS32_CPU_SNAPSHOT_WORDS];
    cons32_cpu_save(bench.cpu, before);
    assert(cons32_cpu_configure(bench.cpu, 9) == 1);
    assert(cons32_cpu_configure(bench.cpu, 8) == 1);
    cons32_cpu_save(bench.cpu, after);
    assert(memcmp(before, after, sizeof before) == 0);
    bench_free(&bench);
}

/* REFRESH_AGE is always 0 under contract 8: a change of contract zeroes it, a repeat keeps it. */
static void contract_change_zeroes_refresh_age(void)
{
    Bench bench;
    video_list_bench(&bench);
    Cpu *cpu = bench.cpu;
    assert(cons32_cpu_configure(cpu, 9) == 1);
    cpu->refresh_age = 50;
    assert(cons32_cpu_configure(cpu, 9) == 1);
    assert(cpu->refresh_age == 50);
    assert(cons32_cpu_configure(cpu, 7) == 0);
    assert(cpu->refresh_age == 50);
    assert(cons32_cpu_configure(cpu, 8) == 1);
    assert(cpu->refresh_age == 0);
    cpu->refresh_age = 0;
    assert(cons32_cpu_configure(cpu, 9) == 1);
    assert(cpu->refresh_age == 0);
    bench_free(&bench);
}

static void agreement_with_devices(void)
{
    Bench bench;
    video_list_bench(&bench);
    uint8_t *v2 = calloc(V2_BYTES, 1);
    assert(v2 != NULL);
    assert(cons32_devices_configure(v2, V2_BYTES, CONS32_GRAPHICS_V2, 65536, 16384, 32768,
                                    16777216) == V2_BYTES);
    cons32_devices_reset(v2, CONS32_RAM_BYTES);

    assert(cons32_machine_state_valid(bench.cpu, bench.devices, CONS32_RAM_BYTES) == 1);
    assert(cons32_machine_state_valid(bench.cpu, v2, CONS32_RAM_BYTES) == 0);
    assert(cons32_cpu_configure(bench.cpu, 9) == 1);
    assert(cons32_machine_state_valid(bench.cpu, v2, CONS32_RAM_BYTES) == 1);
    assert(cons32_machine_state_valid(bench.cpu, bench.devices, CONS32_RAM_BYTES) == 0);
    free(v2);
    bench_free(&bench);
}

void test_cpu_contract(void)
{
    default_and_switch();
    rejects_other_values();
    reset_and_load_keep_it();
    contract_8_snapshot_unchanged();
    contract_change_zeroes_refresh_age();
    agreement_with_devices();
}
