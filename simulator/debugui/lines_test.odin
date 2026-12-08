/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import "core:fmt"
import "core:strings"
import "core:testing"
import "cons32:simulator/debugview"
import "cons32:simulator/machine"

// The who line, the documentation line and the command line's typing (lines.odin, input.odin).

@(test)
who_line_in_every_run_state_without_a_kernel :: proc(t: ^testing.T) {
	system: machine.Machine
	if !open_image(t, &system, fixture("calls")) {
		return
	}
	defer machine.destroy(&system)
	v := debugview.make_view(&system)
	defer debugview.destroy(&v)
	defer free_all(context.temp_allocator)
	ui := new(Ui)
	defer free(ui)
	ui_init(ui)
	refresh_lines(ui, &v)
	testing.expectf(t, strings.has_suffix(ui.who_line, "  - fps"), "unmeasured rate: %q", ui.who_line)
	set_fps(ui, 60)
	ui.host_max_cpu_mhz = 24.5

	refresh_lines(ui, &v)
	expect_prefix(t, ui.who_line, "RUN  clock 0  PC 00000000")
	expect_contains(t, ui.who_line, "60 fps  HOST_MAX_CPU 24.50 MHz")
	testing.expect(t, !strings.contains(ui.who_line, "task"), "no kernel, no task")

	debugview.pause(&v)
	refresh_lines(ui, &v)
	expect_prefix(t, ui.who_line, "PAUSED")

	for machine.inspect(&system).native.ir_address != 2 {
		execute(&v, ui, "step") // to the CALL
	}
	execute(&v, ui, "over")
	refresh_lines(ui, &v)
	expect_prefix(t, ui.who_line, "RUN (over)  clock")
	debugview.pause(&v)
	execute(&v, ui, "go 0x10")
	refresh_lines(ui, &v)
	expect_prefix(t, ui.who_line, "RUN (to)  clock")

	debugview.pause(&v)
	debugview.resume(&v)
	testing.expect_value(t, debugview.advance(&v, 100_000), debugview.Stop.Halted)
	refresh_lines(ui, &v)
	expect_prefix(t, ui.who_line, "HALTED  clock")
}

@(test)
who_line_faulted_and_with_a_kernel :: proc(t: ^testing.T) {
	system: machine.Machine
	if !open_image(t, &system, fixture("trap")) {
		return
	}
	v := debugview.make_view(&system)
	ui := new(Ui)
	ui_init(ui)
	debugview.step(&v, 1)
	testing.expect_value(t, debugview.step_over(&v), debugview.Stop.Running)
	testing.expect_value(t, debugview.advance(&v, 10_000), debugview.Stop.Faulted)
	refresh_lines(ui, &v)
	expect_prefix(t, ui.who_line, "FAULTED  clock")
	debugview.destroy(&v)
	machine.destroy(&system)
	free(ui)

	if !open_image(t, &system, "build/kernel.c32n", with_disk = true) {
		return
	}
	defer machine.destroy(&system)
	v = debugview.make_view(&system)
	defer debugview.destroy(&v)
	defer free_all(context.temp_allocator)
	ui = new(Ui)
	defer free(ui)
	ui_init(ui)
	debugview.advance(&v, BOOT_CLOCKS)
	debugview.pause(&v)
	refresh_lines(ui, &v)
	expect_prefix(t, ui.who_line, "PAUSED  clock")
	expect_contains(t, ui.who_line, "  task ")
	expect_contains(t, ui.who_line, "  PC ")
	task := debugview.kernel(&v).info.current_task
	expect_contains(t, ui.who_line, fmt.tprintf("task %d ", task))
	// The PC's place follows it. At BOOT_CLOCKS the PC is the same on every run: in the idle
	// loop, boot.c's static boot, the first code of the kernel's text, where no export lies below
	// it, so the place is empty there.
	pc := debugview.cpu(&v).state.native.ir_address
	place := debugview.resolve(&v, pc)
	expect_contains(t, ui.who_line, fmt.tprintf("PC %08X %s ", pc, place))
	// Symbol resolution itself is checked against a known export: its address and a few bytes in
	// resolve to its name and the offset.
	run_task, found := debugview.lookup(&v, "TaskRun")
	testing.expect(t, found)
	testing.expect_value(t, debugview.resolve(&v, run_task), "TaskRun+0")
	testing.expect_value(t, debugview.resolve(&v, run_task + 4), "TaskRun+4")
}

@(test)
documentation_line_follows_the_pointer :: proc(t: ^testing.T) {
	ui := new(Ui)
	defer free(ui)
	ui_init(ui)
	system: machine.Machine
	if !open_image(t, &system, fixture("calls")) {
		return
	}
	defer machine.destroy(&system)
	v := debugview.make_view(&system)
	defer debugview.destroy(&v)
	defer free_all(context.temp_allocator)

	refresh_lines(ui, &v)
	testing.expect_value(t, ui.doc_line, DEFAULT_DOC_LINE)

	set_hover(ui, .Disassembly_Line, 0x06)
	refresh_lines(ui, &v)
	expect_prefix(t, ui.doc_line, "00000006  L toggle breakpoint   M run to here   R menu")
	expect_contains(t, ui.doc_line, "Run to here, Toggle breakpoint, Show in memory")

	set_hover(ui, .Memory_Word, 0x1000)
	refresh_lines(ui, &v)
	testing.expect_value(t, ui.doc_line, "00001000  M open this address in Memory")
	set_hover(ui, .Stack_Word, 0x3FFF00)
	refresh_lines(ui, &v)
	testing.expect_value(t, ui.doc_line, "003FFF00  M open this address in Memory")

	// Empty space shows the default mouse help, and the result stays in the command row.
	set_hover(ui, .None, 0)
	ui.cmd.result_length = copy(ui.cmd.result[:], "breakpoint set at 00000006")
	refresh_lines(ui, &v)
	testing.expect_value(t, ui.doc_line, DEFAULT_DOC_LINE)
	testing.expect_value(t, ui.cmd_line, "breakpoint set at 00000006")
	set_hover(ui, .Memory_Word, 0x1000) // a pointer over a pane does not hide the result
	refresh_lines(ui, &v)
	testing.expect_value(t, ui.cmd_line, "breakpoint set at 00000006")
}

@(private = "file")
type_text :: proc(ui: ^Ui, v: ^debugview.Debug_View, text: string, keys := bit_set[Key]{}) {
	procs := Pane_Procs{view = v}
	rec: Recorder
	defer recorder_destroy(&rec)
	ui_frame(ui, Input{text = text, keys = keys}, 1600, 1000, procs, recorder_draw(&rec))
}

@(test)
typing_and_repeated_keys_reach_only_the_command_line :: proc(t: ^testing.T) {
	system: machine.Machine
	if !open_image(t, &system, fixture("calls")) {
		return
	}
	defer machine.destroy(&system)
	v := debugview.make_view(&system)
	defer debugview.destroy(&v)
	defer free_all(context.temp_allocator)
	ui := new(Ui)
	defer free(ui)
	ui_init(ui)

	type_text(ui, &v, "br")
	type_text(ui, &v, "ea") // a held key repeats as text, frame after frame
	type_text(ui, &v, "kk")
	testing.expect_value(t, string(ui.cmd.text[:ui.cmd.length]), "breakk")
	testing.expect_value(t, ui.cmd_line, "> breakk")
	type_text(ui, &v, "\b\b") // repeated Backspace arrives as text
	testing.expect_value(t, string(ui.cmd.text[:ui.cmd.length]), "brea")
	type_text(ui, &v, "", {.Backspace}) // and the key's own press edge works too
	type_text(ui, &v, "", {.Backspace}) // still held: no new edge
	testing.expect_value(t, string(ui.cmd.text[:ui.cmd.length]), "bre")
	type_text(ui, &v, "ak 06")
	type_text(ui, &v, "", {.Return})
	testing.expect_value(t, ui.cmd.length, 0)
	testing.expect_value(t, ui.cmd_line, "breakpoint set at 00000006")
	testing.expect(t, debugview.has_breakpoint(&v, 0x06))
	type_text(ui, &v, "x") // the next input clears the result
	testing.expect_value(t, ui.cmd_line, "> x")

	// Nothing else is touched, and an inactive command line ignores typing.
	set_command_active(ui, false)
	type_text(ui, &v, "yy")
	testing.expect_value(t, string(ui.cmd.text[:ui.cmd.length]), "x")
	testing.expect_value(t, machine.inspect(&system).clocks, 0)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
