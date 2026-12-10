/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import cpu "cons32:simulator/bindings"
import "cons32:native"

// Machine-level debugging for the MCP tools and other hosts (spec/abi/c-odin-v7.md, ADR 0011
// "Debugging through MCP"). Memory access is RAM only, 0 to RAM_SIZE - 1: a read of the device
// range pops FIFOs and clears flags, so it is never offered. RAM is read as stored. The home
// word of an on-chip data-stack entry is stale until a SPILL or a coherence write-back, so read
// the data stack with read_data_stack.

MAX_ACCESS_COUNT :: 256
MAX_BREAKPOINTS :: 16
MAX_STEP_CLOCKS :: 1_000_000
MAX_RUN_CLOCKS :: 50_000_000

Debug_Error :: enum {
	None,
	Bad_Width,
	Bad_Count,
	Misaligned,
	Out_Of_Range,
	Sequencer_Overlap,
}

Stop_Reason :: enum {
	Budget,
	Breakpoint,
	Halted,
	Faulted,
}

Breakpoints :: struct {
	addresses: [MAX_BREAKPOINTS]u32,
	count:     int,
}

// Validates a RAM access of count values of the given width, in the order of the error codes.
@(private)
check_access :: proc(machine: ^Machine, address: u32, count, width: int) -> Debug_Error {
	if width != 1 && width != 4 {
		return .Bad_Width
	}
	if count < 1 || count > MAX_ACCESS_COUNT {
		return .Bad_Count
	}
	if width == 4 && address % 4 != 0 {
		return .Misaligned
	}
	if u64(address) + u64(count * width) > u64(machine.ram_bytes) {
		return .Out_Of_Range
	}
	return .None
}

// Reads count values of width 1 or 4 bytes from RAM. A word is little-endian. The result is
// allocated with context.allocator and owned by the caller. A rejected access allocates nothing.
read_memory :: proc(machine: ^Machine, address: u32, count, width: int) -> ([]u32, Debug_Error) {
	if error := check_access(machine, address, count, width); error != .None {
		return nil, error
	}
	values := make([]u32, count)
	for index in 0..<count {
		offset := int(address) + index * width
		values[index] = native.word_at(machine.ram, offset) if width == 4 else u32(machine.ram[offset])
	}
	return values, .None
}

// Writes values to RAM, one byte (the low 8 bits) or one word each. It validates the whole range
// first and changes nothing when it rejects the access.
write_memory :: proc(machine: ^Machine, address: u32, values: []u32, width: int) -> Debug_Error {
	if error := check_access(machine, address, len(values), width); error != .None {
		return error
	}
	bytes := u32(len(values) * width)
	if cpu.cons32_machine_seq_overlap(machine.cpu_state, address, bytes) != 0 {
		return .Sequencer_Overlap
	}
	for value, index in values {
		offset := int(address) + index * width
		for lane in 0..<width {
			machine.ram[offset + lane] = byte(value >> (8 * u32(lane)))
		}
	}
	cpu.cons32_cpu_snoop_ram_write(machine.cpu_state, address, bytes)
	return .None
}

// Adds a breakpoint at an even byte address. Setting one twice keeps one entry. It fails for a
// misaligned address and when 16 are set.
set_breakpoint :: proc(machine: ^Machine, address: u32) -> bool {
	points := &machine.breakpoints
	if address % 2 != 0 {
		return false
	}
	if has_breakpoint(points, address) {
		return true
	}
	if points.count == MAX_BREAKPOINTS {
		return false
	}
	points.addresses[points.count] = address
	points.count += 1
	return true
}

clear_breakpoint :: proc(machine: ^Machine, address: u32) -> bool {
	points := &machine.breakpoints
	for index in 0..<points.count {
		if points.addresses[index] == address {
			points.addresses[index] = points.addresses[points.count - 1]
			points.count -= 1
			return true
		}
	}
	return false
}

// Whether a breakpoint is set at address.
has_breakpoint :: proc(points: ^Breakpoints, address: u32) -> bool {
	for index in 0..<points.count {
		if points.addresses[index] == address {
			return true
		}
	}
	return false
}

// Completes the current microinstruction through retirement, halt or fault. A microword whose
// access meets a Blitter operand lock waits until the edge after the blit retires (peripherals
// v10), so the bound is the usual per-microinstruction cap plus the active blit's remaining
// edges: the step always ends, and a Blitter wait never cuts it short. On a Graphics V2 machine
// no access waits on a lock, so the cap alone bounds the step (Stage 6 ruling N9).
step_microinstruction :: proc(machine: ^Machine) -> Run_Result {
	remaining: u32
	if machine.config.graphics != cpu.GRAPHICS_V2 {
		remaining, _ = video_peek(machine, 0x0cc)
	}
	return run(machine, MAX_CLOCKS_PER_MICROINSTRUCTION + remaining, true)
}

// Runs until NATIVE_COUNT increases, which is the edge that consumes the next opcode, or until a
// halt, a fault or 1,000,000 clocks. Breakpoints do not apply. The instruction has been
// dispatched but its microcode has not run, so its effects show on the next step.
step_native :: proc(machine: ^Machine) -> Run_Result {
	result, _ := debug_run(machine, MAX_STEP_CLOCKS, false)
	return result
}

// Runs until a breakpoint hits, the CPU halts or faults, or the clock budget (1 to 50,000,000)
// ends, and says which. A budget outside the range runs nothing and reports Budget. A breakpoint
// hits on the edge a NATIVE dispatch consumes an opcode at its address, never on an operand word.
run_until :: proc(machine: ^Machine, clocks: u32) -> (Run_Result, Stop_Reason) {
	if clocks == 0 || clocks > MAX_RUN_CLOCKS {
		return {state = inspect(machine)}, .Budget
	}
	return debug_run(machine, clocks, true)
}

// Breakpoints run in the C batch loop (watch.odin). Single steps, and every run while an exact
// profile is active, take the single-edge loop, which stops at the same edges.
@(private)
debug_run :: proc(machine: ^Machine, limit: u32, use_breakpoints: bool) -> (Run_Result, Stop_Reason) {
	if !use_breakpoints || machine.profile.active {
		return single_edge_run(machine, limit, use_breakpoints)
	}
	clocks, retired, event, hit := run_batch(machine, limit, false, machine.breakpoints.count != 0)
	result := Run_Result{u64(clocks), u64(retired), inspect(machine)}
	reason := Stop_Reason.Budget
	if event == .Idle || event == .Trapped {
		reason = .Faulted if result.state.fault != .None else .Halted
	} else if hit {
		reason = .Breakpoint
	}
	return result, reason
}

// The run edge by edge. Without use_breakpoints it stops on any dispatch, as step_native does.
@(private)
single_edge_run :: proc(machine: ^Machine, limit: u32, use_breakpoints: bool) -> (Run_Result, Stop_Reason) {
	result: Run_Result
	reason := Stop_Reason.Budget
	state := machine.cpu_state
	watch_dispatch := !use_breakpoints || machine.breakpoints.count != 0
	last_count := cpu.cons32_cpu_observe(state, .Native_Count)
	for result.clocks < u64(limit) && reason == .Budget {
		event := clock_edge(machine, nil)
		if event == .Idle {
			reason = .Halted
			break
		}
		result.clocks += 1
		if event == .Retired {
			result.retired += 1
		}
		if watch_dispatch {
			count := cpu.cons32_cpu_observe(state, .Native_Count)
			if count != last_count {
				last_count = count
				if !use_breakpoints || has_breakpoint(&machine.breakpoints, observe(state, .IR_Address)) {
					reason = .Breakpoint
				}
			}
		}
		if event == .Trapped {
			reason = .Halted
		}
	}
	result.state = inspect(machine)
	if reason == .Halted && result.state.fault != .None {
		reason = .Faulted
	}
	return result, reason
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
