/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugview

import "core:testing"
import "cons32:simulator/machine"

PACKED_CALLS :: [?]byte{
	'C', '3', '2', 'N', 6, 0, 0, 0,
	0x01, 3, // 0: LIT.short 3
	0xFE, 0x10, 0x0A, 0, 0, 0, // 2: CALL.long 0x0A
	0x00, 0, // 8: HALT
	0x11, 0, // A: RET
	0xFF, 0xFF, // C: raw illegal slot
}

@(test)
code_marks_the_pc_breakpoints_and_data :: proc(t: ^testing.T) {
	system: machine.Machine
	if !testing.expect(t, machine.init(&system)) {
		return
	}
	defer machine.destroy(&system)
	image := PACKED_CALLS
	if !testing.expect(t, machine.load_native(&system, image[:])) {
		return
	}
	v := make_view(&system)
	defer destroy(&v)
	defer free_all(context.temp_allocator)

	testing.expect_value(t, step(&v, 2), Stop.None)
	testing.expect(t, set_breakpoint(&v, 0x0A))
	testing.expect(t, !set_breakpoint(&v, 0x0B))
	lines := code(&v, 0, 5)
	expected := [?]struct {
		address: u32,
		text: string,
	}{
		{0x00, "LIT.short 0x00000003"},
		{0x02, "CALL.long 0x0000000A"},
		{0x08, "HALT"},
		{0x0A, "RET"},
		{0x0C, ".half 0xFFFF"},
	}
	if !testing.expect_value(t, len(lines), len(expected)) {
		return
	}
	for line, index in lines {
		testing.expect_value(t, line.address, expected[index].address)
		testing.expect_value(t, line.text, expected[index].text)
		testing.expect_value(t, line.symbol, "")
		testing.expect_value(t, line.current, line.address == 2)
		testing.expect_value(t, line.breakpoint, line.address == 0x0A)
	}
	testing.expect(t, len(lines[1].slots) == 3 && lines[1].slots[0] == 0x10FE && lines[1].slots[1] == 0x0A)
	testing.expect(t, len(lines[2].slots) == 1 && lines[2].slots[0] == 0)
	testing.expect(t, !lines[4].instruction.valid && lines[4].slots[0] == 0xFFFF)
	testing.expect_value(t, over(&v), Stop.Breakpoint)
	testing.expect_value(t, pc(&v), 0x0A)
}

@(test)
code_at_the_edges_of_ram :: proc(t: ^testing.T) {
	system: machine.Machine
	if !testing.expect(t, machine.init(&system)) {
		return
	}
	defer machine.destroy(&system)
	image := PACKED_CALLS
	if !testing.expect(t, machine.load_native(&system, image[:])) {
		return
	}
	v := make_view(&system)
	defer destroy(&v)
	defer free_all(context.temp_allocator)

	testing.expect_value(t, code(&v, 3, 1)[0].address, 2)
	end := u32(len(system.ram))
	testing.expect_value(t, write_word(&v, end - 4, 0x01FE0000), machine.Debug_Error.None)
	lines := code(&v, end - 4, 4)
	if testing.expect_value(t, len(lines), 2) {
		testing.expect_value(t, lines[0].text, "HALT")
		testing.expect_value(t, lines[1].text, ".half 0x01FE")
	}
	testing.expect_value(t, len(code(&v, end, 4)), 0)
	testing.expect_value(t, len(code(&v, 0xF0000000, 4)), 0)
	testing.expect_value(t, len(code(&v, 0, 0)), 0)
}

@(test)
step_over_admitted_length_at_both_halves :: proc(t: ^testing.T) {
	short_calls := [?]byte{
		'C', '3', '2', 'N', 6, 0, 0, 0, 0x01, 3,
		0x10, 1, // 2: CALL.short 6
		0x00, 0, 0x11, 0,
	}
	long_calls := PACKED_CALLS
	images := [?][]byte{long_calls[:], short_calls[:]}
	for image, index in images {
		system: machine.Machine
		if !testing.expect(t, machine.init(&system)) {
			return
		}
		defer machine.destroy(&system)
		if !testing.expect(t, machine.load_native(&system, image)) {
			return
		}
		v := make_view(&system)
		defer destroy(&v)
		testing.expect_value(t, to(&v, 2), Stop.None)
		testing.expect_value(t, over(&v), Stop.None)
		testing.expect_value(t, pc(&v), u32(8 if index == 0 else 4))
	}
}

@(test)
step_over_stops_at_an_upper_slot_trap_handler :: proc(t: ^testing.T) {
	image := [?]byte{
		'C', '3', '2', 'N', 6, 0, 0, 0,
		0xFE, 0x01, 0, 0x40, 0, 0, // 0: LIT.long frame 0x4000
		0x01, 18, // 6: LIT.short handler
		0x3C, 0, // 8: SETTVEC
		0x10, 1, // 10: CALL.short 14
		0x00, 0, // 12: HALT
		0x03, 0, // 14: DROP with an empty stack
		0x11, 0, // 16: RET
		0x00, 0, // 18: handler HALT
	}
	system: machine.Machine
	if !testing.expect(t, machine.init(&system)) {
		return
	}
	defer machine.destroy(&system)
	if !testing.expect(t, machine.load_native(&system, image[:])) {
		return
	}
	v := make_view(&system)
	defer destroy(&v)
	testing.expect_value(t, to(&v, 10), Stop.None)
	testing.expect_value(t, trap_handler(&v), 18)
	testing.expect_value(t, over(&v), Stop.Trapped)
	testing.expect_value(t, pc(&v), 18)
	state := cpu(&v)
	testing.expect(t, state.in_trap)
	testing.expect_value(t, state.frame.reason, 1)
	testing.expect_value(t, state.frame.pc, 14)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
