/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package emulatorbench

import "core:fmt"
import "core:os"
import "core:slice"
import "core:strconv"
import "core:time"
import "cons32:simulator/machine"

WARMUP :: 360
READY_LIMIT :: 120
SAMPLES :: 120
MIN_SCENES :: 10
PANEL_FLIPS :: 0x0b8
TRACE_EDGES :: 8_000_000 // 30 frames, traced edge by edge when CONS32_BUS_IDLE_RUNS is set

main :: proc() {
	if len(os.args) != 4 {
		fmt.eprintln("Usage: cons32-emulatorbench KERNEL.c32n SOCCER.img PANEL.img")
		os.exit(2)
	}
	minimum: int
	floor := os.get_env("CONS32_EMULATOR_MIN_MHZ", context.temp_allocator)
	if floor != "" {
		ok: bool
		minimum, ok = strconv.parse_int(floor)
		if !ok || minimum < 0 {
			fmt.eprintln("CONS32_EMULATOR_MIN_MHZ must be a nonnegative integer")
			os.exit(2)
		}
	}
	image, err := os.read_entire_file(os.args[1], context.allocator)
	if err != nil {
		fmt.eprintfln("Could not read %s", os.args[1])
		os.exit(2)
	}
	defer delete(image)
	trace := os.get_env("CONS32_BUS_IDLE_RUNS", context.temp_allocator) != ""
	mode, valid := debug_mode()
	if !valid {
		os.exit(2)
	}
	config, config_ok := bench_config()
	if !config_ok {
		os.exit(2)
	}
	soccer := benchmark("Robo-Soccer duel", image, os.args[2], false, minimum, trace, mode, config)
	panel := benchmark("1024 x 768 panel", image, os.args[3], true, minimum, trace, mode, config)
	if !soccer || !panel {
		os.exit(1)
	}
}

warm_workload :: proc(system: ^machine.Machine, panel: bool) -> bool {
	warm, ok := machine.run_vblanks(system, WARMUP)
	if !ok || warm.state.phase == .Halted || warm.state.fault != .None {
		return false
	}
	v2 := is_v2(system.config)
	if panel && !v2 {
		return true
	}
	for attempts in 0 ..= READY_LIMIT {
		if published_count(system) != 0 {
			return true
		}
		if attempts == READY_LIMIT {
			break
		}
		// Time the live workload once its loader has reached the first visible output.
		warm, ok = machine.run_vblanks(system, 1)
		if !ok || warm.state.phase == .Halted || warm.state.fault != .None {
			break
		}
	}
	return false
}

benchmark :: proc(
	label: string,
	image: []byte,
	disk: string,
	panel: bool,
	minimum: int,
	trace: bool,
	mode: Debug_Mode,
	config: machine.Machine_Config,
) -> bool {
	system: machine.Machine
	if !machine.init(&system, config = config) {
		fmt.eprintln("Could not initialize the benchmark machine")
		return false
	}
	defer machine.destroy(&system)
	if is_v2(config) {
		fmt.printfln("%s | V2 machine, %d device bytes", label, len(system.devices))
	}
	if !machine.load_disk_file(&system, disk) || !machine.load_native(&system, image) {
		fmt.eprintfln("Could not load benchmark %s", label)
		return false
	}
	if !warm_workload(&system, panel) {
		fmt.eprintfln("%s did not produce output during warmup", label)
		if is_v2(config) {
			fmt.eprintln(V2_NEEDS_DRIVER)
		}
		return false
	}
	if !start_debug(&system, mode) {
		fmt.eprintfln("Could not start %v for %s", mode, label)
		return false
	}
	before := published_count(&system)
	samples: [SAMPLES]time.Duration
	idle_before := machine.bus_idle(&system)
	clocks: u64
	total: time.Duration
	for &sample in samples {
		start := time.tick_now()
		result, ran := measure_step(&system, mode)
		sample = time.tick_since(start)
		if !ran || result.state.phase == .Halted || result.state.fault != .None {
			fmt.eprintfln("%s stopped during measurement", label)
			return false
		}
		clocks += result.clocks
		total += sample
	}
	idle := machine.bus_idle_since(machine.bus_idle(&system), idle_before)
	if !verify_workload(&system, panel, before) {
		fmt.eprintfln("%s did not publish the expected output", label)
		return false
	}
	slice.sort(samples[:])
	mhz := f64(clocks) / time.duration_seconds(total) / 1_000_000
	p99 := time.duration_seconds(samples[(99 * SAMPLES + 99) / 100 - 1]) * 1_000
	fmt.printfln("%s | %v | %d edges | %.2f MHz | %.2f ms p99", label, mode, clocks, mhz, p99)
	fmt.printfln("%s bus | %s", label, machine.bus_idle_text(idle))
	if trace {
		runs: machine.Idle_Trace
		machine.trace_bus_idle(&system, &runs, TRACE_EDGES)
		machine.close_idle_trace(&runs)
		machine.print_idle_trace(label, runs)
	}
	if mhz < f64(minimum) {
		fmt.eprintfln("%s fell below %d MHz", label, minimum)
		return false
	}
	return true
}

verify_workload :: proc(system: ^machine.Machine, panel: bool, before: u32) -> bool {
	width, height := machine.frame_size(system)
	if is_v2(system.config) {
		return published_count(system) > before
	}
	if panel {
		flips, _ := machine.video_peek(system, PANEL_FLIPS)
		return width == 1024 && height == 768 && flips > 0
	}
	scenes := published_count(system) - before
	fmt.printfln("Robo-Soccer published %d scenes in %d vblanks", scenes, SAMPLES)
	// A behaviour check (ruling G1-R12): the duel keeps publishing scenes. The count is measured,
	// not validated, so the floor only catches a hang.
	return width == 640 && height == 480 && scenes >= MIN_SCENES
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
