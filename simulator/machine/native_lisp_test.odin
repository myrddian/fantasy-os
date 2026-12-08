/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import "cons32:native"

@(test)
lisp_pair_bitmap :: proc(t: ^testing.T) {
	m: Machine
	if !testing.expect(t, init(&m)) {
		return
	}
	defer destroy(&m)
	b: Builder
	bitmap :: RESULTS + 256
	for word, index in ([?]u32{0x80000001, 1}) {
		lit(&b, word)
		lit(&b, bitmap + 4*u32(index))
		op(&b, .STORE)
	}
	// The guarded read must distinguish a free slot from an in-range live slot.
	cases := [?][3]u32{
		{1, 0, 0}, {1, 1, 1}, {9, 2, 0}, {249, 32, 1}, {257, 33, 1},
		{257, 32, 0}, {265, 34, 0}, {0, 32, 0}, {2, 32, 0}, {5, 32, 0}, {0xfffffff9, 1, 0},
	}
	for c, i in cases {
		lit(&b, 1234)
		lit(&b, bitmap)
		lit(&b, c[1])
		lit(&b, c[0])
		op(&b, .LIVEPAIR)
		record(&b, 2, 2*i)
	}
	op(&b, .HALT)
	run_v2(t, &m, &b)
	for c, i in cases {
		expect_ram(t, &m, RESULTS + 8*u32(i), {c[2], 1234})
	}
}

@(test)
lisp_native_stack_reserve :: proc(t: ^testing.T) {
	m: Machine
	if !testing.expect(t, init(&m)) {
		return
	}
	defer destroy(&m)
	b: Builder
	cases := [?][3]u32{{2048, 2048, 1}, {2044, 4096, 0}, {4096, 2044, 0}, {4096, 4096, 1}}
	for c, i in cases {
		lit(&b, 0x00f00000 - c[0])
		with(&b, .WRCTX, 2)
		lit(&b, 0x01000000 - c[1])
		with(&b, .WRCTX, 4)
		op(&b, .STACKROOM)
		record(&b, 1, i)
	}
	op(&b, .HALT)
	run_v2(t, &m, &b)
	expect_ram(t, &m, RESULTS, {1, 0, 0, 1})
}

@(test)
lisp_pair_short_stack :: proc(t: ^testing.T) {
	for depth in 0..<3 {
		b: Builder
		for i in 0..<depth {
			lit(&b, u32(i))
		}
		op(&b, .LIVEPAIR)
		state := expect_native_fault(t, &b, .Micro_Trap, 1)
		testing.expect_value(t, state.native.dsp, 0x00f00000 - 4*u32(depth))
	}
}

@(test)
lisp_bitmap_fault_preserves_operands :: proc(t: ^testing.T) {
	b: Builder
	lit(&b, 0xffffffff)
	lit(&b, 1)
	lit(&b, 1)
	op(&b, .LIVEPAIR)
	state := expect_native_fault(t, &b, .Memory_Error)
	testing.expect_value(t, state.native.dsp, 0x00f00000 - 12)
}

@(test)
lisp_pair_snapshot :: proc(t: ^testing.T) {
	m: Machine
	if !testing.expect(t, init(&m)) {
		return
	}
	defer destroy(&m)
	b: Builder
	lit(&b, RESULTS)
	lit(&b, 32)
	lit(&b, 249)
	op(&b, .LIVEPAIR, .HALT)
	image := finish(&b)
	defer delete(image)
	testing.expect(t, load_native(&m, image))
	testing.expect(t, write_memory(&m, RESULTS, {0x80000000}, 4) == .None)
	for _ in 0..<3 {
		step_native(&m)
	}
	run_until(&m, 5)
	testing.expect_value(t, inspect(&m).native.ir, u32(native.Opcode.LIVEPAIR))
	saved := make([]byte, snapshot_size(&m))
	defer delete(saved)
	testing.expect(t, save_snapshot(&m, saved))
	expected, reason := run_until(&m, 1000)
	testing.expect(t, reason == .Halted)
	testing.expect(t, restore_snapshot(&m, saved))
	actual, replay := run_until(&m, 1000)
	testing.expect(t, actual == expected && replay == reason)
	stack := read_data_stack(&m, 3)
	defer delete(stack)
	testing.expect(t, len(stack) == 1 && stack[0] == 1)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
