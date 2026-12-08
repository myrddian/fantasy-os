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
import mu "vendor:microui"

// Frames drawn through the recording Draw, at the pinned sizes.

run_frame :: proc(ui: ^Ui, rec: ^Recorder, input: Input, w, h: int, procs := Pane_Procs{}) {
	recorder_reset(rec)
	ui_frame(ui, input, w, h, procs, recorder_draw(rec))
}

@(private = "file")
has_text :: proc(rec: ^Recorder, x, y: int, s: string) -> bool {
	for op in rec.ops {
		if op.kind == .Text && op.x == x && op.y == y && op.s == s {
			return true
		}
	}
	return false
}

@(private = "file")
has_rule :: proc(rec: ^Recorder, x0, y0, x1, y1: int) -> bool {
	for op in rec.ops {
		if op.kind == .Rule && op.x == x0 && op.y == y0 && op.w == x1 && op.h == y1 {
			return true
		}
	}
	return false
}

@(test)
pinned_rectangles_at_1600_by_1000 :: proc(t: ^testing.T) {
	ui := new(Ui)
	defer free(ui)
	rec: Recorder
	defer recorder_destroy(&rec)
	ui_init(ui)
	run_frame(ui, &rec, {}, 1600, 1000)

	testing.expect_value(t, ui.layout.panes[.Disassembly], Rect{0, 0, 960, 595})
	testing.expect_value(t, ui.layout.panes[.Memory], Rect{0, 599, 960, 353})
	testing.expect_value(t, ui.layout.panes[.CPU], Rect{964, 0, 636, 247})
	testing.expect_value(t, ui.layout.panes[.Stacks], Rect{964, 251, 636, 244})
	testing.expect_value(t, ui.layout.panes[.Tasks], Rect{964, 499, 636, 215})
	testing.expect_value(t, ui.layout.panes[.IO], Rect{964, 718, 636, 234})
	testing.expect(t, !ui.layout.stacked)

	// Each pane is a 1-pixel box with a one-line title and a rule under it.
	for p in Pane {
		r := ui.layout.panes[p]
		testing.expect(t, has_rule(&rec, r.x, r.y, r.x + r.w - 1, r.y), "top border")
		testing.expect(t, has_rule(&rec, r.x, r.y + r.h - 1, r.x + r.w - 1, r.y + r.h - 1), "bottom border")
		testing.expect(t, has_rule(&rec, r.x, r.y, r.x, r.y + r.h - 1), "left border")
		testing.expect(t, has_rule(&rec, r.x + r.w - 1, r.y, r.x + r.w - 1, r.y + r.h - 1), "right border")
		testing.expect(t, has_text(&rec, r.x + 1, r.y + 1, pane_title(p)), "title")
		testing.expect(t, has_rule(&rec, r.x + 1, r.y + 17, r.x + r.w - 2, r.y + 17), "title rule")
	}
	// The three bottom lines sit under the panes, in the last 48 pixels.
	testing.expect(t, has_text(&rec, 0, 952, DEFAULT_CMD_LINE), "command row")
	testing.expect(t, has_text(&rec, 0, 968, DEFAULT_DOC_LINE), "documentation line")
	testing.expect(t, has_text(&rec, 0, 984, DEFAULT_WHO_LINE), "who line")
}

@(test)
style_colours_are_black_or_white :: proc(t: ^testing.T) {
	ui := new(Ui)
	defer free(ui)
	ui_init(ui)
	for c in ui.mu.style.colors {
		white := c.r == 255 && c.g == 255 && c.b == 255
		black := c.r == 0 && c.g == 0 && c.b == 0
		testing.expect(t, (white || black) && c.a == 255, "style colour is black or white")
	}
}

// Tests run on parallel threads, so each test that reads a pane's state has its own pane procedure
// and its own global. demo_pane keeps no state and is shared freely.
@(private = "file")
demo_pane :: proc(ui: ^Ui, view: ^debugview.Debug_View, body: Rect) {
	mu.layout_row(&ui.mu, {-1}, 0)
	mu.label(&ui.mu, "hello")
	mu.button(&ui.mu, "press")
}

@(private = "file")
button_rect: mu.Rect // written only by hover_pane, read only by the hover test

@(private = "file")
hover_pane :: proc(ui: ^Ui, view: ^debugview.Debug_View, body: Rect) {
	demo_pane(ui, view, body)
	button_rect = ui.mu.last_rect
}

@(private = "file")
count_fills :: proc(rec: ^Recorder, r: mu.Rect, black: bool) -> int {
	n := 0
	for op in rec.ops {
		if op.kind == .Fill && op.x == int(r.x) && op.y == int(r.y) && op.w == int(r.w) && op.h == int(r.h) &&
		   op.flag == black {
			n += 1
		}
	}
	return n
}

@(private = "file")
text_inverse :: proc(rec: ^Recorder, s: string) -> (inverse, found: bool) {
	for op in rec.ops {
		if op.kind == .Text && op.s == s {
			return op.flag, true
		}
	}
	return false, false
}

@(test)
hover_and_press_draw_exactly_these_ops :: proc(t: ^testing.T) {
	ui := new(Ui)
	defer free(ui)
	rec: Recorder
	defer recorder_destroy(&rec)
	ui_init(ui)
	procs := Pane_Procs{}
	procs.body[.CPU] = hover_pane

	// Idle: a white button with one border, and plain text. The controls do draw something.
	run_frame(ui, &rec, {mouse_x = 5, mouse_y = 990}, 1600, 1000, procs)
	run_frame(ui, &rec, {mouse_x = 5, mouse_y = 990}, 1600, 1000, procs) // the layout settles
	r := button_rect
	testing.expect(t, r.w > 0 && r.h > 0, "the demo button was laid out")
	testing.expect(t, len(rec.ops) > 0)
	_, label_found := text_inverse(&rec, "hello")
	testing.expect(t, label_found, "the label is drawn")
	inverse, found := text_inverse(&rec, "press")
	testing.expect(t, found && !inverse, "idle text is plain")
	testing.expect_value(t, count_fills(&rec, {r.x, r.y, r.w, r.h}, false), 1) // the white face
	testing.expect_value(t, count_fills(&rec, {r.x + 1, r.y, r.w - 2, 1}, true), 0) // no inner border
	testing.expect_value(t, count_fills(&rec, {r.x, r.y, r.w, r.h}, true), 0)

	// Hover (microui needs one frame to learn which window is under the pointer): a second border
	// just inside the first, a white face, and still plain text.
	over := Input{mouse_x = int(r.x + r.w / 2), mouse_y = int(r.y + r.h / 2)}
	run_frame(ui, &rec, over, 1600, 1000, procs)
	run_frame(ui, &rec, over, 1600, 1000, procs)
	inverse, found = text_inverse(&rec, "press")
	testing.expect(t, found && !inverse, "hovered text is plain")
	testing.expect_value(t, count_fills(&rec, {r.x + 1, r.y, r.w - 2, 1}, true), 1)
	testing.expect_value(t, count_fills(&rec, {r.x, r.y, r.w, r.h}, true), 0)

	// Pressed: the face is black and the label is inverse.
	down := over
	down.buttons = {.Left}
	run_frame(ui, &rec, down, 1600, 1000, procs)
	inverse, found = text_inverse(&rec, "press")
	testing.expect(t, found && inverse, "pressed text is inverse")
	testing.expect_value(t, count_fills(&rec, {r.x, r.y, r.w, r.h}, true), 1)
	testing.expect_value(t, count_fills(&rec, {r.x + 1, r.y, r.w - 2, 1}, true), 0)

	// Released: back to hover.
	run_frame(ui, &rec, over, 1600, 1000, procs)
	inverse, found = text_inverse(&rec, "press")
	testing.expect(t, found && !inverse, "released text is plain")
	testing.expect_value(t, count_fills(&rec, {r.x, r.y, r.w, r.h}, true), 0)
}

@(private = "file")
textbox_rect: mu.Rect

@(private = "file")
text_buffer: [32]u8

@(private = "file")
text_length: int

@(private = "file")
textbox_pane :: proc(ui: ^Ui, view: ^debugview.Debug_View, body: Rect) {
	mu.layout_row(&ui.mu, {-1}, 0)
	mu.textbox(&ui.mu, text_buffer[:], &text_length)
	textbox_rect = ui.mu.last_rect
}

@(test)
selected_text_is_inverse :: proc(t: ^testing.T) {
	ui := new(Ui)
	defer free(ui)
	rec: Recorder
	defer recorder_destroy(&rec)
	ui_init(ui)
	procs := Pane_Procs{}
	procs.body[.CPU] = textbox_pane
	copy(text_buffer[:], "abcd")
	text_length = 4

	run_frame(ui, &rec, {}, 1600, 1000, procs)
	run_frame(ui, &rec, {}, 1600, 1000, procs) // the layout settles
	box := textbox_rect
	click := Input{mouse_x = int(box.x + box.w - 4), mouse_y = int(box.y + box.h / 2)}
	run_frame(ui, &rec, click, 1600, 1000, procs) // microui learns the hover root a frame late
	run_frame(ui, &rec, click, 1600, 1000, procs)
	click.buttons = {.Left}
	run_frame(ui, &rec, click, 1600, 1000, procs) // focus
	click.buttons = {}
	run_frame(ui, &rec, click, 1600, 1000, procs)
	testing.expect_value(t, ui.mu.focus_id != 0, true)

	// Home, then Shift+Right twice selects "ab". The unselected rest stays plain.
	run_frame(ui, &rec, {keys = {.Home}}, 1600, 1000, procs)
	run_frame(ui, &rec, {}, 1600, 1000, procs)
	run_frame(ui, &rec, {keys = {.Shift, .Right}}, 1600, 1000, procs)
	run_frame(ui, &rec, {keys = {.Shift}}, 1600, 1000, procs)
	run_frame(ui, &rec, {keys = {.Shift, .Right}}, 1600, 1000, procs)
	selected: Op
	plain: Op
	for op in rec.ops {
		if op.kind == .Text && op.s == "ab" {
			selected = op
		} else if op.kind == .Text && op.s == "cd" {
			plain = op
		}
	}
	testing.expect(t, selected.flag, "selected text is inverse")
	testing.expect(t, plain.s == "cd" && !plain.flag, "unselected text is plain")
	testing.expect_value(t, plain.x, selected.x + 2 * CELL_W)
	testing.expect_value(t, count_fills(&rec, {i32(selected.x), i32(selected.y), 2 * CELL_W, CELL_H}, true), 1)
}

@(test)
key_map_matches_microui_names :: proc(t: ^testing.T) {
	for k in Key {
		want := strings.to_upper(fmt.tprintf("%v", k), context.temp_allocator)
		key, ok := key_map(k)
		testing.expect(t, ok == (k != .Escape), "only Escape has no microui key")
		testing.expect_value(t, fmt.tprintf("%v", key) if ok else want, want)
	}
}

@(test)
pane_procs_run_inside_their_body :: proc(t: ^testing.T) {
	ui := new(Ui)
	defer free(ui)
	rec: Recorder
	defer recorder_destroy(&rec)
	ui_init(ui)
	procs := Pane_Procs{}
	procs.body[.CPU] = demo_pane
	run_frame(ui, &rec, {}, 1600, 1000, procs)

	body := pane_body(ui.layout.panes[.CPU])
	found := false
	for op in rec.ops {
		if op.kind == .Text && op.s == "hello" {
			found = true
			testing.expect(t, op.x >= body.x && op.y >= body.y && op.x < body.x + body.w, "label inside the body")
			testing.expect(t, op.y + CELL_H <= body.y + body.h, "label inside the body")
		}
	}
	testing.expect(t, found, "the pane procedure drew")
}

@(test)
text_metrics_are_one_cell :: proc(t: ^testing.T) {
	ui := new(Ui)
	defer free(ui)
	ui_init(ui)
	testing.expect_value(t, ui.mu.text_width(nil, "abcd"), i32(32))
	testing.expect_value(t, ui.mu.text_height(nil), i32(16))
}

@(test)
tiny_windows_do_not_crash :: proc(t: ^testing.T) {
	ui := new(Ui)
	defer free(ui)
	rec: Recorder
	defer recorder_destroy(&rec)
	ui_init(ui)
	procs := Pane_Procs{}
	for p in Pane {
		procs.body[p] = demo_pane
	}
	sizes := [][2]int{{0, 0}, {1, 1}, {10, 10}, {100, 30}, {639, 399}, {640, 400}, {4000, 3000}}
	for s in sizes {
		run_frame(ui, &rec, {mouse_x = 5, mouse_y = 5}, s.x, s.y, procs)
	}
	testing.expect(t, true)
}

@(private = "file")
overflow_pane :: proc(ui: ^Ui, view: ^debugview.Debug_View, body: Rect) {
	black := mu.Color{0, 0, 0, 255}
	white := mu.Color{255, 255, 255, 255}
	mu.draw_rect(&ui.mu, {i32(body.x), i32(body.y), 80, 16}, black)
	for i in 0 ..< 300 { // far more fills than the history holds
		mu.draw_rect(&ui.mu, {i32(body.x + 100 + i % 100 * 2), i32(body.y + 32 + i / 100 * 2), 1, 1}, white)
	}
	mu.draw_text(&ui.mu, nil, "abc", {i32(body.x), i32(body.y)}, black)
}

@(test)
text_over_the_oldest_black_fill_is_inverse_after_many_fills :: proc(t: ^testing.T) {
	ui := new(Ui)
	defer free(ui)
	rec: Recorder
	defer recorder_destroy(&rec)
	ui_init(ui)
	procs := Pane_Procs{}
	procs.body[.CPU] = overflow_pane
	run_frame(ui, &rec, {}, 1600, 1000, procs)
	fills := 0
	for op in rec.ops {
		fills += 1 if op.kind == .Fill else 0
	}
	testing.expect(t, fills > 300, "more fills than the old fixed history")
	inverse, found := text_inverse(&rec, "abc")
	testing.expect(t, found && inverse, "text on the oldest black fill is inverse")
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
