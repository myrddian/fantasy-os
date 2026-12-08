/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugview

import "base:runtime"
import "cons32:native"
import "cons32:simulator/machine"

// The one interface the debugger's panels and the desktop use to read and drive the machine
// (docs/adr/0014-host-debugger.md). It wraps the machine package's debugging procedures, the ones
// MCP uses, and keeps no second copy of their rules: memory is RAM only, and every stop is on a
// NATIVE dispatch edge, where the instruction at the PC (IR_ADDRESS) is dispatched and has not
// yet run. It has no SDL, UI or drawing, so an attach mode can later put a transport behind it.
//
// Nothing here blocks the caller's frame loop for long. step_over and run_to only set a pending
// target (target.odin), and advance runs toward it within each frame's clock budget.

// Why an operation stopped, or that it goes on.
Stop :: enum {
	None, // the operation completed: one step, or a pending target reached
	Breakpoint,
	Halted,
	Faulted,
	Trapped, // a trap in a stepped-over call was delivered; the PC is the handler's first instruction
	Paused, // advance on a paused view runs nothing
	Budget, // the clock budget ended first
	Invalid, // run_to an address that can never be dispatched; nothing ran
	Running, // step_over or run_to set a pending target, which advance services
}

Debug_View :: struct {
	machine:    ^machine.Machine,
	paused:     bool,
	// The image version that disassembly decodes, from the loaded image (Machine.version).
	version:    int,
	// The clock of the last stop on a dispatch edge, while on_edge holds.
	edge_clock: u64,
	on_edge:    bool,
	target:     Target,
	cache:      Kernel_Cache,
	allocator:  runtime.Allocator,
}

// A view of system, running. The kernel cache is allocated with allocator; destroy frees it and
// drops a pending target with its temporary breakpoints.
make_view :: proc(system: ^machine.Machine, allocator := context.allocator) -> Debug_View {
	return {machine = system, version = system.version, allocator = allocator}
}

destroy :: proc(v: ^Debug_View) {
	cancel_target(v)
	invalidate(v)
	v^ = {}
}

// Pauses at a NATIVE dispatch edge and cancels a pending target. Mid-instruction it runs to the
// next edge, as step_native does, so a later continue computes exactly what an uninterrupted run
// would.
pause :: proc(v: ^Debug_View) {
	cancel_target(v)
	if !at_edge(v) {
		step_one(v)
	}
	v.paused = true
}

resume :: proc(v: ^Debug_View) {
	v.paused = false
}

// Steps n native instructions, each to its dispatch edge, and cancels a pending target. It stops
// early at a breakpoint, a halt or a fault. Mid-instruction the first step completes the current
// instruction.
step :: proc(v: ^Debug_View, n: int) -> Stop {
	cancel_target(v)
	v.paused = true
	for index in 0..<n {
		if stop := step_one(v); stop != .None {
			return stop
		}
		if index < n - 1 && has_breakpoint(v, current_pc(v)) {
			return .Breakpoint
		}
	}
	return .None
}

// Steps over a dispatched CALL or CALLI. It sets a pending target, returns Running and leaves the
// run to advance, which stops when the instruction after the call is dispatched on the same
// return stack with RSP at least its value before the call, so a recursive call of the same
// function does not stop it. advance stops earlier at a breakpoint, a halt, a fault, or a trap
// delivered to the handler (Trapped). Any other instruction, and a machine not on an edge,
// steps once, at once.
step_over :: proc(v: ^Debug_View) -> Stop {
	cancel_target(v)
	state := machine.inspect(v.machine).native
	size: u32
	#partial switch native.Opcode(state.ir) {
	case .CALL:
		size = state.length
	case .CALLI:
		size = native.SLOT_BYTES
	}
	if size == 0 || !at_edge(v) || !state.mode {
		return step(v, 1)
	}
	return start_target(v, {
		kind = .Over,
		address = state.ir_address + size,
		rsp = state.rsp,
		rs_base = state.rs_base,
		handler = trap_handler(v),
	})
}

// Sets a pending target at address and returns Running; advance stops with None when address is
// dispatched, or earlier at a breakpoint, a halt or a fault. An address that is misaligned or
// outside RAM can never be dispatched, and a halted machine cannot run, so then nothing runs and
// the view stays paused.
run_to :: proc(v: ^Debug_View, address: u32) -> Stop {
	cancel_target(v)
	state := machine.inspect(v.machine)
	switch {
	case address % native.SLOT_BYTES != 0 || u64(address) >= u64(len(v.machine.ram)):
		v.paused = true
		return .Invalid
	case state.fault != .None:
		v.paused = true
		return .Faulted
	case state.phase == .Halted:
		v.paused = true
		return .Halted
	}
	return start_target(v, {kind = .To, address = address})
}

// The desktop's per-frame run of at most clocks clocks. It stops at a breakpoint, a halt or a
// fault, and at a pending target, after which the view is paused. A paused view runs nothing.
advance :: proc(v: ^Debug_View, clocks: u32) -> Stop {
	if v.paused {
		return .Paused
	}
	invalidate(v)
	if pending(v) {
		return service_target(v, clocks)
	}
	remaining := clocks
	for remaining > 0 {
		chunk := min(remaining, machine.MAX_RUN_CLOCKS)
		result, reason := machine.run_until(v.machine, chunk)
		remaining -= u32(result.clocks)
		if reason != .Budget {
			v.paused = true
			if reason == .Breakpoint {
				mark_edge(v)
			}
			return stop_of(reason)
		}
	}
	return .Budget
}

// The rest of this file is the stepping the operations share.

// One step_native: to the next dispatch edge, or to a halt or fault.
@(private)
step_one :: proc(v: ^Debug_View) -> Stop {
	invalidate(v)
	before := machine.inspect(v.machine).native.dispatches
	result := machine.step_native(v.machine)
	switch {
	case result.state.fault != .None:
		return .Faulted
	case result.state.phase == .Halted:
		return .Halted
	case result.state.native.dispatches == before:
		return .Budget
	}
	mark_edge(v)
	return .None
}

// Whether the machine is still at the dispatch edge of the last stop. Nothing else runs it in
// between, so the clock tells.
@(private)
at_edge :: proc(v: ^Debug_View) -> bool {
	return v.on_edge && machine.inspect(v.machine).clocks == v.edge_clock
}

@(private)
mark_edge :: proc(v: ^Debug_View) {
	v.edge_clock = machine.inspect(v.machine).clocks
	v.on_edge = true
}

@(private)
current_pc :: proc(v: ^Debug_View) -> u32 {
	return machine.inspect(v.machine).native.ir_address
}

@(private)
stop_of :: proc(reason: machine.Stop_Reason) -> Stop {
	switch reason {
	case .Breakpoint:
		return .Breakpoint
	case .Halted:
		return .Halted
	case .Faulted:
		return .Faulted
	case .Budget:
	}
	return .Budget
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
