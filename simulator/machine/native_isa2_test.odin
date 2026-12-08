/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

// Native ISA v2 groups on the v2 microcode image. Expected words are derived by hand from
// spec/isa/native-v2.md. Programs record results at RESULTS, top of stack first.

// Runs a packed builder to HALT on system and expects an empty data stack.
@(private)
run_v2 :: proc(t: ^testing.T, system: ^Machine, b: ^Builder, loc := #caller_location) -> State {

	state := run_native(t, system, finish(b))
	testing.expect_value(t, state.phase, cpu.Phase.Halted, loc)
	testing.expect_value(t, state.native.dsp, 0x00F00000, loc)
	return state
}

@(test)
bytes_and_halves :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	lit(&b, 0x80)
	lit(&b, 0x2001)
	op(&b, .STOREB)
	lit(&b, 0x1FF) // Only the low byte reaches lane 2.
	lit(&b, 0x2002)
	op(&b, .STOREB)
	lit(&b, 0x2001)
	op(&b, .LOADB)
	record(&b, 1, 0)
	lit(&b, 0x2001)
	op(&b, .LOADBS)
	record(&b, 1, 1)
	lit(&b, 0x8001)
	lit(&b, 0x2006)
	op(&b, .STOREH)
	lit(&b, 0x2006)
	op(&b, .LOADH)
	record(&b, 1, 2)
	lit(&b, 0x2006)
	op(&b, .LOADHS)
	record(&b, 1, 3)
	lit(&b, 0x2004)
	op(&b, .LOADH)
	record(&b, 1, 4)
	lit(&b, 0x17FFF) // STOREH keeps the low 16 bits.
	lit(&b, 0x2004)
	op(&b, .STOREH)
	lit(&b, 0x2004)
	op(&b, .LOADHS)
	record(&b, 1, 5)
	lit(&b, 0x2000)
	op(&b, .LOAD)
	record(&b, 1, 6)
	lit(&b, 0x2004)
	op(&b, .LOAD)
	record(&b, 1, 7)
	op(&b, .HALT)
	run_v2(t, &system, &b)
	expect_ram(t, &system, RESULTS, {0x80, 0xFFFFFF80, 0x8001, 0xFFFF8001, 0, 0x7FFF, 0x00FF8000, 0x80017FFF})
}

@(test)
halfword_and_byte_faults :: proc(t: ^testing.T) {
	// A misaligned STOREH faults Memory_Error, keeps its operands and writes no byte.
	store: Builder
	lit(&store, 0xABCD)
	lit(&store, 0x2004)
	op(&store, .STOREH)
	lit(&store, 0xBEEF)
	lit(&store, 0x2005)
	op(&store, .STOREH)
	{
		system: Machine
		testing.expect(t, init(&system))
		defer destroy(&system)

		state := run_native(t, &system, finish(&store))
		testing.expect_value(t, state.fault, cpu.Fault.Memory_Error)
		testing.expect_value(t, state.native.dsp, 0x00EFFFF8)
		tos, _ := native_tos(&system)
		testing.expect_value(t, tos, 0x2005)
		expect_ram(t, &system, 0x2004, {0x0000ABCD})
	}

	for opcode in ([?]Opcode_Name{.LOADH, .LOADHS}) {
		load: Builder
		lit(&load, 0x2003)
		op(&load, opcode)
		state := expect_native_fault(t, &load, .Memory_Error)
		testing.expect_value(t, state.native.dsp, 0x00EFFFFC)
		testing.expect_value(t, state.native.tos, 0x2003)
	}

	// Byte lanes are rejected by device registers: IRQ ENABLE takes only full words.
	for opcode in ([?]Opcode_Name{.STOREB, .STOREH}) {
		register: Builder
		lit(&register, 1)
		lit(&register, 0xF005A004)
		op(&register, opcode)
		expect_native_fault(t, &register, .Memory_Error)
	}

	// Stack checks come first: an odd address with one operand is an underflow.
	underflow: Builder
	lit(&underflow, 0x2005)
	op(&underflow, .STOREH)
	expect_native_fault(t, &underflow, .Micro_Trap, 1)
}

@(test)
shifts_mul :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	binary :: proc(b: ^Builder, x, y: u32, opcode: Opcode_Name) {
		lit(b, x)
		lit(b, y)
		op(b, opcode)
	}
	binary(&b, 1, 31, .SHL)
	binary(&b, 0x80000000, 4, .SAR)
	binary(&b, 0x80000000, 4, .SHR)
	binary(&b, 7, 6, .MUL)
	binary(&b, 1, 32, .SHL) // The count is bits 4:0, so 32 shifts by 0.
	binary(&b, 0x10000, 0x10001, .MUL)
	binary(&b, 0xFFFFFFFF, 33, .SHR)
	lit(&b, 5)
	op(&b, .NEG)
	lit(&b, 0)
	op(&b, .NEG)
	lit(&b, 0x0F0F0F0F)
	op(&b, .NOT)
	record(&b, 10)
	op(&b, .HALT)
	run_v2(t, &system, &b)
	expect_ram(t, &system, RESULTS, {
		0xF0F0F0F0, 0, 0xFFFFFFFB, 0x7FFFFFFF, 0x00010000, 1, 42, 0x08000000, 0xF8000000, 0x80000000,
	})
}

@(test)
div_edge_cases :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	Case :: struct {
		x, y:   u32,
		opcode: Opcode_Name,
		want:   u32,
	}
	cases := [?]Case {
		{7, neg(-2), .DIV, neg(-3)},
		{7, neg(-2), .MOD, 1},
		{neg(-7), 2, .DIV, neg(-3)},
		{neg(-7), 2, .MOD, neg(-1)},
		{neg(-7), neg(-2), .DIV, 3},
		{neg(-7), neg(-2), .MOD, neg(-1)},
		{0x80000000, neg(-1), .DIV, 0x80000000},
		{0x80000000, neg(-1), .MOD, 0},
		{0x80000000, 0x80000000, .DIV, 1},
		{0x80000000, 0x80000000, .MOD, 0},
		{0, 5, .DIV, 0},
		{100, 7, .DIVU, 14},
		{100, 7, .MODU, 2},
		{0xFFFFFFFF, 16, .DIVU, 0x0FFFFFFF},
		{0xFFFFFFFF, 16, .MODU, 15},
		{0xFFFFFFFF, 0x80000001, .DIVU, 1},
		{0xFFFFFFFF, 0x80000001, .MODU, 0x7FFFFFFE},
		{5, 0x80000000, .DIVU, 0},
		{5, 0x80000000, .MODU, 5},
	}
	b: Builder
	expected: [len(cases)]u32
	for entry, index in cases {
		lit(&b, entry.x)
		lit(&b, entry.y)
		op(&b, entry.opcode)
		record(&b, 1, index)
		expected[index] = entry.want
	}
	op(&b, .HALT)
	run_v2(t, &system, &b)
	expect_ram(t, &system, RESULTS, expected[:])
}

// A zero divisor traps with reason 9 and leaves both operands. Underflow comes first.
@(test)
div_by_zero :: proc(t: ^testing.T) {
	for opcode in ([?]Opcode_Name{.DIV, .MOD, .DIVU, .MODU}) {
		zero: Builder
		lit(&zero, 5)
		lit(&zero, 0)
		op(&zero, opcode)
		state := expect_native_fault(t, &zero, .Micro_Trap, 9)
		testing.expect_value(t, state.native.dsp, 0x00EFFFF8)
		testing.expect_value(t, state.native.tos, 0)
		testing.expect_value(t, state.native.nos, 5)

		underflow: Builder
		lit(&underflow, 0)
		op(&underflow, opcode)
		expect_native_fault(t, &underflow, .Micro_Trap, 1)
	}
}

@(test)
compare_signed :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	Case :: struct {
		x, y:   u32,
		opcode: Opcode_Name,
		want:   u32,
	}
	cases := [?]Case {
		{neg(-1), 1, .LT, 1},
		{1, neg(-1), .LT, 0},
		{3, 3, .LT, 0},
		{0x80000000, 0x7FFFFFFF, .LT, 1},
		{neg(-1), 1, .GT, 0},
		{1, neg(-1), .GT, 1},
		{3, 3, .GT, 0},
		{0x80000000, 0x7FFFFFFF, .GT, 0},
		{neg(-2), 2, .LE, 1},
		{2, neg(-2), .LE, 0},
		{3, 3, .LE, 1},
		{0x7FFFFFFF, 0x80000000, .LE, 0},
	}
	b: Builder
	expected: [len(cases)]u32
	for entry, index in cases {
		lit(&b, entry.x)
		lit(&b, entry.y)
		op(&b, entry.opcode)
		record(&b, 1, index)
		expected[index] = entry.want
	}
	op(&b, .HALT)
	run_v2(t, &system, &b)
	expect_ram(t, &system, RESULTS, expected[:])

	underflow: Builder
	lit(&underflow, 1)
	op(&underflow, .LT)
	expect_native_fault(t, &underflow, .Micro_Trap, 1)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
