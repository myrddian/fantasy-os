/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import "core:strings"
import "core:testing"
import "cons32:simulator/debugview"
import "cons32:simulator/machine"

// A machine, its view and a Ui driven frame by frame through the recording Draw at 1600 x 1000,
// with default_panes. The pane tests read each pane's drawn rows back as text.

@(private)
Bench :: struct {
	system: machine.Machine,
	view:   debugview.Debug_View,
	ui:     ^Ui,
	rec:    Recorder,
}

@(private)
bench_open :: proc(
	t: ^testing.T,
	b: ^Bench,
	path: string,
	with_disk := false,
	config := machine.V1_CONFIG,
) -> bool {
	b.ui = new(Ui)
	ui_init(b.ui)
	if !open_image(t, &b.system, path, with_disk, config) {
		return false
	}
	b.view = debugview.make_view(&b.system)
	return true
}

@(private)
bench_close :: proc(b: ^Bench) {
	recorder_destroy(&b.rec)
	free(b.ui)
	debugview.destroy(&b.view)
	machine.destroy(&b.system)
	free_all(context.temp_allocator)
}

@(private)
bench_frame :: proc(b: ^Bench, input := Input{}) {
	recorder_reset(&b.rec)
	ui_frame(b.ui, input, 1600, 1000, default_panes(&b.view), recorder_draw(&b.rec))
}

// Presses and releases button at (x, y). The pointer rests there for two frames first, because
// microui learns the window under the pointer a frame late.
@(private)
bench_click :: proc(b: ^Bench, x, y: int, button: Button) {
	bench_frame(b, {mouse_x = x, mouse_y = y})
	bench_frame(b, {mouse_x = x, mouse_y = y})
	bench_frame(b, {mouse_x = x, mouse_y = y, buttons = {button}})
	bench_frame(b, {mouse_x = x, mouse_y = y})
}

// The centre of the text cell at row and col of a pane's body.
@(private)
cell_point :: proc(b: ^Bench, p: Pane, row, col: int) -> (x, y: int) {
	body := pane_body(b.ui.layout.panes[p])
	return body.x + PANE_PAD + col * CELL_W + CELL_W / 2, body.y + row * CELL_H + CELL_H / 2
}

// The rows of a pane's body as the last frame drew them, trailing spaces removed, in
// context.temp_allocator.
@(private)
pane_text :: proc(b: ^Bench, p: Pane) -> []string {
	body := pane_body(b.ui.layout.panes[p])
	rows, cols := pane_rows(body), pane_cols(body)
	grid := make([][]byte, rows, context.temp_allocator)
	for &row in grid {
		row = make([]byte, cols, context.temp_allocator)
		for &cell in row {
			cell = ' '
		}
	}
	for op in b.rec.ops {
		if op.kind != .Text || !rect_has(body, op.x, op.y) {
			continue
		}
		row, col := (op.y - body.y) / CELL_H, (op.x - body.x - PANE_PAD) / CELL_W
		for index in 0 ..< len(op.s) {
			if row < rows && col + index >= 0 && col + index < cols {
				grid[row][col + index] = op.s[index]
			}
		}
	}
	lines := make([]string, rows, context.temp_allocator)
	for row, index in grid {
		lines[index] = strings.trim_right(string(row), " ")
	}
	return lines
}

// The first row containing part, or -1.
@(private)
find_row :: proc(lines: []string, part: string) -> int {
	for line, index in lines {
		if strings.contains(line, part) {
			return index
		}
	}
	return -1
}

@(private)
expect_row :: proc(t: ^testing.T, lines: []string, part: string, loc := #caller_location) -> int {
	index := find_row(lines, part)
	testing.expectf(t, index >= 0, "no row contains %q in %#v", part, lines, loc = loc)
	return index
}

// Whether the text at the start of a pane row was drawn inverse.
@(private)
row_inverse :: proc(b: ^Bench, p: Pane, row: int) -> bool {
	body := pane_body(b.ui.layout.panes[p])
	for op in b.rec.ops {
		if op.kind == .Text && op.x == body.x + PANE_PAD && op.y == body.y + row * CELL_H {
			return op.flag
		}
	}
	return false
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
