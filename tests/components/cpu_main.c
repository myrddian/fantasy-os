/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_test.h"

int main(void)
{
    test_alu_v1();
    test_decode_v1();
    test_memory_endpoint();
    test_ram_top_and_unmapped();
    test_ram_size_parameter();
    test_ram_size_register();
    test_sequencer();
    test_cpu_list_engine();
    test_cpu_list_bus();
    test_cpu_list_schedule();
    test_cpu_list_quiet();
    test_cpu_list_pcm();
    test_cpu_list_disk();
    test_cpu_list_timing();
    test_cpu_list_sample();
    test_cpu_list_stage();
    test_cpu_list_queue();
    test_cpu_list_video_guards();
    test_cpu_list_gfx2();
    test_cpu_list_gfx2_endpoints();
    test_cpu_gfx2_window();
    test_cpu_gfx2_quiet();
    test_cpu_gfx2_replay();
    test_cpu_gfx2_replay_bus();
    test_cpu_gfx2_replay_scene();
    test_cpu_contract();
    test_cpu_machine_valid();
    test_cpu_refresh();
    test_cpu_refresh_list();
    test_cpu_list_console();
    test_bus();
    test_stack();
    test_coherence();
    test_packed_native();
    test_packed_boundaries();
    test_return_stack();
    test_snapshot();
    test_snapshot_v8();
    test_irq();
    test_fault();
    test_mret();
    test_cpu_refusal();
    test_clock_context();
    test_device_refusal();
    test_bus_idle();
    puts("C components and clock transitions passed");
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
