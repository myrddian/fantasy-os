/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugview

import "core:os"
import "core:slice"
import "core:testing"
import "cons32:simulator/machine"

// CPU, memory and stack reads (state.odin) on the calls fixture.

@(test)
memory_edits_follow_the_ram_rules :: proc(t: ^testing.T) {
	system: machine.Machine
	if !open_image(t, &system, fixture("calls")) {
		return
	}
	defer machine.destroy(&system)
	v := make_view(&system)
	defer destroy(&v)

	testing.expect_value(t, write_word(&v, 0x00FFFFFC, 0xCAFEF00D), machine.Debug_Error.None)
	words, error := memory(&v, 0x00FFFFF8, 2)
	testing.expect_value(t, error, machine.Debug_Error.None)
	testing.expect(t, len(words) == 2 && words[0] == 0 && words[1] == 0xCAFEF00D)
	delete(words)

	ram := slice.clone(system.ram)
	defer delete(ram)
	devices := slice.clone(system.devices)
	defer delete(devices)
	before := machine.inspect(&system)
	refused := [?]struct {
		address: u32,
		error:   machine.Debug_Error,
	}{
		{0x01000000, .Out_Of_Range},
		{0x00000002, .Misaligned},
		{0xF0000000, .Out_Of_Range},
	}
	for edit in refused {
		testing.expect_value(t, write_word(&v, edit.address, 0x12345678), edit.error)
		values, read_error := memory(&v, edit.address, 1)
		testing.expect_value(t, read_error, edit.error)
		testing.expect(t, values == nil)
	}
	_, past_end := memory(&v, 0x00FFFFFC, 2)
	testing.expect_value(t, past_end, machine.Debug_Error.Out_Of_Range)
	testing.expect(t, slice.equal(ram, system.ram))
	testing.expect(t, slice.equal(devices, system.devices))
	testing.expect(t, before == machine.inspect(&system))
}

@(test)
cpu_and_stacks_on_a_bare_image :: proc(t: ^testing.T) {
	system: machine.Machine
	if !open_image(t, &system, fixture("calls")) {
		return
	}
	defer machine.destroy(&system)
	v := make_view(&system)
	defer destroy(&v)
	defer free_all(context.temp_allocator)

	// At the deepest RET the counter has reached 0 and the outer CALL plus three inner ones are
	// on the return stack. No ENTER ran, so FP is still RS_BASE and there are no frames, but the
	// return-stack scan finds all four return addresses.
	testing.expect_value(t, to(&v, 0x10), Stop.None)
	state := cpu(&v)
	testing.expect(t, state.state.native.mode)
	testing.expect_value(t, state.fp, state.state.native.rs_base)
	testing.expect_value(t, state.state.native.rsp, state.state.native.rs_base - 16)
	testing.expect(t, !state.state.native.ie)
	testing.expect(t, !state.in_trap)
	stack := data_stack(&v)
	testing.expect(t, len(stack) == 1 && stack[0].value == 0 && stack[0].symbol == "")
	frames := backtrace(&v)
	if testing.expect_value(t, len(frames), 4) {
		testing.expect_value(t, frames[0].frame, machine.Call_Frame{0, 0x10})
		testing.expect_value(t, frames[3].frame, machine.Call_Frame{0, 0x04})
	}
}

@(test)
brief_zero_set :: proc(t: ^testing.T) {
	system: machine.Machine
	if !testing.expect(t, machine.init(&system, config = machine.V2_MIN_CONFIG)) {
		return
	}
	defer machine.destroy(&system)
	v := make_view(&system)
	defer destroy(&v)
	defer free_all(context.temp_allocator)

	brief, ok := gfx_timeline_brief(&v)
	testing.expect(t, ok)
	testing.expect_value(t, brief.summary.cost, 4161)
	_, has_now := brief.now.?
	testing.expect(t, !has_now)
	testing.expect_value(t, brief.top_count, 1)
	testing.expect_value(t, brief.summary.events, 4)
}

@(test)
brief_v1_refused :: proc(t: ^testing.T) {
	system: machine.Machine
	if !open_image(t, &system, fixture("calls")) {
		return
	}
	defer machine.destroy(&system)
	v := make_view(&system)
	defer destroy(&v)
	defer free_all(context.temp_allocator)
	_, ok := gfx_timeline_brief(&v)
	testing.expect(t, !ok)
}

@(test)
brief_running_fill :: proc(t: ^testing.T) {
	system: machine.Machine
	if !testing.expect(t, machine.init(&system, config = machine.V2_MIN_CONFIG)) {
		return
	}
	defer machine.destroy(&system)
	data, error := os.read_entire_file("build/graphics-v2-fill.c32n", context.temp_allocator)
	if !testing.expect(t, error == nil) || !testing.expect(t, machine.load_native(&system, data)) {
		return
	}
	v := make_view(&system)
	defer destroy(&v)
	defer free_all(context.temp_allocator)

	for _ in 0 ..< 600_000 {
		state, _ := machine.inspect_gfx2(&system)
		if state.frame_state == 1 && state.frame_remaining <= 4262 - 100 {
			break
		}
		machine.run_clocks(&system, 1)
	}
	state, _ := machine.inspect_gfx2(&system)
	if !testing.expect_value(t, state.frame_remaining, 4262 - 100) {
		return
	}
	brief, ok := gfx_timeline_brief(&v)
	testing.expect(t, ok)
	event, has_now := brief.now.?
	testing.expect(t, has_now)
	testing.expect_value(t, brief.now_ordinal, 1)
	testing.expect_value(t, event.start, 64)
	cursor, _ := brief.summary.cursor.?
	testing.expect_value(t, cursor, 100)
	testing.expect_value(t, brief.top_count, 2)
	testing.expect_value(t, brief.top[0].duration, 97)
	testing.expect_value(t, brief.top_ordinal[0], 1)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
