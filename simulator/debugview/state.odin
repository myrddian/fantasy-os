/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugview

import "cons32:simulator/machine"

// Snapshots of the CPU, the trap frame, memory, stacks and device state through the machine package.
// Memory is RAM only. The I/O snapshot reads device state without a guest bus transaction.

io_state :: proc(v: ^Debug_View) -> machine.IO_State {
	return machine.inspect_io(v.machine)
}

sequencer_state :: proc(v: ^Debug_View) -> ([machine.SEQUENCER_CHANNELS]machine.Sequencer_Channel, bool) {
	return machine.inspect_sequencer(v.machine)
}

// The CPU as the CPU pane shows it; IE is state.native.ie. FP is A12, and the trap frame is
// decoded while a trap is being delivered (in_trap).
Cpu_State :: struct {
	state:   machine.State,
	fp:      u32,
	in_trap: bool,
	frame:   machine.Trap_Frame,
}

// A data stack entry, top first, with the symbol its value resolves to.
Stack_Entry :: struct {
	value:  u32,
	symbol: string,
}

// A call frame of the backtrace, innermost first, with its return address resolved.
Frame_Entry :: struct {
	frame:  machine.Call_Frame,
	symbol: string,
}

cpu :: proc(v: ^Debug_View) -> Cpu_State {
	result := Cpu_State{state = machine.inspect(v.machine)}
	result.fp = result.state.a[12]
	result.frame, result.in_trap = machine.read_trap_frame(v.machine)
	return result
}

// Reads words RAM words from address, at most MAX_ACCESS_COUNT, as read_memory does: the result
// is allocated with context.allocator and owned by the caller, and a refused read allocates
// nothing.
memory :: proc(v: ^Debug_View, address: u32, words: int) -> ([]u32, machine.Debug_Error) {
	return machine.read_memory(v.machine, address, words, 4)
}

// Writes one RAM word as MCP memory_write does. A refused write changes nothing.
write_word :: proc(v: ^Debug_View, address, value: u32) -> machine.Debug_Error {
	values := [1]u32{value}
	error := machine.write_memory(v.machine, address, values[:], 4)
	if error == .None {
		invalidate(v)
	}
	return error
}

// The data stack from the top, on-chip entries included, at most MAX_STACK_ENTRIES. The entries
// and their symbols are allocated with context.temp_allocator.
data_stack :: proc(v: ^Debug_View) -> []Stack_Entry {
	values := machine.read_data_stack(v.machine, machine.MAX_STACK_ENTRIES)
	defer delete(values)
	entries := make([]Stack_Entry, len(values), context.temp_allocator)
	for value, index in values {
		entries[index] = {value, resolve(v, value)}
	}
	return entries
}

// The caller chain from the return stack (machine.call_chain), at most MAX_FRAMES, allocated with
// context.temp_allocator. An entry without a frame has fp 0.
backtrace :: proc(v: ^Debug_View) -> []Frame_Entry {
	frames := machine.call_chain(v.machine, machine.MAX_FRAMES)
	defer delete(frames)
	entries := make([]Frame_Entry, len(frames), context.temp_allocator)
	for frame, index in frames {
		entries[index] = {frame, resolve(v, frame.return_address)}
	}
	return entries
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
