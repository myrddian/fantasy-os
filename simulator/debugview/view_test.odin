/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugview

import "core:testing"
import "cons32:simulator/bindings"
import "cons32:simulator/machine"

// Execution control (view.odin) on the fixtures in tests/debugview. Addresses come from their
// listings. A stop lands on a NATIVE dispatch edge: the instruction at the PC is dispatched and
// has not yet run.

@(test)
step_and_step_over_a_call :: proc(t: ^testing.T) {
	system: machine.Machine
	if !open_image(t, &system, fixture("calls")) {
		return
	}
	defer machine.destroy(&system)
	v := make_view(&system)
	defer destroy(&v)

	testing.expect_value(t, step(&v, 1), Stop.None)
	testing.expect_value(t, pc(&v), 0x00)
	testing.expect_value(t, step(&v, 1), Stop.None)
	testing.expect_value(t, pc(&v), 0x02) // CALL count
	before := cpu(&v).state.native.rsp
	testing.expect_value(t, over(&v), Stop.None)
	testing.expect_value(t, pc(&v), 0x04) // the outer return, after the whole recursion
	testing.expect_value(t, cpu(&v).state.native.rsp, before)
	testing.expect(t, v.paused)

	// A plain instruction steps once. Stepping into a call lands on the callee.
	fresh: machine.Machine
	if !open_image(t, &fresh, fixture("calls")) {
		return
	}
	defer machine.destroy(&fresh)
	w := make_view(&fresh)
	defer destroy(&w)
	testing.expect_value(t, over(&w), Stop.None) // reaches the first dispatch edge
	testing.expect_value(t, pc(&w), 0x00)
	testing.expect_value(t, over(&w), Stop.None)
	testing.expect_value(t, pc(&w), 0x02)
	testing.expect_value(t, step(&w, 1), Stop.None)
	testing.expect_value(t, pc(&w), 0x06)
}

@(test)
step_over_recursion_stops_at_its_own_return :: proc(t: ^testing.T) {
	system: machine.Machine
	if !open_image(t, &system, fixture("calls")) {
		return
	}
	defer machine.destroy(&system)
	v := make_view(&system)
	defer destroy(&v)

	// The first inner CALL is at depth 1. Its return address 0x10 is dispatched three times at
	// deeper levels before this call returns, each with a lower RSP.
	testing.expect_value(t, to(&v, 0x0E), Stop.None)
	before := cpu(&v).state.native.rsp
	testing.expect_value(t, over(&v), Stop.None)
	testing.expect_value(t, pc(&v), 0x10)
	testing.expect_value(t, cpu(&v).state.native.rsp, before)
	testing.expect_value(t, step(&v, 1), Stop.None) // this frame's RET returns to the outer call
	testing.expect_value(t, pc(&v), 0x04)
}

@(test)
step_over_stops_at_a_breakpoint_in_the_callee :: proc(t: ^testing.T) {
	system: machine.Machine
	if !open_image(t, &system, fixture("calls")) {
		return
	}
	defer machine.destroy(&system)
	v := make_view(&system)
	defer destroy(&v)

	testing.expect(t, set_breakpoint(&v, 0x0C))
	testing.expect_value(t, step(&v, 2), Stop.None)
	testing.expect_value(t, over(&v), Stop.Breakpoint)
	testing.expect_value(t, pc(&v), 0x0C)
	testing.expect(t, has_breakpoint(&v, 0x0C))
	testing.expect(t, clear_breakpoint(&v, 0x0C))
	testing.expect(t, !has_breakpoint(&v, 0x0C))
}

@(test)
step_over_a_trapping_callee :: proc(t: ^testing.T) {
	system: machine.Machine
	if !open_image(t, &system, fixture("trap")) {
		return
	}
	defer machine.destroy(&system)
	v := make_view(&system)
	defer destroy(&v)

	// No handler is installed, so the trap halts the CPU at the trap edge.
	testing.expect_value(t, step(&v, 1), Stop.None)
	testing.expect_value(t, over(&v), Stop.Faulted)
	state := cpu(&v).state
	testing.expect_value(t, state.phase, bindings.Phase.Faulted)
	testing.expect_value(t, state.fault, bindings.Fault.Micro_Trap)
	testing.expect_value(t, state.native.ir_address, 0x04)
	testing.expect_value(t, step(&v, 1), Stop.Faulted)
}

@(test)
step_over_a_trap_delivered_to_a_handler :: proc(t: ^testing.T) {
	system: machine.Machine
	if !open_image(t, &system, fixture("handler")) {
		return
	}
	defer machine.destroy(&system)
	v := make_view(&system)
	defer destroy(&v)

	// DIV by zero is delivered: step-over stops on the handler's first dispatch, where the CPU
	// is, with the frame busy, instead of running the handler on.
	testing.expect_value(t, to(&v, 0x0E), Stop.None)
	testing.expect(t, !cpu(&v).in_trap)
	testing.expect_value(t, over(&v), Stop.Trapped)
	state := cpu(&v)
	testing.expect_value(t, state.state.native.ir_address, 0x1A)
	testing.expect_value(t, state.state.fault, bindings.Fault.None)
	testing.expect(t, state.in_trap)
	testing.expect_value(t, state.frame.reason, 9)
	testing.expect_value(t, state.frame.pc, 0x16)
	testing.expect_value(t, system.breakpoints.count, 0)
	testing.expect_value(t, step(&v, 2), Stop.Halted)

	// With the breakpoint table full, stepping sees the trap frame become busy.
	stepped: machine.Machine
	if !open_image(t, &stepped, fixture("handler")) {
		return
	}
	defer machine.destroy(&stepped)
	w := make_view(&stepped)
	defer destroy(&w)
	for index in u32(0)..<machine.MAX_BREAKPOINTS {
		testing.expect(t, set_breakpoint(&w, 0x00100000 + 4 * index))
	}
	testing.expect_value(t, to(&w, 0x0E), Stop.None)
	testing.expect_value(t, over(&w), Stop.Trapped)
	testing.expect_value(t, pc(&w), 0x1A)
	testing.expect(t, cpu(&w).in_trap)
}

@(test)
run_to_an_address :: proc(t: ^testing.T) {
	system: machine.Machine
	if !open_image(t, &system, fixture("calls")) {
		return
	}
	defer machine.destroy(&system)
	v := make_view(&system)
	defer destroy(&v)

	// A misaligned target, or one outside RAM, can never be dispatched, so nothing runs.
	for address in ([?]u32{0x07, 0x01000000, 0xF0000000}) {
		testing.expect_value(t, run_to(&v, address), Stop.Invalid)
		testing.expect(t, v.paused && !pending(&v))
		testing.expect_value(t, cpu(&v).state.clocks, 0)
	}

	// A breakpoint on the way stops the run, and the target leaves no breakpoint behind.
	testing.expect(t, set_breakpoint(&v, 0x06))
	testing.expect_value(t, to(&v, 0x10), Stop.Breakpoint)
	testing.expect_value(t, pc(&v), 0x06)
	testing.expect_value(t, to(&v, 0x10), Stop.Breakpoint) // the next level's DUP
	testing.expect(t, clear_breakpoint(&v, 0x06))
	testing.expect_value(t, to(&v, 0x10), Stop.None)
	testing.expect_value(t, pc(&v), 0x10)
	testing.expect_value(t, system.breakpoints.count, 0)

	// With the breakpoint table full the target is still reached, by stepping.
	for index in u32(0)..<machine.MAX_BREAKPOINTS {
		testing.expect(t, set_breakpoint(&v, 0x00100000 + 4 * index))
	}
	testing.expect_value(t, to(&v, 0x04), Stop.None)
	testing.expect_value(t, pc(&v), 0x04)
	testing.expect_value(t, system.breakpoints.count, machine.MAX_BREAKPOINTS)
	testing.expect_value(t, to(&v, 0x10), Stop.Halted)
}

@(test)
pause_mid_instruction_lands_on_an_edge :: proc(t: ^testing.T) {
	reference: machine.Machine
	if !open_image(t, &reference, fixture("calls")) {
		return
	}
	defer machine.destroy(&reference)
	edges: [6]u64
	for &edge in edges {
		edge = machine.step_native(&reference).state.clocks
	}
	testing.expect(t, edges[4] > edges[3] + 1)

	system: machine.Machine
	if !open_image(t, &system, fixture("calls")) {
		return
	}
	defer machine.destroy(&system)
	v := make_view(&system)
	defer destroy(&v)
	testing.expect_value(t, advance(&v, u32(edges[3] + 1)), Stop.Budget)
	testing.expect(t, !v.paused)
	pause(&v)
	testing.expect(t, v.paused)
	state := cpu(&v).state
	testing.expect_value(t, state.clocks, edges[4])
	testing.expect_value(t, state.native.dispatches, 5)

	// Pausing on an edge stays there, and a paused view does not advance.
	pause(&v)
	testing.expect_value(t, cpu(&v).state.clocks, edges[4])
	testing.expect_value(t, advance(&v, 1000), Stop.Paused)
	testing.expect_value(t, cpu(&v).state.clocks, edges[4])
	resume(&v)
	testing.expect(t, !v.paused)
	testing.expect_value(t, advance(&v, 100_000), Stop.Halted)
	testing.expect(t, v.paused)
}

@(test)
advance_stops_at_breakpoints :: proc(t: ^testing.T) {
	system: machine.Machine
	if !open_image(t, &system, fixture("calls")) {
		return
	}
	defer machine.destroy(&system)
	v := make_view(&system)
	defer destroy(&v)

	testing.expect(t, set_breakpoint(&v, 0x0C))
	for _ in 0..<3 {
		testing.expect_value(t, advance(&v, 100_000), Stop.Breakpoint)
		testing.expect_value(t, pc(&v), 0x0C)
		testing.expect(t, v.paused)
		resume(&v)
	}
	testing.expect_value(t, advance(&v, 100_000), Stop.Halted)
	testing.expect_value(t, advance(&v, 0), Stop.Paused)
	resume(&v)
	testing.expect_value(t, advance(&v, 0), Stop.Budget)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
