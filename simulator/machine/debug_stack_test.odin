/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:testing"
import cpu "cons32:simulator/bindings"

// Stack, frame chain and trap frame reads of the debugger (debug_stack.odin, debug_trap.odin).

@(test)
data_stack_spilled_and_on_chip :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	// 70 entries exceed the 64-entry buffer, so the deepest ones live in RAM.
	b: Builder
	for value in 0..<u32(70) {
		lit(&b, value + 100)
	}
	op(&b, .HALT)
	load_packed(t, &system, &b)
	testing.expect(t, set_breakpoint(&system, 70 * 6))
	_, reason := run_until(&system, 100_000)
	testing.expect_value(t, reason, Stop_Reason.Breakpoint)
	testing.expect(t, inspect(&system).native.buffered < 70)

	stack := read_data_stack(&system, 1000)
	defer delete(stack)
	if testing.expect_value(t, len(stack), 70) {
		for entry, index in stack {
			testing.expect_value(t, entry, 169 - u32(index))
		}
	}
	few := read_data_stack(&system, 3)
	defer delete(few)
	testing.expect(t, len(few) == 3 && few[0] == 169 && few[2] == 167)

	// A short stack lies wholly on chip, and an empty one has no entries.
	small: Builder
	lit(&small, 9)
	lit(&small, 8)
	op(&small, .HALT)
	load_packed(t, &system, &small)
	run_until(&system, 1000)
	little := read_data_stack(&system, 256)
	defer delete(little)
	testing.expect(t, len(little) == 2 && little[0] == 8 && little[1] == 9)
	empty := read_data_stack(&system, 0)
	testing.expect_value(t, len(empty), 0)
}

@(test)
frame_chain_walks_saved_fp :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	branch(&b, .CALL, "f")
	op(&b, .HALT)
	mark(&b, "f")
	with(&b, .ENTER, 8)
	branch(&b, .CALL, "g")
	op(&b, .LEAVE, .RET)
	mark(&b, "g")
	with(&b, .ENTER, 4)
	op(&b, .LEAVE, .RET)
	load_packed(t, &system, &b)

	initial := frame_chain(&system, 64) // FP starts at RS_BASE
	defer delete(initial)
	testing.expect_value(t, len(initial), 0)
	testing.expect(t, set_breakpoint(&system, 30))
	_, reason := run_until(&system, 10_000)
	testing.expect_value(t, reason, Stop_Reason.Breakpoint)

	// RS_BASE is 01000000. CALL f pushes 00FFFFFC, f's ENTER pushes the old FP at 00FFFFF8, the
	// frame of g follows below the call to g (00FFFFEC) at 00FFFFE8.
	frames := frame_chain(&system, 64)
	defer delete(frames)
	if testing.expect_value(t, len(frames), 2) {
		testing.expect_value(t, frames[0], Call_Frame{0x00FFFFE8, 20})
		testing.expect_value(t, frames[1], Call_Frame{0x00FFFFF8, 6})
	}
	one := frame_chain(&system, 1)
	defer delete(one)
	testing.expect_value(t, len(one), 1)
}

@(test)
trap_frame_decodes_while_delivered :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	_, before := read_trap_frame(&system)
	testing.expect(t, !before)

	b: Builder
	install(&b)
	mark(&b, "trap")
	op(&b, .DROP) // empty stack: reason 1
	halting_handler(&b)
	pc := b.labels["trap"]
	state := run_native(t, &system, finish(&b), 20_000_000)
	testing.expect_value(t, state.phase, cpu.Phase.Halted)

	frame, ok := read_trap_frame(&system)
	if testing.expect(t, ok) {
		testing.expect_value(t, frame, Trap_Frame{1, 1, pc, pc + 2, 0x00F00000, 0x01000000, 0x01000000,
			0x00E00000, 0x00F00000, 0x00F00000, 0x01000000, 0, 0, nil})
	}

	// The kernel frees the frame by writing 0 at offset 0.
	testing.expect_value(t, write_memory(&system, FRAME, {0}, 4), Debug_Error.None)
	_, freed := read_trap_frame(&system)
	testing.expect(t, !freed)
}

// A function without a frame (ADR 0034) still leaves its return address on the return stack:
// main calls f, which has no frame and calls g, whose frame is the only one FP names.
@(test)
call_chain_finds_frameless_callers :: proc(t: ^testing.T) {
	system: Machine
	if !testing.expect(t, init(&system)) {
		return
	}
	defer destroy(&system)

	b: Builder
	branch(&b, .CALL, "f")
	op(&b, .HALT)
	mark(&b, "f")
	branch(&b, .CALL, "g")
	op(&b, .RET)
	mark(&b, "g")
	leave := b.labels["g"] + 6 // after the long ENTER
	with(&b, .ENTER, 4)
	op(&b, .LEAVE, .RET)
	load_packed(t, &system, &b)

	testing.expect(t, set_breakpoint(&system, leave))
	_, reason := run_until(&system, 10_000)
	testing.expect_value(t, reason, Stop_Reason.Breakpoint)

	// The long CALL f pushes 6 at 00FFFFFC, CALL g pushes 14 at 00FFFFF8, and g's ENTER saves FP
	// at 00FFFFF4.
	chain := call_chain(&system, 64)
	defer delete(chain)
	if testing.expect_value(t, len(chain), 2) {
		testing.expect_value(t, chain[0], Call_Frame{0x00FFFFF4, 14})
		testing.expect_value(t, chain[1], Call_Frame{0, 6})
	}
	frames := frame_chain(&system, 64)
	defer delete(frames)
	testing.expect_value(t, len(frames), 1) // the FP chain alone misses f's caller
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
