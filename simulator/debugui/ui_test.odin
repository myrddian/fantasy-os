package debugui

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

	testing.expect_value(t, ui.layout.panes[.Disassembly], Rect{0, 0, 960, 605})
	testing.expect_value(t, ui.layout.panes[.Memory], Rect{0, 609, 960, 359})
	testing.expect_value(t, ui.layout.panes[.CPU], Rect{964, 0, 636, 290})
	testing.expect_value(t, ui.layout.panes[.Stacks], Rect{964, 294, 636, 383})
	testing.expect_value(t, ui.layout.panes[.Tasks], Rect{964, 681, 636, 287})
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
	// The two bottom lines sit under the panes, in the last 32 pixels.
	testing.expect(t, has_text(&rec, 0, 968, DEFAULT_DOC_LINE), "documentation line")
	testing.expect(t, has_text(&rec, 0, 984, DEFAULT_WHO_LINE), "who line")
}

@(test)
frame_requests_only_black_and_white :: proc(t: ^testing.T) {
	ui := new(Ui)
	defer free(ui)
	rec: Recorder
	defer recorder_destroy(&rec)
	ui_init(ui)

	for c in ui.mu.style.colors {
		white := c.r == 255 && c.g == 255 && c.b == 255
		black := c.r == 0 && c.g == 0 && c.b == 0
		testing.expect(t, (white || black) && c.a == 255, "style colour is black or white")
	}
	// The recording interface can only carry black and white (a bool). Drawing stays inside the window.
	procs := Pane_Procs{}
	procs.body[.CPU] = demo_pane
	run_frame(ui, &rec, {mouse_x = 1000, mouse_y = 40}, 1600, 1000, procs)
	for op in rec.ops {
		if op.kind == .Fill {
			testing.expect(t, op.x >= 0 && op.y >= 0 && op.x + op.w <= 1600 && op.y + op.h <= 1000, "fill in window")
		}
	}
}

@(private = "file")
demo_pane :: proc(ctx: ^mu.Context, view: ^debugview.Debug_View, body: mu.Rect) {
	mu.layout_row(ctx, {-1}, 0)
	mu.label(ctx, "hello")
	mu.button(ctx, "press")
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
