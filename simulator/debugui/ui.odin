/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import "cons32:simulator/debugview"
import mu "vendor:microui"

// The microui context, the monochrome style, and the frame (docs/adr/0014-host-debugger.md).
//
// Layout is this package's own (layout.odin). microui supplies input, focus, scrolling and widget
// layout inside each pane: every pane body is one borderless, titleless microui window that is
// pinned to the pane's body rectangle each frame. The window's frame, title and resize handle are
// switched off, so microui never moves or overlaps panes.

Button :: enum {
	Left,
	Middle,
	Right,
}

Key :: enum {
	Shift,
	Ctrl,
	Alt,
	Backspace,
	Delete,
	Return,
	Left,
	Right,
	Home,
	End,
	A,
	X,
	C,
	V,
	Escape, // no microui key; the command line and the memory edit read it
}

// The pointer and keyboard state for one frame. buttons and keys are the ones held now. wheel is in
// notches, positive away from the user (up). text is what was typed this frame.
Input :: struct {
	mouse_x, mouse_y: int,
	buttons:          bit_set[Button],
	wheel:            int,
	text:             string,
	keys:             bit_set[Key],
}

// Draws one pane's content into body, through ui.mu, inside the pane's microui window. The Ui carries
// the panes' own state (Code_Pane, Memory_Pane) and set_hover. A nil entry leaves the body empty.
Pane_Proc :: proc(ui: ^Ui, view: ^debugview.Debug_View, body: Rect)

Pane_Procs :: struct {
	view: ^debugview.Debug_View, // handed to every procedure. It may be nil, for tests of the frame.
	body: [Pane]Pane_Proc,
}

Ui :: struct {
	mu:           mu.Context,
	layout:       Layout,
	prev_buttons: bit_set[Button],
	prev_keys:    bit_set[Key],
	width:        int, // the window size of the last frame
	height:       int,
	cmd_line:     string, // the command row, borrowed like the others, refreshed by ui_frame
	cmd_buf:      [LINE_CAP]byte,
	doc_line:     string, // the mouse documentation line, borrowed (see lines.odin), refreshed by ui_frame
	who_line:     string, // the who line, borrowed in the same way
	doc_buf:      [LINE_CAP]byte, // what the lines are formatted into
	who_buf:      [LINE_CAP]byte,
	cmd:          Command_Line,
	hover:        Hover, // what the panes found under the pointer this frame (set_hover)
	fps:          int, // the presentation rate the who line shows (set_fps), -1 until measured
	host_max_cpu_mhz: f64, // last complete window of running desktop frames
	// The mem and dis commands. A pane that shows the address clears pending (Task 5).
	show_memory:  Show_Request,
	show_code:    Show_Request,
	code:         Code_Pane, // the Disassembly pane's position and menu (pane_code.odin)
	memory:       Memory_Pane, // the Memory pane's position and edit (pane_memory.odin)
	io_top:       int, // first visible row in the I/O pane
	input:        Input, // this frame's input, during ui_frame, for the editors (edit_keys.odin)
}

DEFAULT_DOC_LINE :: "Mouse: L select   M run to here   R menu"
DEFAULT_CMD_LINE :: "> "
DEFAULT_WHO_LINE :: "no machine"
MAX_TEXT_PER_FRAME :: 256

@(private = "file")
text_width :: proc(font: mu.Font, str: string) -> i32 {
	return i32(len(str) * CELL_W)
}

@(private = "file")
text_height :: proc(font: mu.Font) -> i32 {
	return CELL_H
}

ui_init :: proc(ui: ^Ui) {
	mu.init(&ui.mu)
	ui.mu.text_width = text_width
	ui.mu.text_height = text_height
	set_monochrome_style(ui.mu.style)
	ui.mu.draw_frame = draw_frame
	layout_default(&ui.layout)
	ui.prev_buttons, ui.prev_keys = {}, {}
	ui.cmd_line, ui.doc_line, ui.who_line = DEFAULT_CMD_LINE, DEFAULT_DOC_LINE, DEFAULT_WHO_LINE
	ui.cmd = {active = true}
	ui.hover, ui.show_memory, ui.show_code = {}, {}, {}
	ui.code, ui.memory = {}, {}
	ui.io_top = 0
	ui.fps = -1
}

@(private = "file")
set_monochrome_style :: proc(s: ^mu.Style) {
	s.font = nil
	s.size = {10 * CELL_W, CELL_H}
	s.padding, s.spacing, s.indent = 2, 2, 2 * CELL_W
	s.title_height, s.footer_height = CELL_H, CELL_H
	s.scrollbar_size, s.thumb_size = CELL_W, CELL_W
	black := mu.Color{0, 0, 0, 255}
	white := mu.Color{255, 255, 255, 255}
	for &c in s.colors {
		c = white
	}
	for ct in ([]mu.Color_Type{.TEXT, .SELECTION_BG, .BORDER, .TITLE_TEXT, .SCROLL_THUMB, .BUTTON_FOCUS}) {
		s.colors[ct] = black
	}
}

@(private = "file")
button_map :: proc(b: Button) -> mu.Mouse {
	switch b {
	case .Left:
		return .LEFT
	case .Middle:
		return .MIDDLE
	case .Right:
		return .RIGHT
	}
	return .LEFT
}

// microui's key for k. Escape has none: only the editors read it (edit_keys.odin).
key_map :: proc(k: Key) -> (mu.Key, bool) {
	switch k {
	case .Shift:
		return .SHIFT, true
	case .Ctrl:
		return .CTRL, true
	case .Alt:
		return .ALT, true
	case .Backspace:
		return .BACKSPACE, true
	case .Delete:
		return .DELETE, true
	case .Return:
		return .RETURN, true
	case .Left:
		return .LEFT, true
	case .Right:
		return .RIGHT, true
	case .Home:
		return .HOME, true
	case .End:
		return .END, true
	case .A:
		return .A, true
	case .X:
		return .X, true
	case .C:
		return .C, true
	case .V:
		return .V, true
	case .Escape:
	}
	return .SHIFT, false
}

@(private = "file")
feed_input :: proc(ui: ^Ui, in_: Input) {
	x, y := i32(in_.mouse_x), i32(in_.mouse_y)
	mu.input_mouse_move(&ui.mu, x, y)
	for b in Button {
		if b in in_.buttons && b not_in ui.prev_buttons {
			mu.input_mouse_down(&ui.mu, x, y, button_map(b))
		} else if b not_in in_.buttons && b in ui.prev_buttons {
			mu.input_mouse_up(&ui.mu, x, y, button_map(b))
		}
	}
	for k in Key {
		key, ok := key_map(k)
		if ok && k in in_.keys && k not_in ui.prev_keys {
			mu.input_key_down(&ui.mu, key)
		} else if ok && k not_in in_.keys && k in ui.prev_keys {
			mu.input_key_up(&ui.mu, key)
		}
	}
	if in_.wheel != 0 {
		mu.input_scroll(&ui.mu, 0, i32(-in_.wheel * CELL_H))
	}
	if len(in_.text) > 0 {
		mu.input_text(&ui.mu, in_.text[:min(len(in_.text), MAX_TEXT_PER_FRAME)])
	}
}

// Divider drags run on this package's layout, ahead of microui, from the left button's edges.
@(private = "file")
drag_dividers :: proc(ui: ^Ui, in_: Input, w, h: int) {
	left_now, left_before := Button.Left in in_.buttons, Button.Left in ui.prev_buttons
	if left_now && !left_before {
		layout_drag_begin(&ui.layout, in_.mouse_x, in_.mouse_y)
	}
	if left_now {
		layout_drag_to(&ui.layout, in_.mouse_x, in_.mouse_y, w, h)
	} else {
		layout_drag_end(&ui.layout)
	}
}

@(private = "file")
run_panes :: proc(ui: ^Ui, panes: Pane_Procs) {
	for p in Pane {
		body := pane_body(ui.layout.panes[p])
		if body.w <= 0 || body.h <= 0 {
			continue
		}
		rect := mu.Rect{i32(body.x), i32(body.y), i32(body.w), i32(body.h)}
		name := pane_title(p)
		if cnt := mu.get_container(&ui.mu, name); cnt != nil {
			cnt.rect = rect
		}
		opts := mu.Options{.NO_FRAME, .NO_TITLE, .NO_RESIZE, .NO_CLOSE}
		if mu.begin_window(&ui.mu, name, rect, opts) {
			if panes.body[p] != nil {
				panes.body[p](ui, panes.view, body)
			}
			mu.end_window(&ui.mu)
		}
	}
}

// Runs one frame: lays the panes out, feeds input to microui, runs the pane procedures and draws
// the result through draw. width and height are the window size in pixels.
ui_frame :: proc(ui: ^Ui, input: Input, width, height: int, panes: Pane_Procs, draw: Draw) {
	ui.width, ui.height = max(width, 0), max(height, 0)
	ui.input = input
	layout_compute(&ui.layout, ui.width, ui.height)
	drag_dividers(ui, input, ui.width, ui.height)
	feed_input(ui, input)
	ui.hover = {}
	if panes.view != nil {
		command_input(ui, panes.view, input)
	}
	mu.begin(&ui.mu)
	run_panes(ui, panes)
	run_controls(ui, panes.view)
	mu.end(&ui.mu)
	if panes.view != nil {
		refresh_lines(ui, panes.view)
	}
	ui.prev_buttons, ui.prev_keys = input.buttons, input.keys
	render_frame(ui, draw)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
