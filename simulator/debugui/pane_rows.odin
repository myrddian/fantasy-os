/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import "cons32:simulator/debugview"
import "cons32:simulator/machine"
import mu "vendor:microui"

// The text-row grid the panes draw on, and the pointer on it. A pane body holds whole rows
// of the 8 x 16 font from its top, inset PANE_PAD pixels from its left border. A row drawn
// inverse is filled black first, so render.odin draws its text white on black.
//
// The pointer only counts over the pane that is microui's hover root (mu.mouse_over), so a menu
// open above a pane takes the pointer from it. A button counts on the frame it goes down.

PANE_PAD :: 2

BLACK :: mu.Color{0, 0, 0, 255}

// The desktop's pane procedures.
default_panes :: proc(v: ^debugview.Debug_View) -> Pane_Procs {
	procs := Pane_Procs{view = v}
	procs.body = {
		.Disassembly = pane_code,
		.CPU         = pane_cpu,
		.Memory      = pane_memory,
		.Stacks      = pane_stacks,
		.Tasks       = pane_tasks,
		.IO          = pane_io,
	}
	return procs
}

pane_rows :: proc(body: Rect) -> int {
	return max(body.h / CELL_H, 0)
}

pane_cols :: proc(body: Rect) -> int {
	return max((body.w - 2 * PANE_PAD) / CELL_W, 0)
}

// Draws s on a row of body, cut at the pane's last column. A row outside the body draws nothing.
pane_row :: proc(ui: ^Ui, body: Rect, row: int, s: string, inverse := false) {
	if row < 0 || row >= pane_rows(body) {
		return
	}
	y := body.y + row * CELL_H
	if inverse {
		mu.draw_rect(&ui.mu, {i32(body.x), i32(y), i32(body.w), CELL_H}, BLACK)
	}
	if cols := pane_cols(body); cols > 0 && len(s) > 0 {
		mu.draw_text(&ui.mu, nil, s[:min(len(s), cols)], {i32(body.x + PANE_PAD), i32(y)}, BLACK)
	}
}

// Fills cells cells of a row black from column col, so the text later drawn there is inverse.
pane_inverse_cells :: proc(ui: ^Ui, body: Rect, row, col, cells: int) {
	x, y := body.x + PANE_PAD + col * CELL_W, body.y + row * CELL_H
	mu.draw_rect(&ui.mu, {i32(x), i32(y), i32(cells * CELL_W), CELL_H}, BLACK)
}

// The row and column of the cell under the pointer, when the pointer is over this pane's body.
pointer_cell :: proc(ui: ^Ui, body: Rect) -> (row, col: int, over: bool) {
	if !mu.mouse_over(&ui.mu, {i32(body.x), i32(body.y), i32(body.w), i32(body.h)}) {
		return 0, 0, false
	}
	x, y := int(ui.mu.mouse_pos.x) - body.x - PANE_PAD, int(ui.mu.mouse_pos.y) - body.y
	col = x / CELL_W if x >= 0 else -1
	return y / CELL_H, col, y / CELL_H < pane_rows(body)
}

pressed :: proc(ui: ^Ui, button: mu.Mouse) -> bool {
	return button in ui.mu.mouse_pressed_bits
}

// Wheel rows over this pane's body this frame, positive toward higher addresses (down).
wheel_rows :: proc(ui: ^Ui, body: Rect) -> int {
	if !mu.mouse_over(&ui.mu, {i32(body.x), i32(body.y), i32(body.w), i32(body.h)}) {
		return 0
	}
	return int(ui.mu.scroll_delta.y) / CELL_H
}

// Shows text in the command row, as a command's result is shown.
set_result :: proc(ui: ^Ui, text: string) {
	ui.cmd.result_length = copy(ui.cmd.result[:], text)
}

// Whether the machine is stopped: paused by the view, halted or faulted.
is_stopped :: proc(v: ^debugview.Debug_View, state: machine.State) -> bool {
	return v.paused || state.phase == .Halted || state.phase == .Faulted
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
