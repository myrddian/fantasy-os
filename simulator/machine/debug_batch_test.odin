/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

// The batched breakpoint run (watch.odin) against the single-edge loop it replaced, and the
// sampled profile against a workload whose hot function is known.

// A loop of 40 that calls a short function each time and a longer one every iteration, with the
// timer interrupt parking the CPU in WAITIRQ every tenth pass so the quiet-edge skip runs too.
@(private = "file")
call_loop :: proc() -> (image: []byte, hot, cold: u32) {
	b: Builder
	branch(&b, .LIT, "handler")
	op(&b, .SETIVEC, .EI)
	lit(&b, 40)
	mark(&b, "loop")
	branch(&b, .CALL, "cold")
	branch(&b, .CALL, "hot")
	op(&b, .DUP)
	lit(&b, 10)
	op(&b, .MOD)
	branch(&b, .JZ, "park")
	mark(&b, "next")
	lit(&b, 1)
	op(&b, .SUB, .DUP)
	branch(&b, .JZ, "done")
	branch(&b, .JMP, "loop")
	mark(&b, "park")
	op(&b, .WAITIRQ)
	branch(&b, .JMP, "next")
	mark(&b, "done")
	op(&b, .HALT)
	mark(&b, "cold")
	cold = builder_pc(&b)
	op(&b, .NOP, .RET)
	mark(&b, "hot")
	hot = builder_pc(&b)
	lit(&b, 200)
	mark(&b, "spin")
	lit(&b, 1)
	op(&b, .SUB, .DUP)
	branch(&b, .JZ, "back")
	branch(&b, .JMP, "spin")
	mark(&b, "back")
	op(&b, .DROP, .RET)
	mark(&b, "handler")
	lit(&b, 1)
	lit(&b, IRQ_ACK)
	op(&b, .STORE, .IRET)
	return finish(&b), hot, cold
}

@(private = "file")
start_call_loop :: proc(t: ^testing.T, system: ^Machine, image: []byte) -> bool {
	if !testing.expect(t, init(system)) {
		return false
	}
	if !testing.expect(t, load_native(system, image)) {
		return false
	}
	devices := &system.devices[0]
	ok := cpu.cons32_devices_bus(devices, .Write, TIMER0_PERIOD, 3001, 15) == cpu.BUS_READY
	ok &&= cpu.cons32_devices_bus(devices, .Write, IRQ_ENABLE, 1, 15) == cpu.BUS_READY
	return testing.expect(t, ok)
}

@(test)
batched_breakpoints_stop_where_single_edges_do :: proc(t: ^testing.T) {
	image, hot, cold := call_loop()
	defer delete(image)
	batch, single: Machine
	defer destroy(&batch)
	defer destroy(&single)
	if !start_call_loop(t, &batch, image) || !start_call_loop(t, &single, image) {
		return
	}
	for system in ([?]^Machine{&batch, &single}) {
		testing.expect(t, set_breakpoint(system, hot) && set_breakpoint(system, cold))
	}
	a := make([]byte, snapshot_size(&batch))
	defer delete(a)
	b := make([]byte, len(a))
	defer delete(b)
	hits := 0
	for _ in 0..<200 {
		// A budget that ends mid-run as well as at breakpoints.
		expected, expected_reason := single_edge_run(&single, 7919, true)
		actual, reason := run_until(&batch, 7919)
		testing.expect_value(t, reason, expected_reason)
		testing.expect_value(t, actual, expected)
		if !testing.expect(t, save_snapshot(&batch, a) && save_snapshot(&single, b)) || string(a) != string(b) {
			testing.expect(t, false, "the snapshots differ")
			return
		}
		if reason == .Breakpoint {
			hits += 1
			testing.expect(t, actual.state.native.ir_address == hot || actual.state.native.ir_address == cold)
		}
		if reason == .Halted || reason == .Faulted {
			break
		}
	}
	testing.expect_value(t, hits, 80)
	testing.expect_value(t, inspect(&batch).phase, cpu.Phase.Halted)
}

@(test)
sampled_profile_names_the_hot_function :: proc(t: ^testing.T) {
	image, hot, cold := call_loop()
	defer delete(image)
	system: Machine
	defer destroy(&system)
	if !start_call_loop(t, &system, image) {
		return
	}
	testing.expect(t, profile_start(&system, {period = 97}))
	testing.expect(t, !profile_start(&system), "a running profile is left intact")
	start := inspect(&system).clocks
	run_clocks(&system, 50)
	step_native(&system)
	result, reason := run_until(&system, 5_000_000)
	testing.expect_value(t, reason, Stop_Reason.Halted)
	testing.expect(t, profile_stop(&system))
	mode, present := profile_mode(&system)
	testing.expect(t, present && mode == .Sampled)

	report, ok := profile_samples(&system, context.temp_allocator)
	if !testing.expect(t, ok) {
		return
	}
	// Every edge counts toward a sample, whichever loop ran it.
	testing.expect_value(t, report.samples, (result.state.clocks - start) / 97)
	testing.expect_value(t, report.unplaced, 0)
	in_hot, in_cold, total: u64
	for row in report.rows {
		total += row.samples
		switch {
		case row.address >= hot:
			in_hot += row.samples
		case row.address >= cold:
			in_cold += row.samples
		}
	}
	testing.expect_value(t, total, report.samples)
	testing.expect(t, in_hot * 10 > total * 8, "the spin loop takes most samples")
	testing.expect(t, report.rows[0].address >= hot)
	testing.expect(t, in_cold < in_hot)
}

@(test)
sampled_profile_leaves_the_run_unchanged :: proc(t: ^testing.T) {
	image, _, _ := call_loop()
	defer delete(image)
	plain, sampled: Machine
	defer destroy(&plain)
	defer destroy(&sampled)
	if !start_call_loop(t, &plain, image) || !start_call_loop(t, &sampled, image) {
		return
	}
	testing.expect(t, profile_start(&sampled, {period = 1}))
	a := make([]byte, snapshot_size(&plain))
	defer delete(a)
	b := make([]byte, len(a))
	defer delete(b)
	for budget in ([?]u32{1, 100, 3000, 400_000}) {
		testing.expect_value(t, run(&sampled, budget, false), run(&plain, budget, false))
		testing.expect(t, save_snapshot(&plain, a) && save_snapshot(&sampled, b))
		testing.expect(t, string(a) == string(b))
	}
	// A period of one fills the C loop's buffer many times over without dropping a sample.
	report, _ := profile_samples(&sampled, context.temp_allocator)
	testing.expect_value(t, report.samples, inspect(&sampled).clocks - report.start_clock)
}

@(test)
step_native_ignores_breakpoints_and_sampling :: proc(t: ^testing.T) {
	image, hot, _ := call_loop()
	defer delete(image)
	stepped, reference: Machine
	defer destroy(&stepped)
	defer destroy(&reference)
	if !start_call_loop(t, &stepped, image) || !start_call_loop(t, &reference, image) {
		return
	}
	testing.expect(t, set_breakpoint(&stepped, hot))
	testing.expect(t, profile_start(&stepped))
	for _ in 0..<300 {
		expected, _ := single_edge_run(&reference, MAX_STEP_CLOCKS, false)
		testing.expect_value(t, step_native(&stepped), expected)
		micro := step_microinstruction(&stepped)
		testing.expect_value(t, micro, run(&reference, MAX_CLOCKS_PER_MICROINSTRUCTION, true))
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
