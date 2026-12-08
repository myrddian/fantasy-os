/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package loop_cache_test

import "core:fmt"
import "cons32:native"
import "cons32:simulator/machine"

LOOP_SLOT :: 0xfffffffc // The first parameter occupies FP - 4.
LOOP_STEP :: 7

Loop_Points :: struct {
	backedge, header: u32,
}

// Match the induction update immediately before the branch back to the top. The cache build
// keeps the frame store, but emits a DUP after the update to preserve the result on stack.
loop_points :: proc(image: []byte, cached: bool) -> Loop_Points {
	code, version := native.unpack(image)
	check(version == native.VERSION_V6, "fixture is a packed v6 native image")
	previous: [4]native.Instruction
	points: Loop_Points
	for offset := 0; offset < len(code); {
		current, valid := native.decode_v6(code, offset)
		if valid != .Valid {
			previous = {}
			offset += native.SLOT_BYTES
			continue
		}
		if current.op == .JMP && current.operand < u32(offset) && update_before(previous, cached) {
			check(points.backedge == 0, "induction update anchor is unique")
			points = {u32(offset), current.operand}
		}
		for index in 0..<3 {
			previous[index] = previous[index + 1]
		}
		previous[3] = current
		offset += current.size
	}
	check(points.backedge != 0, "fixture contains the expected induction update")
	return points
}

update_before :: proc(previous: [4]native.Instruction, cached: bool) -> bool {
	if previous[3].op != .STL || previous[3].operand != LOOP_SLOT {
		return false
	}
	if cached {
		return previous[2].op == .DUP && previous[1].op == .ADD && previous[0].op == .LIT &&
			previous[0].operand == LOOP_STEP
	}
	return previous[2].op == .ADD && previous[1].op == .LIT && previous[1].operand == LOOP_STEP
}

observe_frame :: proc(system: ^machine.Machine, state: machine.State, value: u32, cached: bool) {
	frames := machine.frame_chain(system, 4)
	defer delete(frames)
	check(len(frames) >= 2 && frames[0].fp == state.a[12], "debugger sees the physical loop and caller frames")
	stored, ok := machine.peek_ram_word(system, frames[0].fp + LOOP_SLOT)
	check(ok && stored == value, "completed frame store is visible to the debugger")
	words := machine.read_data_stack(system, 2)
	defer delete(words)
	if cached {
		// A resumed context may still hold the spilled top word in RAM instead of on chip.
		top, present := machine.native_tos(system)
		check(len(words) == 1 && words[0] == value && present && top == value,
			fmt.tprintf("cache matches frame at %08x, expected %d, saw %v", state.native.ir_address, value, words))
		check(state.native.dsp + 4 == state.native.ds_base, "only one extra cache word is live")
	} else {
		check(len(words) == 0 && state.native.dsp == state.native.ds_base, "default loop has no live cache")
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
