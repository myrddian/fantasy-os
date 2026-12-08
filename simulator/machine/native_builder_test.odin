/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import "cons32:native"
import cpu "cons32:simulator/bindings"

// Hand-packed C32N fixtures. Operand helpers use explicit long forms to keep label placement
// independent of assembler relaxation. Raw slots allow invalid-opcode fixtures.
@(private)
Builder :: struct {
	slots:  [dynamic]u16,
	labels: map[string]u32,
	fixups: [dynamic]Fixup,
}

@(private)
Fixup :: struct {
	index: int,
	label: string,
}

@(private)
op :: proc(builder: ^Builder, opcodes: ..native.Opcode) {
	for opcode in opcodes {
		append(&builder.slots, u16(opcode))
	}
}

@(private)
lit :: proc(builder: ^Builder, value: u32) {
	with(builder, .LIT, value)
}

@(private)
with :: proc(builder: ^Builder, opcode: native.Opcode, operand: u32) {
	append(&builder.slots, (u16(opcode) << 8) | 0xfe, u16(operand), u16(operand >> 16))
}

@(private)
raw_slots :: proc(builder: ^Builder, values: ..u16) {
	append(&builder.slots, ..values)
}

@(private)
branch :: proc(builder: ^Builder, opcode: native.Opcode, label: string) {
	with(builder, opcode, 0)
	append(&builder.fixups, Fixup{len(builder.slots) - 2, label})
}

@(private)
builder_pc :: proc(builder: ^Builder) -> u32 {
	return 2 * u32(len(builder.slots))
}

@(private)
mark :: proc(builder: ^Builder, label: string) {
	builder.labels[label] = builder_pc(builder)
}

// Returns an image owned by the caller and releases the builder.
@(private)
finish :: proc(builder: ^Builder) -> []byte {
	for fixup in builder.fixups {
		target := builder.labels[fixup.label]
		builder.slots[fixup.index] = u16(target)
		builder.slots[fixup.index + 1] = u16(target >> 16)
	}
	image := make([]byte, native.HEADER_BYTES + int(builder_pc(builder)))
	copy(image, native.HEADER_V6)
	for slot, index in builder.slots {
		offset := native.HEADER_BYTES + 2 * index
		image[offset] = byte(slot)
		image[offset + 1] = byte(slot >> 8)
	}
	delete(builder.slots)
	delete(builder.labels)
	delete(builder.fixups)
	return image
}

// Loads the image and runs until the CPU halts or faults, or the clock count reaches limit.
@(private)
run_native :: proc(
	t: ^testing.T,
	system: ^Machine,
	image: []byte,
	limit: u64 = 1_000_000,
) -> State {
	defer delete(image)
	testing.expect(t, load_native(system, image))
	state := inspect(system)
	for state.phase != .Halted && state.phase != .Faulted && state.clocks < limit {
		result, ok := run_clocks(system, MAX_CLOCKS)
		testing.expect(t, ok)
		state = result.state
	}
	return state
}

// Native tests record results with STORE at RESULTS + 4 * index, top of stack first.
@(private)
RESULTS :: 0x3000

@(private)
record :: proc(builder: ^Builder, count: int, first := 0) {
	for index in first..<first + count {
		lit(builder, RESULTS + 4 * u32(index))
		op(builder, .STORE)
	}
}

@(private)
expect_ram :: proc(t: ^testing.T, system: ^Machine, address: u32, expected: []u32, loc := #caller_location) {
	for value, index in expected {
		word, ok := peek_ram_word(system, address + 4 * u32(index))
		testing.expectf(t, ok && word == value, "word %08X: got %08X, want %08X",
		                address + 4 * u32(index), word, value, loc = loc)
	}
}

// Runs a packed builder on a fresh machine and expects a fault. A Micro_Trap must carry reason; the
// state is returned for further checks of what the trap left unchanged.
@(private)
expect_native_fault :: proc(
	t: ^testing.T,
	builder: ^Builder,
	fault: cpu.Fault,
	reason: u64 = 0,
	loc := #caller_location,
) -> State {
	system: Machine
	if !testing.expect(t, init(&system), loc = loc) {
		return {}
	}
	defer destroy(&system)

	state := run_native(t, &system, finish(builder))
	testing.expect_value(t, state.phase, cpu.Phase.Faulted, loc)
	testing.expect_value(t, state.fault, fault, loc)
	if fault == .Micro_Trap {
		testing.expect_value(t, (state.instruction >> 45) & 255, reason, loc)
	}
	return state
}

@(private)
Opcode_Name :: native.Opcode

// The two's complement word of a negative test value.
@(private)
neg :: proc(value: i32) -> u32 {
	return u32(value)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
