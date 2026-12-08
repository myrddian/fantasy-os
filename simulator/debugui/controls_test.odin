/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import "core:testing"
import "cons32:simulator/debugview"
import "cons32:simulator/machine"

// The command row's word buttons (controls.odin) and the stop reports (command.odin, report_stop).

@(test)
buttons_sit_at_the_right_end_of_the_command_row :: proc(t: ^testing.T) {
	for w in ([]int{640, 1600, 4000}) {
		buttons, text_w := controls_layout(w, 1000)
		testing.expectf(t, text_w / CELL_W >= CONTROLS_MIN_TEXT, "%d px keeps %d text cells", w, text_w / CELL_W)
		last := text_w
		for c in Control {
			r := buttons[c]
			// The border is drawn a pixel outside the rectangle and stays on the command row.
			testing.expect(t, r.x - 1 >= last && r.y - 1 == 1000 - BOTTOM_H && r.h + 2 == CELL_H)
			testing.expect(t, r.w >= len(control_label(c)) * CELL_W)
			last = r.x + r.w + 1
		}
		testing.expect_value(t, last, w)
	}
	// Too narrow to keep the text usable: no buttons, and the row is all text.
	buttons, text_w := controls_layout(300, 400)
	testing.expect_value(t, text_w, 300)
	testing.expect_value(t, buttons[.Run], Rect{})
}

// The centre of a button in the bench's 1600 x 1000 window.
@(private = "file")
button_point :: proc(c: Control) -> (x, y: int) {
	buttons, _ := controls_layout(1600, 1000)
	r := buttons[c]
	return r.x + r.w / 2, r.y + r.h / 2
}

@(private = "file")
label_inverse :: proc(b: ^Bench, label: string) -> (inverse, found: bool) {
	for op in b.rec.ops {
		if op.kind == .Text && op.s == label {
			return op.flag, true
		}
	}
	return false, false
}

@(test)
each_button_runs_its_command :: proc(t: ^testing.T) {
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, fixture("calls")) {
		return
	}
	bench_frame(&b)
	for c in Control {
		_, found := label_inverse(&b, control_label(c))
		testing.expectf(t, found, "the %v button is drawn", c)
	}

	// A pressed button is inverse while it is held, and plain again when released.
	x, y := button_point(.Pause)
	bench_frame(&b, {mouse_x = x, mouse_y = y})
	bench_frame(&b, {mouse_x = x, mouse_y = y})
	inverse, _ := label_inverse(&b, "Pause")
	testing.expect(t, !inverse, "a resting pointer leaves the button plain")
	bench_frame(&b, {mouse_x = x, mouse_y = y, buttons = {.Left}})
	inverse, _ = label_inverse(&b, "Pause")
	testing.expect(t, inverse, "a pressed button is inverse")
	testing.expect(t, b.view.paused, "Pause pauses")
	expect_prefix(t, b.ui.cmd_line, "paused at 00000000")
	bench_frame(&b, {mouse_x = x, mouse_y = y})
	inverse, _ = label_inverse(&b, "Pause")
	testing.expect(t, !inverse, "released, it is plain again")

	x, y = button_point(.Step)
	bench_click(&b, x, y, .Left)
	testing.expect_value(t, machine.inspect(&b.system).native.ir_address, 0x02)
	expect_prefix(t, b.ui.cmd_line, "stepped 1, PC 00000002")
	x, y = button_point(.Over)
	bench_click(&b, x, y, .Left)
	testing.expect(t, debugview.pending(&b.view), "Over steps over the CALL")
	testing.expect_value(t, b.ui.cmd_line, "stepping over")
	debugview.pause(&b.view)
	x, y = button_point(.Run)
	bench_click(&b, x, y, .Left)
	testing.expect(t, !b.view.paused, "Run runs")
	testing.expect_value(t, b.ui.cmd_line, "running")
	debugview.pause(&b.view)
}

@(test)
to_runs_to_the_selected_line :: proc(t: ^testing.T) {
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, fixture("calls")) {
		return
	}
	debugview.pause(&b.view)
	bench_frame(&b)
	x, y := button_point(.To)
	bench_click(&b, x, y, .Left)
	testing.expect_value(t, b.ui.cmd_line, "select a line first")
	testing.expect(t, !debugview.pending(&b.view))

	// A right click selects a line without changing its breakpoint. The menu it opens is closed by
	// the next click outside it.
	lx, ly := cell_point(&b, .Disassembly, 8, 4) // the RET at 00000010
	bench_click(&b, lx, ly, .Right)
	testing.expect(t, b.ui.code.has_selection && b.ui.code.selected == 0x10)
	expect_prefix(t, pane_text(&b, .Disassembly)[8], " >00000010")
	testing.expect(t, !debugview.has_breakpoint(&b.view, 0x10))
	bench_click(&b, x, y, .Left)
	testing.expect(t, debugview.pending(&b.view), "To runs to the line")
	testing.expect_value(t, b.ui.cmd_line, "running to 00000010")
	testing.expect_value(t, debugview.advance(&b.view, 100_000), debugview.Stop.None)
	testing.expect_value(t, machine.inspect(&b.system).native.ir_address, 0x10)
}

@(test)
every_stop_is_reported :: proc(t: ^testing.T) {
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, fixture("calls")) {
		return
	}
	debugview.pause(&b.view)
	for stop in debugview.Stop {
		want := ""
		switch stop {
		case .None:
			want = "reached, PC 00000000"
		case .Breakpoint:
			want = "breakpoint at 00000000"
		case .Halted:
			want = "halted at 00000000"
		case .Faulted:
			want = "faulted at 00000000"
		case .Trapped:
			want = "trap delivered, handler at 00000000"
		case .Paused:
			want = "paused"
		case .Budget:
			want = "no dispatch edge reached, PC 00000000"
		case .Invalid:
			want = "invalid: that address can never be dispatched (misaligned or outside RAM)"
		case .Running:
			want = "running"
		}
		report_stop(b.ui, &b.view, stop)
		bench_frame(&b)
		testing.expect_value(t, b.ui.cmd_line, want)
	}

	// A real stop: advance reaches a breakpoint while the machine runs.
	execute(&b.view, b.ui, "break 06")
	debugview.resume(&b.view)
	stop := debugview.advance(&b.view, 100_000)
	testing.expect_value(t, stop, debugview.Stop.Breakpoint)
	report_stop(b.ui, &b.view, stop)
	bench_frame(&b)
	testing.expect_value(t, b.ui.cmd_line, "breakpoint at 00000006")
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
