/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:encoding/endian"
import "core:testing"
import cpu "cons32:simulator/bindings"

// Rectangle checks of spec/isa/native-v6.md: exact overlap at one stride, the descriptor and a
// stale continuation marker. Behaviour only.

// With one stride, only rows that really meet are refused, so columns side by side on one
// surface copy. Unequal strides refuse any meeting spans.
@(test)
rect_equal_strides_refuse_only_true_overlap :: proc(t: ^testing.T) {
	side := [?]Rect{
		{RECT_TARGET + 8, RECT_TARGET, 64, 64, 8, 20, 0, 0},
		{RECT_TARGET, RECT_TARGET + 16, 64, 64, 8, 20, 0, 0},
		{RECT_TARGET + 3 * 64 + 24, RECT_TARGET, 64, 64, 8, 20, 0, 0},
		{RECT_TARGET + 56, RECT_TARGET, 64, 64, 8, 20, 0, 0},
		{RECT_TARGET + 1, RECT_TARGET + 70, 1024, 1024, 69, 9, 0, 0},
	}
	for rect in side {
		expect_rect_result(t, MOVER, rect)
		expect_rect_result(t, MOVEK, rect)
	}
	meeting := [?]Rect{
		{RECT_TARGET + 57, RECT_TARGET, 64, 64, 8, 20, 0, 0},
		{RECT_TARGET + 3 * 64 + 60, RECT_TARGET, 64, 64, 8, 20, 0, 0},
		{RECT_TARGET + 64 * 19, RECT_TARGET, 64, 64, 8, 20, 0, 0},
		{RECT_TARGET + 8, RECT_TARGET, 8, 8, 8, 20, 0, 0},
		{RECT_TARGET, RECT_TARGET + 0x500 - 7, 64, 64, 8, 21, 0, 0},
	}
	for rect, index in meeting {
		testing.expectf(t, expect_rect_trap(t, MOVER, RECT_DESC, rect), "meeting %d", index)
		testing.expectf(t, expect_rect_trap(t, MOVEK, RECT_DESC, rect), "meeting %d", index)
	}
	// Disjoint rows, but the strides differ and the spans meet.
	unequal := Rect{RECT_TARGET + 8, RECT_TARGET, 72, 64, 8, 4, 0, 0}
	testing.expect(t, expect_rect_trap(t, MOVER, RECT_DESC, unequal))
	testing.expect(t, expect_rect_trap(t, MOVEK, RECT_DESC, unequal))
}

// A destination over the descriptor's 32 bytes traps, so a restart after an interrupt reads the
// same descriptor as the first entry did.
@(test)
rect_destination_over_the_descriptor_traps :: proc(t: ^testing.T) {
	over := [?]Rect{
		{RECT_DESC + 8, RECT_SOURCE, 64, 64, 4, 1, 0, 0},
		{RECT_DESC + 31, RECT_SOURCE, 64, 64, 1, 1, 0, 0},
		{RECT_DESC - 4, RECT_SOURCE, 64, 64, 8, 1, 0, 0},
		{RECT_DESC - 32, RECT_SOURCE, 64, 64, 4, 2, 0, 0},
	}
	for rect, index in over {
		for opcode in ([?]u32{MOVER, FILLR, MOVEK}) {
			testing.expectf(t, expect_rect_trap(t, opcode, RECT_DESC, rect), "case %d op %02X", index, opcode)
		}
	}
	beside := [?]Rect{
		{RECT_DESC + 32, RECT_SOURCE, 64, 64, 16, 3, 0, 0},
		{RECT_DESC - 64, RECT_SOURCE, 64, 64, 64, 1, 0, 0},
	}
	for rect in beside {
		for opcode in ([?]u32{MOVER, FILLR, MOVEK}) {
			expect_rect_result(t, opcode, rect)
		}
	}
}

// A continuation marker left by other microcode, or by another descriptor, is not trusted: the
// operation validates and runs from its own descriptor.
@(test)
rect_stale_continuation_marker_is_ignored :: proc(t: ^testing.T) {
	MARKER :: 51
	A_WORDS :: 64 + 64 // the scalars and the stack buffer come before the A bank
	rect := Rect{RECT_TARGET + 1, RECT_SOURCE, 256, 64, 64, 8, 0, 0}
	for stale in ([?]u32{1, 23, 24, 0x40, RECT_DESC + 28, RECT_DESC + 20, 0xffffffff}) {
		for opcode in ([?]u32{MOVER, FILLR, MOVEK}) {
			system: Machine
			if !testing.expect(t, init(&system)) {
				return
			}
			defer destroy(&system)
			b := Builder{}
			lit(&b, RECT_DESC)
			address := builder_pc(&b)
			op(&b, Opcode_Name(opcode))
			op(&b, .HALT)
			image := finish(&b)
			defer delete(image)
			if !testing.expect(t, load_native(&system, image)) {
				return
			}
			// Stop on the operation's dispatch, after init, and plant the marker there.
			testing.expect(t, set_breakpoint(&system, address))
			_, hit := run_until(&system, 16_000)
			testing.expect_value(t, hit, Stop_Reason.Breakpoint)
			testing.expect(t, clear_breakpoint(&system, address))
			snapshot := make([]byte, snapshot_size(&system))
			defer delete(snapshot)
			testing.expect(t, save_snapshot(&system, snapshot))
			offset := SNAPSHOT_CPU_START + 8 * (A_WORDS + MARKER)
			endian.put_u64(snapshot[offset:offset + 8], .Little, u64(stale))
			if !testing.expect(t, restore_snapshot(&system, snapshot)) {
				return
			}
			testing.expect_value(t, cpu.cons32_cpu_read_scratch(system.cpu_state, .A, MARKER), stale)
			rect_patterns(system.ram)
			put_rect(system.ram, RECT_DESC, rect)
			result, reason := run_until(&system, 100_000)
			testing.expectf(t, reason == .Halted && result.state.native.tos == 0, "op %02X marker %08X",
			                opcode, stale)
			for y in u32(0)..<rect.rows {
				for x in u32(0)..<rect.width {
					d := rect.dst + y * rect.dst_stride + x
					s := rect.src + y * rect.src_stride + x
					want := system.ram[s]
					if opcode == FILLR {
						want = u8(rect.src)
					} else if opcode == MOVEK && want == 0 {
						continue
					}
					if system.ram[d] != want {
						testing.expectf(t, false, "op %02X marker %08X: byte %08X", opcode, stale, d)
						return
					}
				}
			}
		}
	}
}

// A source over the descriptor's 32 bytes traps too, so the copied bytes never depend on where
// the chunk ends, which rewrite words 0, 1, 5 and 6, fall.
@(test)
rect_source_over_the_descriptor_traps :: proc(t: ^testing.T) {
	over := [?]Rect{
		{RECT_TARGET, RECT_DESC + 8, 64, 64, 4, 1, 0, 0},
		{RECT_TARGET, RECT_DESC + 31, 64, 64, 1, 1, 0, 0},
		{RECT_TARGET, RECT_DESC - 4, 64, 64, 8, 1, 0, 0},
		{RECT_TARGET, RECT_DESC - 64, 64, 64, 4, 2, 0, 0},
	}
	for rect, index in over {
		for opcode in ([?]u32{MOVER, MOVEK}) {
			testing.expectf(t, expect_rect_trap(t, opcode, RECT_DESC, rect), "case %d op %02X", index, opcode)
		}
	}
	beside := [?]Rect{
		{RECT_TARGET, RECT_DESC + 32, 64, 64, 16, 3, 0, 0},
		{RECT_TARGET, RECT_DESC - 64, 64, 64, 64, 1, 0, 0},
	}
	for rect in beside {
		for opcode in ([?]u32{MOVER, MOVEK}) {
			expect_rect_result(t, opcode, rect)
		}
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
