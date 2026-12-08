/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

// Stack shuffles, indirect calls and frames of native ISA v2 (spec/isa/native-v2.md). The v2
// layout starts with DSP = DS_BASE = 00F00000, RSP = RS_BASE = FP = 01000000.

@(test)
shuffles :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	lit(&b, 1)
	lit(&b, 2)
	op(&b, .OVER) // 1 2 1
	record(&b, 3, 0)
	lit(&b, 1)
	lit(&b, 2)
	lit(&b, 3)
	op(&b, .ROT) // 2 3 1
	record(&b, 3, 3)
	lit(&b, 1)
	lit(&b, 2)
	lit(&b, 3)
	with(&b, .PICK, 2) // 1 2 3 1
	record(&b, 4, 6)
	lit(&b, 7)
	with(&b, .PICK, 0) // 7 7
	record(&b, 2, 10)
	// 70 entries exceed the 64-entry buffer, so PICK 69 reads the deepest entry from RAM.
	for value in 0..<u32(70) {
		lit(&b, value)
	}
	with(&b, .PICK, 69)
	record(&b, 1, 12)
	with(&b, .PICK, 0)
	record(&b, 1, 13)
	for _ in 0..<70 {
		op(&b, .DROP)
	}
	op(&b, .HALT)
	run_v2(t, &system, &b)
	expect_ram(t, &system, RESULTS, {1, 2, 1, 1, 3, 2, 1, 3, 2, 1, 7, 7, 0, 69})
}

@(test)
shuffle_traps :: proc(t: ^testing.T) {
	// Missing entries trap with reason 1 and leave the stack as it was.
	rot: Builder
	lit(&rot, 1)
	lit(&rot, 2)
	op(&rot, .ROT)
	state := expect_native_fault(t, &rot, .Micro_Trap, 1)
	testing.expect_value(t, state.native.dsp, 0x00EFFFF8)
	testing.expect_value(t, state.native.tos, 2)
	testing.expect_value(t, state.native.nos, 1)

	over: Builder
	lit(&over, 1)
	op(&over, .OVER)
	expect_native_fault(t, &over, .Micro_Trap, 1)

	for n in ([?]u32{1, 0x40000000, 0xFFFFFFFF}) {
		pick: Builder
		lit(&pick, 1)
		with(&pick, .PICK, n)
		testing.expect_value(t, expect_native_fault(t, &pick, .Micro_Trap, 1).native.dsp, 0x00EFFFFC)
	}

	// With DS_LIMIT at DSP a push overflows (reason 2), but a missing entry is still reason 1.
	full :: proc(b: ^Builder) {
		lit(b, 1)
		with(b, .RDCTX, 0) // pushes 00EFFFFC
		with(b, .WRCTX, 2)
	}
	pick: Builder
	full(&pick)
	with(&pick, .PICK, 0)
	testing.expect_value(t, expect_native_fault(t, &pick, .Micro_Trap, 2).native.dsp, 0x00EFFFFC)
	over_full: Builder
	full(&over_full)
	op(&over_full, .OVER)
	expect_native_fault(t, &over_full, .Micro_Trap, 1)
	local: Builder
	full(&local)
	with(&local, .LDL, 0)
	expect_native_fault(t, &local, .Micro_Trap, 2)
}

// CALLI pushes the address after it (8), ENTER 8 pushes FP 01000000 at 00FFFFF8 and sets
// FP = 00FFFFF8 and RSP = 00FFFFF0. The local at FP - 4 is 00FFFFF4. LEAVE and RET restore
// RSP and FP to 01000000.
@(test)
calli_frames :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	branch(&b, .LIT, "function")
	op(&b, .CALLI)
	op(&b, .HALT)
	mark(&b, "function")
	with(&b, .ENTER, 8)
	lit(&b, 42)
	with(&b, .STL, neg(-4))
	with(&b, .LDL, neg(-4))
	with(&b, .LEAL, neg(-8))
	with(&b, .RDCTX, 6)
	record(&b, 1, 0)
	with(&b, .RDCTX, 1)
	record(&b, 1, 1)
	op(&b, .LEAVE, .RET)

	state := run_native(t, &system, finish(&b))
	testing.expect_value(t, state.phase, cpu.Phase.Halted)
	testing.expect_value(t, state.native.npc, 10) // HALT at 8 consumed
	testing.expect_value(t, state.native.rsp, 0x01000000)
	testing.expect_value(t, state.a[12], 0x01000000)
	testing.expect_value(t, state.native.dsp, 0x00EFFFF8)
	testing.expect_value(t, state.native.tos, 0x00FFFFF0)
	testing.expect_value(t, state.native.nos, 42)
	expect_ram(t, &system, RESULTS, {0x00FFFFF8, 0x00FFFFF0})
	expect_ram(t, &system, 0x00FFFFF4, {42, 0x01000000, 8})
}

@(test)
frame_rounding :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	// With RS_LIMIT 00FFFFF0, ENTER 5 reserves 8 bytes, ENTER 12 ends exactly at the limit and
	// ENTER 0 only saves FP. Each RDCTX pair pushes RSP then FP.
	b: Builder
	lit(&b, 0x00FFFFF0)
	with(&b, .WRCTX, 4)
	for n in ([?]u32{5, 12, 0}) {
		with(&b, .ENTER, n)
		with(&b, .RDCTX, 1)
		with(&b, .RDCTX, 6)
		op(&b, .LEAVE)
	}
	with(&b, .RDCTX, 1)
	with(&b, .RDCTX, 6)
	record(&b, 8)
	op(&b, .HALT)
	run_v2(t, &system, &b)
	expect_ram(t, &system, RESULTS, {
		0x01000000, 0x01000000, 0x00FFFFFC, 0x00FFFFFC, 0x00FFFFFC, 0x00FFFFF0, 0x00FFFFFC, 0x00FFFFF4,
	})
}

@(test)
frame_traps :: proc(t: ^testing.T) {
	no_frame: Builder
	op(&no_frame, .LEAVE)
	testing.expect_value(t, expect_native_fault(t, &no_frame, .Micro_Trap, 3).native.rsp, 0x01000000)

	above_base: Builder
	lit(&above_base, 0x01000004)
	with(&above_base, .WRCTX, 6)
	op(&above_base, .LEAVE)
	expect_native_fault(t, &above_base, .Micro_Trap, 3)

	// A misaligned FP faults before LEAVE changes RSP or FP.
	misaligned: Builder
	lit(&misaligned, 0x00FFFFF2)
	with(&misaligned, .WRCTX, 6)
	op(&misaligned, .LEAVE)
	state := expect_native_fault(t, &misaligned, .Memory_Error)
	testing.expect_value(t, state.native.rsp, 0x01000000)
	testing.expect_value(t, state.a[12], 0x00FFFFF2)

	// ENTER 9 needs 4 + 12 bytes, one word more than 00FFFFF4 leaves, and changes nothing.
	too_deep: Builder
	lit(&too_deep, 0x00FFFFF4)
	with(&too_deep, .WRCTX, 4)
	with(&too_deep, .ENTER, 9)
	state = expect_native_fault(t, &too_deep, .Micro_Trap, 4)
	testing.expect_value(t, state.native.rsp, 0x01000000)
	testing.expect_value(t, state.a[12], 0x01000000)

	for n in ([?]u32{0xFFFFFFFC, 0xFFFFFFFD, 0xFFFFFFFF}) {
		huge: Builder
		with(&huge, .ENTER, n)
		testing.expect_value(t, expect_native_fault(t, &huge, .Micro_Trap, 4).native.rsp, 0x01000000)
	}

	// CALLI at RS_LIMIT keeps its target on the data stack.
	full: Builder
	lit(&full, 0x01000000)
	with(&full, .WRCTX, 4)
	lit(&full, 0)
	op(&full, .CALLI)
	state = expect_native_fault(t, &full, .Micro_Trap, 4)
	testing.expect_value(t, state.native.dsp, 0x00EFFFFC)
	testing.expect_value(t, state.native.tos, 0)

	empty: Builder
	op(&empty, .CALLI)
	expect_native_fault(t, &empty, .Micro_Trap, 1)
}

@(test)
jmpi :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	branch(&b, .LIT, "target")
	op(&b, .JMPI)
	lit(&b, 99)
	op(&b, .HALT)
	mark(&b, "target")
	lit(&b, 7)
	record(&b, 1)
	op(&b, .HALT)
	run_v2(t, &system, &b)
	expect_ram(t, &system, RESULTS, {7})
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
