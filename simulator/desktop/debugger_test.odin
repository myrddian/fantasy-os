/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package desktop

import "core:testing"
import "cons32:simulator/debugview"
import "cons32:simulator/machine"

// The run loop's frame with the debugger open (main.odin, advance_frame): why a running machine
// stopped goes to the command row, and a frame that only uses its budget says nothing.

@(test)
a_stop_while_running_is_reported :: proc(t: ^testing.T) {
	system: machine.Machine
	if !testing.expect(t, machine.init(&system)) {
		return
	}
	defer machine.destroy(&system)
	if !load_image(&system, "build/debugview/calls.c32n") {
		testing.fail_now(t, "build/debugview/calls.c32n did not load")
	}
	d: Debugger
	open_fake_debugger(&d, &system)
	defer debugger_destroy(&d)
	defer free_all(context.temp_allocator)
	remaining: u32

	testing.expect(t, debugview.set_breakpoint(&d.view, 0x06))
	_, ok := advance_frame(&system, &d, &remaining)
	testing.expect(t, ok)
	testing.expect(t, d.view.paused, "the breakpoint paused the machine")
	testing.expect_value(t, result_text(&d), "breakpoint at 00000006")

	// Paused, a frame runs nothing and leaves the result. Over a CALL, the frame reaches the
	// target and says so.
	d.ui.cmd.result_length = 0
	advance_frame(&system, &d, &remaining)
	testing.expect_value(t, result_text(&d), "")
	testing.expect(t, debugview.clear_breakpoint(&d.view, 0x06))
	if !testing.expect_value(t, debugview.step(&d.view, 4), debugview.Stop.None) ||
	   !testing.expect_value(t, machine.inspect(&system).native.ir_address, 0x0E) {
		return
	}
	testing.expect_value(t, debugview.step_over(&d.view), debugview.Stop.Running)
	advance_frame(&system, &d, &remaining)
	testing.expect_value(t, result_text(&d), "reached, PC 00000010")

	// Running on, the machine halts.
	debugview.resume(&d.view)
	_, ok = advance_frame(&system, &d, &remaining)
	testing.expect(t, ok)
	testing.expect_value(t, result_text(&d), "halted at 00000004")
}

@(private = "file")
result_text :: proc(d: ^Debugger) -> string {
	return string(d.ui.cmd.result[:d.ui.cmd.result_length])
}

@(test)
closing_the_debug_window_keeps_an_attach_pause :: proc(t: ^testing.T) {
	system: machine.Machine
	if !testing.expect(t, machine.init(&system)) {
		return
	}
	defer machine.destroy(&system)
	if !load_image(&system, "build/debugview/calls.c32n") {
		testing.fail_now(t, "build/debugview/calls.c32n did not load")
	}

	d: Debugger
	debugger_init(&d, true)
	defer debugger_destroy(&d)
	d.attach = true
	d.view = debugview.make_view(&system)
	d.open = true
	debugview.pause(&d.view)
	clock := machine.inspect(&system).clocks
	debugger_close(&d)

	testing.expect(t, debugger_paused(&d))
	remaining: u32
	advance_frame(&system, &d, &remaining)
	testing.expect_value(t, machine.inspect(&system).clocks, clock)
	testing.expect(t, debugview.set_breakpoint(&d.view, 0x06))
	debugview.resume(&d.view)
	advance_frame(&system, &d, &remaining)
	testing.expect(t, debugger_paused(&d))
	testing.expect_value(t, machine.inspect(&system).native.ir_address, u32(0x06))
}

@(test)
debugger_samples_within_frames_and_preserves_their_end :: proc(t: ^testing.T) {
	system: machine.Machine
	if !testing.expect(t, machine.init(&system)) {
		return
	}
	defer machine.destroy(&system)
	if !load_image(&system, "build/debugview/wait.c32n") {
		testing.fail_now(t, "the input wait loop did not load")
	}
	d: Debugger
	open_fake_debugger(&d, &system)
	defer debugger_destroy(&d)
	defer free_all(context.temp_allocator)
	remaining: u32
	first, varied := u64(0), false
	for frame in 0..<12 {
		begin := machine.clock_count(&system)
		end := begin + u64(machine.clocks_to_vblank(&system))
		halted := debugger_inspection_point(&d, &system)
		sample := machine.clock_count(&system)
		testing.expect(t, !halted && begin < sample && sample < end)
		if frame == 0 {
			first = sample - begin
		} else if sample - begin != first {
			varied = true
		}
		_, ok := advance_frame(&system, &d, &remaining)
		testing.expect(t, ok && machine.clock_count(&system) == end)
	}
	testing.expect(t, varied)

	testing.expect(t, debugview.set_breakpoint(&d.view, 0x0A))
	debugger_inspection_point(&d, &system)
	testing.expect(t, d.view.paused && machine.inspect(&system).native.ir_address == 0x0A)
	clock := machine.clock_count(&system)
	debugger_inspection_point(&d, &system)
	testing.expect_value(t, machine.clock_count(&system), clock)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
