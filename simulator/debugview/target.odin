/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugview

import "cons32:native"
import "cons32:simulator/machine"

// Pending targets of step_over and run_to, and the user's breakpoints around them. A target
// sets temporary breakpoints in the machine's table, at the address to reach and, for a step
// over, at the trap handler, so advance runs toward it at full speed through run_until within
// each frame's budget. The user never sees a temporary breakpoint: has_breakpoint leaves them
// out, and one the user already had is neither added nor removed. With the table full the
// target is reached by stepping instead, still within each frame's budget.

Target_Kind :: enum {
	None,
	Over, // step_over: the return address on the same return stack
	To, // run_to: the address
}

Target :: struct {
	kind:            Target_Kind,
	address:         u32,
	// For Over: RSP and RS_BASE when the call was dispatched, and A19, the trap handler, or 0.
	rsp, rs_base:    u32,
	handler:         u32,
	// No room for the temporary breakpoints: advance steps instead.
	stepping:        bool,
	temporaries:     [2]u32,
	temporary_count: int,
}

// Whether a step_over or run_to is still running toward its target.
pending :: proc(v: ^Debug_View) -> bool {
	return v.target.kind != .None
}

set_breakpoint :: proc(v: ^Debug_View, address: u32) -> bool {
	if forget_temporary(v, address) {
		return true // the user's now, and kept after the target
	}
	return machine.set_breakpoint(v.machine, address)
}

clear_breakpoint :: proc(v: ^Debug_View, address: u32) -> bool {
	if is_temporary(v, address) {
		return false
	}
	t := &v.target
	if pending(v) && !t.stepping && (address == t.address || address == t.handler) &&
	   machine.has_breakpoint(&v.machine.breakpoints, address) {
		// The target still needs it: it becomes temporary and goes when the target does.
		t.temporaries[t.temporary_count] = address
		t.temporary_count += 1
		return true
	}
	return machine.clear_breakpoint(v.machine, address)
}

// Whether the user has a breakpoint at address. Temporary breakpoints are not the user's.
has_breakpoint :: proc(v: ^Debug_View, address: u32) -> bool {
	return machine.has_breakpoint(&v.machine.breakpoints, address) && !is_temporary(v, address)
}

@(private)
start_target :: proc(v: ^Debug_View, target: Target) -> Stop {
	v.target = target
	if !add_temporary(v, target.address) || target.handler != 0 && !add_temporary(v, target.handler) {
		remove_temporaries(v)
		v.target.stepping = true
	}
	v.paused = false
	return .Running
}

// Drops a pending target and its temporary breakpoints.
@(private)
cancel_target :: proc(v: ^Debug_View) {
	remove_temporaries(v)
	v.target = {}
}

// Runs toward the pending target for at most clocks clocks. It returns Budget while the target
// is still pending, and otherwise the stop, with the target dropped and the view paused.
@(private)
service_target :: proc(v: ^Debug_View, clocks: u32) -> Stop {
	stop := Stop.Budget
	if v.target.stepping {
		stop = step_target(v, clocks)
	} else {
		stop = run_target(v, clocks)
	}
	if stop != .Budget {
		cancel_target(v)
		v.paused = true
	}
	return stop
}

@(private = "file")
run_target :: proc(v: ^Debug_View, clocks: u32) -> Stop {
	remaining := clocks
	for remaining > 0 {
		result, reason := machine.run_until(v.machine, min(remaining, machine.MAX_RUN_CLOCKS))
		remaining -= u32(result.clocks)
		switch reason {
		case .Budget:
		case .Breakpoint:
			mark_edge(v)
			if stop := target_hit(v, result.state); stop != .Running {
				return stop
			}
		case .Halted, .Faulted:
			return stop_of(reason)
		}
	}
	return .Budget
}

// One step at a time, with a full breakpoint table. The last step may end past the budget, at
// the next dispatch edge.
@(private = "file")
step_target :: proc(v: ^Debug_View, clocks: u32) -> Stop {
	start := machine.inspect(v.machine).clocks
	for {
		if stop := step_one(v); stop != .None {
			return stop
		}
		state := machine.inspect(v.machine)
		if stop := target_hit(v, state); stop != .Running {
			return stop
		}
		if state.clocks - start >= u64(clocks) {
			return .Budget
		}
	}
}

// What a dispatch at a breakpoint, or any dispatch while stepping, means for the target. A
// return address dispatched deeper in a recursion, or on another task's stack, runs on. A
// dispatch of the handler's first instruction (A19, trap_handler) counts as a delivered trap.
// The trap frame's STATUS, which delivery sets to 1, is not read, so a jump to the handler would
// count as well.
@(private = "file")
target_hit :: proc(v: ^Debug_View, state: machine.State) -> Stop {
	t := v.target
	pc := state.native.ir_address
	switch {
	case pc == t.address && t.kind == .To:
		return .None
	case pc == t.address && state.native.rsp >= t.rsp && state.native.rs_base == t.rs_base:
		return .None
	case t.handler != 0 && pc == t.handler:
		return .Trapped
	case has_breakpoint(v, pc):
		return .Breakpoint
	}
	return .Running
}

// A19 names the native trap handler. Zero and odd byte addresses cannot be admitted.
@(private)
trap_handler :: proc(v: ^Debug_View) -> u32 {
	if v.version < 3 {
		return 0
	}
	buffer: [1]u32
	words, ok := machine.read_scratch(v.machine, .A, 19, 1, buffer[:])
	if !ok || words[0] % native.SLOT_BYTES != 0 {
		return 0
	}
	return words[0]
}

// Sets a temporary breakpoint at address unless the user has one there.
@(private = "file")
add_temporary :: proc(v: ^Debug_View, address: u32) -> bool {
	if machine.has_breakpoint(&v.machine.breakpoints, address) {
		return true
	}
	if !machine.set_breakpoint(v.machine, address) {
		return false
	}
	t := &v.target
	t.temporaries[t.temporary_count] = address
	t.temporary_count += 1
	return true
}

@(private = "file")
remove_temporaries :: proc(v: ^Debug_View) {
	t := &v.target
	for address in t.temporaries[:t.temporary_count] {
		machine.clear_breakpoint(v.machine, address)
	}
	t.temporary_count = 0
}

@(private = "file")
is_temporary :: proc(v: ^Debug_View, address: u32) -> bool {
	t := &v.target
	for temporary in t.temporaries[:t.temporary_count] {
		if temporary == address {
			return true
		}
	}
	return false
}

// Makes a temporary breakpoint at address the user's, so that it stays after the target.
@(private = "file")
forget_temporary :: proc(v: ^Debug_View, address: u32) -> bool {
	t := &v.target
	for index in 0..<t.temporary_count {
		if t.temporaries[index] == address {
			t.temporaries[index] = t.temporaries[t.temporary_count - 1]
			t.temporary_count -= 1
			return true
		}
	}
	return false
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
