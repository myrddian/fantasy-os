/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import "cons32:simulator/debugview"

// The command line's editing. It has no widget: ui_frame feeds it the frame's text and key edges.
//
// Typing follows the rule of edit_keys.odin, which the Memory pane's edit shares: Backspace deletes,
// Return runs the line and Escape clears it, each once per press, whether the press arrives as a
// key edge, a text byte or both. The line's focus is its own flag, active, because a press on a
// divider clears microui's focus.

MAX_COMMAND :: 120
MAX_RESULT :: 200

Command_Line :: struct {
	active:        bool, // typing goes here; true from ui_init
	text:          [MAX_COMMAND]byte,
	length:        int,
	result:        [MAX_RESULT]byte, // the last result, shown until the next input
	result_length: int,
}

set_command_active :: proc(ui: ^Ui, active: bool) {
	ui.cmd.active = active
}

// Applies one frame's input to the command line. It edits the line, and runs it on Return.
command_input :: proc(ui: ^Ui, v: ^debugview.Debug_View, in_: Input) {
	if !ui.cmd.active {
		return
	}
	for event in edit_events(ui, in_) {
		switch event.key {
		case .None:
			edit_append(ui, event.char)
		case .Backspace:
			edit_backspace(ui)
		case .Return:
			submit(ui, v)
		case .Escape:
			ui.cmd.length, ui.cmd.result_length = 0, 0
		}
	}
}

@(private = "file")
edit_append :: proc(ui: ^Ui, char: byte) {
	ui.cmd.result_length = 0
	if ui.cmd.length < MAX_COMMAND {
		ui.cmd.text[ui.cmd.length] = char
		ui.cmd.length += 1
	}
}

@(private = "file")
edit_backspace :: proc(ui: ^Ui) {
	ui.cmd.result_length = 0
	ui.cmd.length = max(ui.cmd.length - 1, 0)
}

@(private = "file")
submit :: proc(ui: ^Ui, v: ^debugview.Debug_View) {
	line := string(ui.cmd.text[:ui.cmd.length])
	ui.cmd.length = 0
	if len(line) == 0 {
		return
	}
	result := execute(v, ui, line)
	ui.cmd.result_length = copy(ui.cmd.result[:], result)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
