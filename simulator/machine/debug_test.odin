/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

// Machine debugging with independent byte positions of the hand-packed fixtures.

@(private)
load_packed :: proc(t: ^testing.T, system: ^Machine, b: ^Builder, loc := #caller_location) {

	image := finish(b)
	defer delete(image)
	testing.expect(t, load_native(system, image), loc = loc)
}

@(test)
step_native_advances_one_instruction :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	lit(&b, 7)
	lit(&b, 2)
	op(&b, .ADD)
	lit(&b, 3)
	lit(&b, 1)
	op(&b, .DIV)
	op(&b, .HALT)
	load_packed(t, &system, &b)

	expected := [?]u32{0, 6, 12, 14, 20, 26, 28}
	previous := inspect(&system).native.dispatches
	for address in expected {
		result := step_native(&system)
		testing.expect_value(t, result.state.native.dispatches, previous + 1)
		testing.expect_value(t, result.state.native.ir_address, address)
		testing.expect(t, result.clocks >= 1)
		previous = result.state.native.dispatches
	}
	// ADD left 9 and DIV left 3 / 1, both executed before the HALT dispatch.
	testing.expect_value(t, inspect(&system).native.tos, 3)
	testing.expect_value(t, inspect(&system).native.nos, 9)
}

@(test)
step_native_stops_at_fault :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	lit(&b, 1)
	lit(&b, 0)
	op(&b, .DIV)
	op(&b, .HALT)
	load_packed(t, &system, &b)
	for _ in 0..<3 {
		step_native(&system)
	}
	// DIV by zero traps with reason 9, a fault in this image, and HALT is never dispatched.
	result := step_native(&system)
	testing.expect_value(t, result.state.phase, cpu.Phase.Faulted)
	testing.expect_value(t, (result.state.instruction >> 45) & 255, 9)
	testing.expect_value(t, result.state.native.dispatches, 3)
}

@(test)
step_native_stops_at_halt :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	op(&b, .HALT)
	load_packed(t, &system, &b)
	result := step_native(&system)
	testing.expect_value(t, result.state.native.dispatches, 1)
	result = step_native(&system)
	testing.expect_value(t, result.state.phase, cpu.Phase.Halted)
	again := step_native(&system)
	testing.expect_value(t, again.clocks, 0)
	testing.expect_value(t, again.state.native.dispatches, 1)
}

@(test)
breakpoint_table :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	testing.expect(t, !set_breakpoint(&system, 1))
	testing.expect(t, !clear_breakpoint(&system, 4))
	for index in 0..<u32(MAX_BREAKPOINTS) {
		testing.expect(t, set_breakpoint(&system, 2 * index))
	}
	testing.expect(t, !set_breakpoint(&system, 0x1000))
	testing.expect(t, set_breakpoint(&system, 8)) // already set: accepted, not duplicated
	testing.expect_value(t, system.breakpoints.count, MAX_BREAKPOINTS)
	testing.expect(t, clear_breakpoint(&system, 8))
	testing.expect(t, !clear_breakpoint(&system, 8))
	testing.expect(t, set_breakpoint(&system, 0x1000))
}

@(test)
breakpoint_on_operand_never_hits :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	lit(&b, 0x20) // opcode at 0, operand at 2
	op(&b, .DROP)
	lit(&b, 0x28)
	op(&b, .DROP, .HALT)
	load_packed(t, &system, &b)
	// The operand of the first LIT is 0x20, and the operand of the second LIT holds an
	// address that matches a real opcode, so neither operand address may stop the run.
	testing.expect(t, set_breakpoint(&system, 2))
	testing.expect(t, set_breakpoint(&system, 10))
	result, reason := run_until(&system, 10_000)
	testing.expect_value(t, reason, Stop_Reason.Halted)
	testing.expect_value(t, result.state.phase, cpu.Phase.Halted)
}

@(test)
run_until_stops_at_opcode_breakpoint :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	lit(&b, 5)
	lit(&b, 6)
	op(&b, .ADD)
	op(&b, .DROP, .HALT)
	load_packed(t, &system, &b)
	testing.expect(t, set_breakpoint(&system, 12))
	result, reason := run_until(&system, 10_000)
	testing.expect_value(t, reason, Stop_Reason.Breakpoint)
	testing.expect_value(t, result.state.native.ir_address, 12)
	// ADD is dispatched and not yet executed.
	testing.expect_value(t, result.state.native.tos, 6)
	testing.expect_value(t, result.state.native.nos, 5)

	// From the breakpoint the run continues to the end rather than stopping again.
	result, reason = run_until(&system, 10_000)
	testing.expect_value(t, reason, Stop_Reason.Halted)
}

@(test)
run_until_loop_iteration :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	lit(&b, 3)
	mark(&b, "loop")
	lit(&b, 1)
	op(&b, .SUB)
	op(&b, .DUP)
	branch(&b, .JZ, "done")
	branch(&b, .JMP, "loop")
	mark(&b, "done")
	op(&b, .HALT)
	load_packed(t, &system, &b)
	testing.expect(t, set_breakpoint(&system, 12)) // SUB

	// At the n-th hit the counter is still 4 - n: SUB is dispatched with (counter, 1) on the stack.
	for counter in ([?]u32{3, 2, 1}) {
		result, reason := run_until(&system, 10_000)
		testing.expect_value(t, reason, Stop_Reason.Breakpoint)
		testing.expect_value(t, result.state.native.nos, counter)
	}
	result, reason := run_until(&system, 10_000)
	testing.expect_value(t, reason, Stop_Reason.Halted)
	testing.expect_value(t, result.state.native.tos, 0)
}

@(test)
run_until_budget_and_fault :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	branch(&b, .JMP, "spin")
	mark(&b, "spin")
	branch(&b, .JMP, "spin")
	load_packed(t, &system, &b)
	result, reason := run_until(&system, 100)
	testing.expect_value(t, reason, Stop_Reason.Budget)
	testing.expect_value(t, result.clocks, 100)

	// A budget outside 1 to 50,000,000 runs nothing.
	for clocks in ([?]u32{0, MAX_RUN_CLOCKS + 1}) {
		before := inspect(&system).clocks
		result, reason = run_until(&system, clocks)
		testing.expect_value(t, result.clocks, 0)
		testing.expect_value(t, inspect(&system).clocks, before)
	}

	trap: Builder
	op(&trap, .DROP)
	load_packed(t, &system, &trap)
	result, reason = run_until(&system, 1000)
	testing.expect_value(t, reason, Stop_Reason.Faulted)
	testing.expect_value(t, result.state.fault, cpu.Fault.Micro_Trap)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
