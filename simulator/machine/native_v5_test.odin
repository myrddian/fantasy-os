/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import "cons32:native"
import cpu "cons32:simulator/bindings"

@(private)
install_pair_descriptor :: proc(b: ^Builder, at: u32, tuple: [3]u32) {
	for value, index in tuple {
		poke(b, value, at + 4 * u32(index))
	}
	lit(b, at)
	op(b, Opcode_Name(0x3d)) // Literal PAIRSET opcode, independent of the assembler.
}

@(private = "file")
pair_tuple :: proc(state: State) -> [4]u32 {
	return {state.a[7], state.a[3], state.a[9], state.m[9]}
}

@(test)
v5_pairset_and_pair_access :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	b := Builder{}
	for code: u32 = 8; code <= 10; code += 1 {
		with(&b, .RDCTX, code)
		record(&b, 1, int(code - 8))
	}

	// Install a prefix with a preexisting pair. CAR/CDR can read it and CONS uses
	// the remaining cell rather than overwriting that prefix.
	poke(&b, 0x11, 0x10000)
	poke(&b, 0x22, 0x10004)
	install_pair_descriptor(&b, 0x2800, {0x10000, 0x10008, 0x10010})
	for code: u32 = 8; code <= 10; code += 1 {
		with(&b, .RDCTX, code)
		record(&b, 1, int(code - 5))
	}
	lit(&b, 0x10001)
	op(&b, .CAR)
	record(&b, 1, 6)
	lit(&b, 0x10001)
	op(&b, .CDR)
	record(&b, 1, 7)
	lit(&b, 0x33)
	lit(&b, 0x44)
	op(&b, .CONS, .HALT)

	state := run_native(t, &system, finish(&b))
	testing.expect_value(t, state.phase, cpu.Phase.Halted)
	testing.expect_value(t, state.native.dsp, 0x00effffc)
	testing.expect_value(t, state.native.tos, 0x10009)
	testing.expect_value(t, pair_tuple(state), [4]u32{0x10000, 0x10010, 0x10010, 0x10010})
	expect_ram(t, &system, RESULTS, {0x00e00000, 0x00e00000, 0x00e00000,
		0x10000, 0x10008, 0x10010, 0x11, 0x22})
	expect_ram(t, &system, 0x10000, {0x11, 0x22, 0x33, 0x44})
}

@(test)
v5_pairset_accepts_descriptor_at_ram_end :: proc(t: ^testing.T) {
	system: Machine
	top: u32 = 32 * MIB
	if !testing.expect(t, init(&system, ram_bytes = top)) {
		return
	}
	defer destroy(&system)
	b := Builder{}
	// WRCTX 5 updates A17. PAIRSET must still use reset RAM_TOP in A20.
	lit(&b, top - 16)
	with(&b, .WRCTX, 5)
	install_pair_descriptor(&b, top - 12, {top - 8, top, top})
	op(&b, .HALT)
	state := run_native(t, &system, finish(&b))
	testing.expect_value(t, state.phase, cpu.Phase.Halted)
	testing.expect_value(t, pair_tuple(state), [4]u32{top - 8, top, top, top})
	testing.expect_value(t, state.native.dsp, top - MIB)
	testing.expect_value(t, state.native.rs_base, top - 16)
	ram_size: [1]u32
	reading, ok := read_scratch(&system, .A, 20, 1, ram_size[:])
	testing.expect(t, ok && reading[0] == top)
}

@(test)
v5_invalid_pairset_preserves_tuple_and_operands :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	valid := [3]u32{0x11000, 0x11008, 0x11010}
	bad_values := [?][3]u32{
		{0x12004, 0x12008, 0x12010}, {0x12000, 0x12004, 0x12010},
		{0x12000, 0x12008, 0x1200c}, {0x12008, 0x12000, 0x12010},
		{0x12000, 0x12018, 0x12010}, {0x12000, 0x12008, 0x1000008},
	}
	bad_addresses := [?]u32{1, 0xffff_fffc, 0x0100_0000 - 8}
	for index in 0 ..< len(bad_values) + len(bad_addresses) {
		b := Builder{}
		install_pair_descriptor(&b, 0x2800, valid)
		lit(&b, 0xace)
		at: u32 = 0x2820
		if index < len(bad_values) {
			install_pair_descriptor(&b, at, bad_values[index])
		} else {
			at = bad_addresses[index - len(bad_values)]
			lit(&b, at)
			op(&b, Opcode_Name(0x3d))
		}
		op(&b, .HALT)
		state := run_native(t, &system, finish(&b))
		testing.expectf(t, state.phase == .Faulted && state.fault == .Micro_Trap,
			"case %d: %v %v", index, state.phase, state.fault)
		testing.expect_value(t, state.instruction >> 45 & 255, 13)
		testing.expect_value(t, pair_tuple(state), [4]u32{valid[0], valid[1], valid[2], valid[2]})
		testing.expect_value(t, state.native.dsp, 0x00effff8)
		testing.expect_value(t, state.native.tos, at)
		testing.expect_value(t, state.native.nos, 0xace)
	}
}

@(test)
v5_pairset_delivers_reason_13 :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	b := Builder{}
	install(&b)
	install_pair_descriptor(&b, 0x2800, {0x11000, 0x11008, 0x11010})
	lit(&b, 0xcafe)
	lit(&b, 3)
	pc := builder_pc(&b)
	op(&b, Opcode_Name(0x3d))
	halting_handler(&b)
	state := run_native(t, &system, finish(&b))
	expected := initial_frame(13, pc)
	expected.dsp -= 8
	expect_delivered(t, &system, state, expected)
	expect_ram(t, &system, expected.dsp, {3, 0xcafe})
	testing.expect_value(t, pair_tuple(state), [4]u32{0x11000, 0x11008, 0x11010, 0x11010})
}

@(test)
v5_rejects_missing_operand_and_other_context_codes :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	cases := [?][3]u32{{0x3d, 0, 1}, {0x39, 19, 11}, {0x39, 0xffff_ffff, 11}, {0x3a, 8, 11}}
	for entry in cases {
		b := Builder{}
		if entry[0] == 0x3d {
			op(&b, .PAIRSET)
		} else {
			with(&b, Opcode_Name(entry[0]), entry[1])
		}
		state := run_native(t, &system, finish(&b))
		testing.expect_value(t, state.phase, cpu.Phase.Faulted)
		testing.expect_value(t, state.fault, cpu.Fault.Micro_Trap)
		testing.expect_value(t, state.instruction >> 45 & 255, u64(entry[2]))
		testing.expect_value(t, state.native.dsp, 0x00f00000)
		testing.expect_value(t, pair_tuple(state), [4]u32{0x00e00000, 0x00e00000, 0x00e00000, 0x00e00000})
	}
}

@(test)
v5_invalid_images_leave_running_machine_unchanged :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)
	b := Builder{}
	lit(&b, 42)
	op(&b, .HALT)
	before := run_native(t, &system, finish(&b))
	invalid := make([]byte, native.HEADER_BYTES + 14 * MIB + 4)
	defer delete(invalid)
	copy(invalid, native.HEADER_V6)
	testing.expect(t, !load_native(&system, invalid))
	testing.expect(t, !load_native(&system, invalid[:native.HEADER_BYTES + 3]))
	invalid[4] = 5
	testing.expect(t, !load_native(&system, invalid[:native.HEADER_BYTES + 4]))
	testing.expect_value(t, system.version, 6)
	testing.expect_value(t, inspect(&system).native.tos, before.native.tos)
	expect_ram(t, &system, 0, {0x002a01fe, 0})
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
