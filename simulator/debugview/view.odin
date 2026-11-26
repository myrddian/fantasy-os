package debugview

import "base:runtime"
import "cons32:native"
import "cons32:simulator/machine"

// The one interface the debugger's panels and the desktop use to read and drive the machine
// (docs/adr/0014-host-debugger.md). It wraps the machine package's debugging procedures, the ones
// MCP uses, and keeps no second copy of their rules: memory is RAM only, and every stop is on a
// NATIVE dispatch edge, where the instruction at the PC (IR_ADDRESS) is dispatched and has not
// yet run. It has no SDL, UI or drawing, so an attach mode can later put a transport behind it.

// Why an operation stopped. Faulted is also the stop of step_over when a trap in the callee is
// delivered to the kernel's handler (the trap frame's STATUS becomes 1): the CPU has not halted,
// and the PC is the handler's first instruction.
Stop :: enum {
	None, // the operation completed
	Breakpoint,
	Halted,
	Faulted,
	Paused, // advance on a paused view runs nothing
	Budget, // the clock budget ended first
}

Debug_View :: struct {
	machine:    ^machine.Machine,
	paused:     bool,
	// The image version that disassembly decodes, 1 to 3.
	version:    int,
	// The clock of the last stop on a dispatch edge, while on_edge holds.
	edge_clock: u64,
	on_edge:    bool,
	cache:      Kernel_Cache,
	allocator:  runtime.Allocator,
}

// A view of system, running. The kernel cache is allocated with allocator; destroy frees it.
make_view :: proc(system: ^machine.Machine, version := 3, allocator := context.allocator) -> Debug_View {
	return {machine = system, version = version, allocator = allocator}
}

destroy :: proc(v: ^Debug_View) {
	invalidate(v)
	v^ = {}
}

// Pauses at a NATIVE dispatch edge. Mid-instruction it runs to the next edge, as step_native
// does, so a later continue computes exactly what an uninterrupted run would.
pause :: proc(v: ^Debug_View) {
	if !at_edge(v) {
		step_one(v)
	}
	v.paused = true
}

resume :: proc(v: ^Debug_View) {
	v.paused = false
}

// Steps n native instructions, each to its dispatch edge. It stops early at a breakpoint, a
// halt or a fault. Mid-instruction the first step completes the current instruction.
step :: proc(v: ^Debug_View, n: int) -> Stop {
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

// Steps over a dispatched CALL or CALLI: it runs until the instruction after the call is
// dispatched on the same return stack with RSP at least its value before the call, so a
// recursive call of the same function does not stop it. It stops early at a breakpoint, a halt,
// a fault, a trap delivered to a handler (Faulted) or after MAX_RUN_CLOCKS. Any other
// instruction, and a machine not on an edge, steps once.
step_over :: proc(v: ^Debug_View) -> Stop {
	state := machine.inspect(v.machine).native
	size: u32
	#partial switch native.Opcode(state.ir) {
	case .CALL:
		size = 8
	case .CALLI:
		size = 4
	}
	if size == 0 || !at_edge(v) || !state.mode {
		return step(v, 1)
	}
	v.paused = true
	return_address := state.ir_address + size
	delivered := in_delivery(v)
	start := machine.inspect(v.machine).clocks
	for {
		if stop := step_one(v); stop != .None {
			return stop
		}
		now := machine.inspect(v.machine)
		if now.native.ir_address == return_address && now.native.rsp >= state.rsp &&
		   now.native.rs_base == state.rs_base {
			return .None
		}
		was := delivered
		delivered = in_delivery(v)
		if delivered && !was {
			return .Faulted
		}
		if has_breakpoint(v, now.native.ir_address) {
			return .Breakpoint
		}
		if now.clocks - start >= machine.MAX_RUN_CLOCKS {
			return .Budget
		}
	}
}

// Runs until address is dispatched, a breakpoint hits, the CPU halts or faults, or after
// MAX_RUN_CLOCKS, and returns None at address. The target is a breakpoint for this run only, and
// with the table full the run steps instead. A misaligned address can never be dispatched, so
// nothing runs and the stop is Budget.
run_to :: proc(v: ^Debug_View, address: u32) -> Stop {
	v.paused = true
	if address % 4 != 0 {
		return .Budget
	}
	temporary := !has_breakpoint(v, address)
	if temporary && !set_breakpoint(v, address) {
		return step_to(v, address)
	}
	defer if temporary {
		clear_breakpoint(v, address)
	}
	invalidate(v)
	result, reason := machine.run_until(v.machine, machine.MAX_RUN_CLOCKS)
	switch reason {
	case .Breakpoint:
		mark_edge(v)
		return .None if result.state.native.ir_address == address else .Breakpoint
	case .Budget:
		step_one(v)
	case .Halted, .Faulted:
	}
	return stop_of(reason)
}

// The desktop's per-frame run: at most clocks clocks, stopping at a breakpoint, a halt or a
// fault, after which the view is paused. A paused view runs nothing.
advance :: proc(v: ^Debug_View, clocks: u32) -> Stop {
	if v.paused {
		return .Paused
	}
	invalidate(v)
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

set_breakpoint :: proc(v: ^Debug_View, address: u32) -> bool {
	return machine.set_breakpoint(v.machine, address)
}

clear_breakpoint :: proc(v: ^Debug_View, address: u32) -> bool {
	return machine.clear_breakpoint(v.machine, address)
}

has_breakpoint :: proc(v: ^Debug_View, address: u32) -> bool {
	return machine.has_breakpoint(&v.machine.breakpoints, address)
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

// Steps until address is dispatched, for run_to with a full breakpoint table.
@(private)
step_to :: proc(v: ^Debug_View, address: u32) -> Stop {
	start := machine.inspect(v.machine).clocks
	for {
		if stop := step_one(v); stop != .None {
			return stop
		}
		state := machine.inspect(v.machine)
		switch {
		case state.native.ir_address == address:
			return .None
		case has_breakpoint(v, state.native.ir_address):
			return .Breakpoint
		case state.clocks - start >= machine.MAX_RUN_CLOCKS:
			return .Budget
		}
	}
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

// A trap is being delivered: its frame is installed and STATUS is 1 (read_trap_frame).
@(private)
in_delivery :: proc(v: ^Debug_View) -> bool {
	_, delivered := machine.read_trap_frame(v.machine)
	return delivered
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
