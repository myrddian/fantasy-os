/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:log"
import "core:testing"
import cpu "cons32:simulator/bindings"

@(private = "file")
expect_result :: proc(
	t: ^testing.T,
	system: ^Machine,
	state: State,
	tos: u32,
	loc := #caller_location,
) {
	testing.expect_value(t, state.phase, cpu.Phase.Halted, loc)
	testing.expect_value(t, state.native.dsp, 0x00EFFFFC, loc)
	testing.expect_value(t, state.native.rsp, 0x01000000, loc)
	testing.expect_value(t, state.a[3], 0x00E00000, loc)
	value, has_tos := native_tos(system)
	testing.expect(t, has_tos, loc = loc)
	testing.expect_value(t, value, tos, loc)
}

@(test)
native_nested_calls :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	lit(&b, 20)
	branch(&b, .CALL, "outer")
	op(&b, .HALT)
	mark(&b, "outer")
	branch(&b, .CALL, "inner")
	lit(&b, 2)
	op(&b, .ADD, .RET)
	mark(&b, "inner")
	op(&b, .DUP, .ADD, .RET)
	expect_result(t, &system, run_native(t, &system, finish(&b)), 42)
}

// The alu program of tests/integration/native.sh.
@(test)
native_alu :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	lit(&b, 0xFFFFFFFF)
	lit(&b, 1)
	op(&b, .ADD)
	branch(&b, .JZ, "zero")
	lit(&b, 99)
	op(&b, .HALT)
	mark(&b, "zero")
	lit(&b, 0xF0)
	lit(&b, 0x6C)
	op(&b, .AND)
	lit(&b, 0x0F)
	op(&b, .OR)
	lit(&b, 0xFF)
	op(&b, .XOR)
	lit(&b, 0x94)
	op(&b, .SUB)
	lit(&b, transmute(u32)i32(-4))
	op(&b, .EQ)
	branch(&b, .JZ, "wrong")
	lit(&b, 1)
	lit(&b, 2)
	op(&b, .ULT)
	branch(&b, .JZ, "wrong")
	lit(&b, transmute(u32)i32(-42))
	op(&b, .FIX, .DUP, .TAG)
	branch(&b, .JZ, "tag_ok")
	branch(&b, .JMP, "wrong")
	mark(&b, "tag_ok")
	lit(&b, 99)
	op(&b, .DROP, .UNFIX)
	lit(&b, 0x100)
	op(&b, .STORE)
	lit(&b, 0x100)
	op(&b, .LOAD)
	branch(&b, .JMP, "done")
	mark(&b, "wrong")
	lit(&b, 99)
	mark(&b, "done")
	op(&b, .HALT)
	expect_result(t, &system, run_native(t, &system, finish(&b)), 0xFFFFFFD6)
}

@(private = "file")
Workload :: enum {
	Base,
	Alu,
	Lit,
	Band,
}

@(private = "file")
workload_clocks :: proc(t: ^testing.T, workload: Workload) -> u64 {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return 0
	}
	defer destroy(&system)

	b: Builder
	switch workload {
	case .Base:
		lit(&b, 1)
	case .Alu:
		lit(&b, 1)
		for _ in 0..<100 {
			op(&b, .DUP, .ADD)
		}
	case .Lit:
		lit(&b, 1)
		for _ in 0..<100 {
			lit(&b, 1)
			op(&b, .ADD)
		}
	case .Band:
		// The display.s32 draw loop over 64 framebuffer words.
		lit(&b, 0xF0023000)
		mark(&b, "draw")
		op(&b, .DUP)
		lit(&b, 0x01010101)
		op(&b, .SWAP, .STORE)
		lit(&b, 4)
		op(&b, .ADD, .DUP)
		lit(&b, 0xF0023100)
		op(&b, .EQ)
		branch(&b, .JZ, "draw")
	}
	op(&b, .HALT)
	state := run_native(t, &system, finish(&b))
	testing.expect_value(t, state.phase, cpu.Phase.Halted)
	return state.clocks
}

@(test)
native_performance :: proc(t: ^testing.T) {
	base := workload_clocks(t, .Base)
	alu := workload_clocks(t, .Alu) - base
	lit_cost := workload_clocks(t, .Lit) - base
	band := workload_clocks(t, .Band) - base
	log.infof(
		"native clocks: base %d, alu-base %d, lit-base %d, band-base %d",
		base, alu, lit_cost, band,
	)
	testing.expect(t, alu <= 410)
	testing.expect(t, lit_cost <= 610)
	testing.expect(t, band <= 64 * 36 + 40)
}

@(private = "file")
expect_trap :: proc(t: ^testing.T, b: ^Builder, reason: u64, loc := #caller_location) -> State {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return {}
	}
	defer destroy(&system)

	state := run_native(t, &system, finish(b), 20_000_000)
	testing.expect_value(t, state.phase, cpu.Phase.Faulted, loc)
	testing.expect_value(t, state.fault, cpu.Fault.Micro_Trap, loc)
	testing.expect_value(t, (state.instruction >> 45) & 255, reason, loc)
	return state
}

@(test)
native_stack_traps :: proc(t: ^testing.T) {
	underflow: Builder
	op(&underflow, .DROP)
	expect_trap(t, &underflow, 1)

	overflow: Builder
	mark(&overflow, "push")
	lit(&overflow, 1)
	branch(&overflow, .JMP, "push")
	testing.expect_value(t, expect_trap(t, &overflow, 2).native.dsp, 0x00E00000)

	return_underflow: Builder
	op(&return_underflow, .RET)
	expect_trap(t, &return_underflow, 3)

	return_overflow: Builder
	mark(&return_overflow, "recurse")
	branch(&return_overflow, .CALL, "recurse")
	testing.expect_value(t, expect_trap(t, &return_overflow, 4).native.rsp, 0x00F00000)
}

@(test)
native_heap_and_tag_traps :: proc(t: ^testing.T) {
	heap: Builder
	install_pair_descriptor(&heap, 0x2800, {0x100000, 0x100000, 0x100008})
	mark(&heap, "allocate")
	lit(&heap, 0)
	op(&heap, .DUP, .CONS, .DROP)
	branch(&heap, .JMP, "allocate")
	testing.expect_value(t, expect_trap(t, &heap, 5).a[3], 0x100008)

	fixnum_car: Builder
	lit(&fixnum_car, 5)
	op(&fixnum_car, .FIX, .CAR)
	expect_trap(t, &fixnum_car, 6)

	unallocated_cdr: Builder
	lit(&unallocated_cdr, 0x00100001)
	op(&unallocated_cdr, .CDR)
	expect_trap(t, &unallocated_cdr, 6)

	pair_unfix: Builder
	install_pair_descriptor(&pair_unfix, 0x2800, {0x100000, 0x100000, 0x100008})
	lit(&pair_unfix, 1)
	lit(&pair_unfix, 2)
	op(&pair_unfix, .CONS, .UNFIX)
	expect_trap(t, &pair_unfix, 7)

	// Patch HALT to an ADD header with a nonzero extension.
	high_bits: Builder
	lit(&high_bits, 0x105)
	branch(&high_bits, .LIT, "patched")
	op(&high_bits, .STOREH)
	branch(&high_bits, .JMP, "patched")
	mark(&high_bits, "patched")
	op(&high_bits, .HALT)
	expect_trap(t, &high_bits, 8)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
