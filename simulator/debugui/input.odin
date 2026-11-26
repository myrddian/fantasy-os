package debugui

import "cons32:simulator/debugview"

// The command line's editing. It has no widget: ui_frame feeds it the frame's text and key edges.
//
// Input is held-state, so a key edge inside one frame can be lost and a held key does not repeat.
// The desktop adapter therefore sends key repeats as text, and the command line accepts them in the
// same path: a Backspace is also the text byte 8 (or 127), and a Return the byte 10 or 13. The
// Backspace and Return keys count on their press edge. The line's focus is its own flag, active,
// because a press on a divider clears microui's focus.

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
	for char in transmute([]byte)in_.text[:min(len(in_.text), MAX_TEXT_PER_FRAME)] {
		switch char {
		case 8, 127:
			edit_backspace(ui)
		case 10, 13:
			submit(ui, v)
		case 32 ..= 126:
			edit_append(ui, char)
		}
	}
	if .Backspace in in_.keys && .Backspace not_in ui.prev_keys {
		edit_backspace(ui)
	}
	if .Return in in_.keys && .Return not_in ui.prev_keys {
		submit(ui, v)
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
