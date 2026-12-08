/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import "core:fmt"
import "cons32:simulator/debugview"
import mu "vendor:microui"

// The word buttons at the right end of the command row (docs/adr/0014-host-debugger.md,
// "Controls"): Run, Pause, Step, Over and To. Each is a bordered microui button in the monochrome
// style of frame.odin, so a pressed button is filled black and its label drawn inverse. A button
// runs the command line's command of the same name through execute, so its result lands in the
// command row as a typed command's does. To runs to the Disassembly pane's selected line, the one
// a left or right click last marked (Code_Pane.selected).
//
// The buttons live in one microui window pinned over their part of the row, so they never move
// or overlap a pane. A window too narrow to keep CONTROLS_MIN_TEXT cells of command text has no
// buttons, and the whole row is text.

Control :: enum {
	Run,
	Pause,
	Step,
	Over,
	To,
}

CONTROLS_WINDOW :: "Controls"
CONTROL_GAP :: CELL_W / 2 // between two buttons
CONTROLS_MIN_TEXT :: 40 // command row cells kept for the text

control_label :: proc(c: Control) -> string {
	labels := [Control]string {
		.Run   = "Run",
		.Pause = "Pause",
		.Step  = "Step",
		.Over  = "Over",
		.To    = "To",
	}
	return labels[c]
}

// The buttons' rectangles in a w x h window and the width the command row keeps for its text.
// A button is its label with a cell either side, inset a pixel from the row on every side so its
// border, drawn just outside the rectangle, stays on the row. Without room every rectangle is
// empty and the text has the whole row.
controls_layout :: proc(w, h: int) -> (buttons: [Control]Rect, text_w: int) {
	span := 0
	for c in Control {
		span += (len(control_label(c)) + 2) * CELL_W + CONTROL_GAP
	}
	left := w - span
	if left < CONTROLS_MIN_TEXT * CELL_W || h < BOTTOM_H {
		return {}, max(w, 0)
	}
	x := left + CONTROL_GAP
	top := h - BOTTOM_H
	for c in Control {
		width := (len(control_label(c)) + 2) * CELL_W
		buttons[c] = Rect{x + 1, top + 1, width - 2, CELL_H - 2}
		x += width + CONTROL_GAP
	}
	return buttons, left
}

// Lays the buttons out and runs the one pressed. A nil view draws them and runs nothing.
run_controls :: proc(ui: ^Ui, v: ^debugview.Debug_View) {
	buttons, text_w := controls_layout(ui.width, ui.height)
	if text_w >= ui.width {
		return
	}
	ctx := &ui.mu
	rect := mu.Rect{i32(text_w), i32(ui.height - BOTTOM_H), i32(ui.width - text_w), CELL_H}
	if cnt := mu.get_container(ctx, CONTROLS_WINDOW); cnt != nil {
		cnt.rect = rect
	}
	opts := mu.Options{.NO_FRAME, .NO_TITLE, .NO_RESIZE, .NO_CLOSE, .NO_SCROLL}
	if !mu.begin_window(ctx, CONTROLS_WINDOW, rect, opts) {
		return
	}
	for c in Control {
		r := buttons[c]
		mu.layout_set_next(ctx, {i32(r.x), i32(r.y), i32(r.w), i32(r.h)}, false)
		if .SUBMIT in mu.button(ctx, control_label(c)) && v != nil {
			press_control(ui, v, c)
		}
	}
	mu.end_window(ctx)
}

// Runs a button's command, the way the command line runs it.
press_control :: proc(ui: ^Ui, v: ^debugview.Debug_View, c: Control) {
	command := ""
	switch c {
	case .Run:
		command = "run"
	case .Pause:
		command = "pause"
	case .Step:
		command = "step"
	case .Over:
		command = "over"
	case .To:
		if !ui.code.has_selection {
			set_result(ui, "select a line first")
			return
		}
		command = fmt.tprintf("go %08X", ui.code.selected)
	}
	set_result(ui, execute(v, ui, command))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
