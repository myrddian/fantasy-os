/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package loop_cache_test

import "core:bytes"
import "core:fmt"
import "core:os"
import "cons32:native"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

RUN_CLOCKS :: 100_000
IRQ_RUN :: 1
LIMIT_RUN :: 16
TIMER0_PERIOD :: 0xf0052000

Counts :: struct {
	clocks, ldl, stl: u64,
}

main :: proc() {
	check(len(os.args) == 3, "supply default and cached C32N fixtures")
	baseline, first_err := os.read_entire_file(os.args[1], context.allocator)
	check(first_err == nil, "read default fixture")
	defer delete(baseline)
	cached, second_err := os.read_entire_file(os.args[2], context.allocator)
	check(second_err == nil, "read cached fixture")
	defer delete(cached)

	base_points := loop_points(baseline, false)
	cache_points := loop_points(cached, true)
	base := exercise_loop(baseline, base_points, false)
	opt := exercise_loop(cached, cache_points, true)
	check(opt.clocks < base.clocks && opt.ldl < base.ldl && opt.stl == base.stl,
		"cache reduces clocks and loads while retaining the stores")
	exercise_irq(cached, cache_points)
	exercise_limit(baseline, 2, true)
	exercise_limit(baseline, 3, false)
	exercise_limit(cached, 3, true)
	exercise_limit(cached, 4, false)
	fmt.printfln("Loop cache default %d edges and %d LDL, cached %d edges and %d LDL, both %d STL",
		base.clocks, base.ldl, opt.clocks, opt.ldl, base.stl)
	fmt.println("Loop cache frame, ordered exits, exact snapshot, timer context switch and stack ceilings passed")
}

check :: proc(condition: bool, message: string, loc := #caller_location) {
	if !condition {
		fmt.eprintfln("%s(%d) loop cache check failed %s", loc.file_path, loc.line, message)
		os.exit(1)
	}
}

load_system :: proc(system: ^machine.Machine, image: []byte, mode: u32) {
	check(machine.init(system), "initialize machine")
	check(machine.load_native(system, image), "load compiler output")
	check(machine.send_mail(system, mode), "write fixture mode to mailbox")
}

run_to :: proc(system: ^machine.Machine, address: u32) -> machine.State {
	check(machine.set_breakpoint(system, address), "arm native breakpoint")
	result, stop := machine.run_until(system, RUN_CLOCKS)
	check(stop == .Breakpoint && result.state.native.ir_address == address, "stop at native dispatch")
	check(machine.clear_breakpoint(system, address), "release native breakpoint")
	return result.state
}

finish :: proc(system: ^machine.Machine, value: u32) -> machine.Run_Result {
	result, stop := machine.run_until(system, RUN_CLOCKS)
	state := result.state.native
	check(stop == .Halted && state.tos == value, "fixture reached expected halt value")
	check(state.rsp == state.rs_base && state.dsp + 4 == state.ds_base, "balanced native stacks")
	return result
}

profile_counts :: proc(system: ^machine.Machine) -> Counts {
	rows: [machine.PROFILE_OPCODE_COUNT]machine.Profile_Row
	check(machine.profile_stop(system), "stop measurement")
	report, ok := machine.profile_read(system, 0, rows[:])
	check(ok, "read measurement")
	counts := Counts{clocks = report.end_clock - report.start_clock}
	for row in report.opcodes {
		#partial switch native.Opcode(row.opcode) {
		case .LDL:
			counts.ldl = row.dispatches
		case .STL:
			counts.stl = row.dispatches
		}
	}
	return counts
}

exercise_loop :: proc(image: []byte, points: Loop_Points, cached: bool) -> Counts {
	system: machine.Machine
	load_system(&system, image, 0)
	defer machine.destroy(&system)
	check(machine.profile_start(&system, {mode = .Exact}), "start measurement")
	first := run_to(&system, points.backedge)
	observe_frame(&system, first, LOOP_STEP, cached)
	if cached {
		exercise_replay(&system, points)
	} else {
		check_updates(&system, points, cached)
		finish(&system, 0x600d)
	}
	return profile_counts(&system)
}

check_updates :: proc(system: ^machine.Machine, points: Loop_Points, cached: bool) {
	for value: u32 = LOOP_STEP * 2; value <= 56; value += LOOP_STEP {
		state := run_to(system, points.backedge)
		observe_frame(system, state, value, cached)
	}
}

exercise_replay :: proc(system: ^machine.Machine, points: Loop_Points) {
	fork: machine.Machine
	check(machine.init(&fork), "initialize snapshot replay fork")
	defer machine.destroy(&fork)
	snapshot := make([]byte, machine.snapshot_size(system))
	defer delete(snapshot)
	other := make([]byte, len(snapshot))
	defer delete(other)
	check(machine.save_snapshot(system, snapshot), "capture live cache in a snapshot")
	check(machine.restore_snapshot(&fork, snapshot), "restore live cache snapshot")
	check(machine.inspect(system) == machine.inspect(&fork), "restored cache checkpoint has identical CPU state")
	check_updates(system, points, true)
	check_updates(&fork, points, true)
	original := finish(system, 0x600d)
	replay := finish(&fork, 0x600d)
	check(replay == original, "snapshot resumes identical clocks, state and native stacks")
	check(machine.save_snapshot(system, snapshot) && machine.save_snapshot(&fork, other) &&
		bytes.equal(snapshot, other), "snapshot replay converges to identical machine bytes")
}

exercise_irq :: proc(image: []byte, points: Loop_Points) {
	system: machine.Machine
	load_system(&system, image, IRQ_RUN)
	defer machine.destroy(&system)
	before := run_to(&system, points.backedge)
	observe_frame(&system, before, LOOP_STEP, true)
	check(before.native.ie, "timer IRQ enabled by fixture")
	response := cpu.cons32_devices_bus_profile(&system.devices[0], .Write, TIMER0_PERIOD, 1, 0xf,
		cpu.BUS_PROFILE_V5_1)
	check(response == cpu.BUS_READY, "arm timer at the cache-live backedge")
	after := run_to(&system, points.header)
	timer := cpu.cons32_devices_bus_profile(&system.devices[0], .Read, TIMER0_PERIOD, 0, 0xf,
		cpu.BUS_PROFILE_V5_1)
	check(timer == cpu.BUS_READY, "timer handler stopped the timer before the header resumed")
	check(after.native.ie && after.native.rsp == before.native.rsp && after.native.dsp == before.native.dsp &&
		after.a[12] == before.a[12], "timer/context-switch round trip restores both stacks and FP")
	observe_frame(&system, after, LOOP_STEP, true)
	// The guest exit also demands a worker witness from the independent stack. It reads the
	// spilled cache word via the interrupted context's saved DSP, before switching back.
	finish(&system, 0x600d)
}

exercise_limit :: proc(image: []byte, words: u32, faults: bool) {
	system: machine.Machine
	load_system(&system, image, LIMIT_RUN + words)
	defer machine.destroy(&system)
	if !faults {
		finish(&system, 56)
		return
	}
	result, stop := machine.run_until(&system, RUN_CLOCKS)
	state := result.state
	code, _ := native.unpack(image)
	instruction, valid := native.decode_v6(code, int(state.native.ir_address))
	check(stop == .Faulted && state.fault == .Micro_Trap && (state.instruction >> 45) & 255 == 2,
		"first push beyond the available words raises reason 2")
	check(state.native.ir == u32(native.Opcode.LIT) && valid == .Valid &&
		instruction.op == .LIT && instruction.operand == 85 && state.native.dsp == state.native.ds_limit,
		"overflow is the expected packed LIT at the exact limit")
	value, readable := machine.peek_ram_word(&system, state.a[12] + LOOP_SLOT)
	check(readable && value == 0, "earlier frame initializer remains materialized after overflow")
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
