/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import "core:testing"

@(private = "file")
expect_sane :: proc(t: ^testing.T, l: ^Layout, w, h: int) {
	area := max(h - BOTTOM_H, 0)
	for a in Pane {
		ra := l.panes[a]
		testing.expectf(t, ra.x >= 0 && ra.y >= 0 && ra.w >= 0 && ra.h >= 0, "%v negative in %dx%d", a, w, h)
		testing.expectf(t, ra.x + ra.w <= max(w, 0) && ra.y + ra.h <= area, "%v outside %dx%d", a, w, h)
		if !l.stacked {
			testing.expectf(t, ra.w >= PANE_MIN_W && ra.h >= PANE_MIN_H, "%v below the minimum in %dx%d", a, w, h)
		}
		for b in Pane {
			if a < b {
				rb := l.panes[b]
				apart := ra.x + ra.w <= rb.x || rb.x + rb.w <= ra.x || ra.y + ra.h <= rb.y || rb.y + rb.h <= ra.y
				testing.expectf(t, apart || ra.w == 0 || ra.h == 0 || rb.w == 0 || rb.h == 0,
					"%v and %v overlap in %dx%d", a, b, w, h)
			}
		}
	}
}

@(test)
minimum_and_maximum_sizes_lay_out_without_overlap :: proc(t: ^testing.T) {
	l: Layout
	layout_default(&l)
	sizes := [][2]int{{640, 400}, {4000, 3000}, {1600, 1000}, {640, 3000}, {4000, 400}, {641, 401}}
	for s in sizes {
		layout_compute(&l, s.x, s.y)
		testing.expect(t, !l.stacked)
		expect_sane(t, &l, s.x, s.y)
	}
	stacked := [][2]int{{639, 400}, {640, 399}, {320, 200}, {50, 50}, {1, 1}, {0, 0}}
	for s in stacked {
		layout_compute(&l, s.x, s.y)
		testing.expect(t, l.stacked)
		expect_sane(t, &l, s.x, s.y)
	}
}

@(test)
dragging_a_divider_moves_it_and_keeps_the_minimums :: proc(t: ^testing.T) {
	l: Layout
	layout_default(&l)
	layout_compute(&l, 1600, 1000)
	div := l.dividers[.Columns]
	testing.expect(t, layout_drag_begin(&l, div.x + 1, 100))
	layout_drag_to(&l, 1201, 100, 1600, 1000)
	testing.expect_value(t, l.panes[.Disassembly].w, 1200)
	testing.expect_value(t, l.panes[.CPU].x, 1204)
	expect_sane(t, &l, 1600, 1000)

	layout_drag_to(&l, -50, 100, 1600, 1000) // far left stops at the minimum
	testing.expect_value(t, l.panes[.Disassembly].w, PANE_MIN_W)
	layout_drag_to(&l, 9000, 100, 1600, 1000) // far right leaves the right column its minimum
	testing.expect_value(t, l.panes[.CPU].w, PANE_MIN_W)
	layout_drag_end(&l)
	testing.expect(t, !l.dragging)
	expect_sane(t, &l, 1600, 1000)

	// Each divider leaves room for the panes below it.
	layout_compute(&l, 1600, 1000)
	testing.expect(t, layout_drag_begin(&l, l.dividers[.Right_Upper].x + 5, l.dividers[.Right_Upper].y + 1))
	layout_drag_to(&l, 1200, 5000, 1600, 1000)
	testing.expect_value(t, l.panes[.Tasks].h, PANE_MIN_H)
	testing.expect_value(t, l.panes[.Stacks].h, PANE_MIN_H)
	testing.expect_value(t, l.panes[.IO].h, PANE_MIN_H)
	layout_drag_end(&l)
	expect_sane(t, &l, 1600, 1000)

	layout_default(&l)
	layout_compute(&l, 1600, 1000)
	div = l.dividers[.Right_Bottom]
	testing.expect(t, layout_drag_begin(&l, div.x + 5, div.y + 1))
	layout_drag_to(&l, 1200, 500, 1600, 1000)
	testing.expect_value(t, l.panes[.Tasks].h, PANE_MIN_H)
	testing.expect_value(t, l.panes[.IO].y, l.panes[.Tasks].y + PANE_MIN_H + GAP)
	layout_drag_end(&l)
	expect_sane(t, &l, 1600, 1000)
}

@(test)
dragging_through_the_frame :: proc(t: ^testing.T) {
	ui := new(Ui)
	defer free(ui)
	rec: Recorder
	defer recorder_destroy(&rec)
	ui_init(ui)
	run_frame(ui, &rec, {}, 1600, 1000)
	div := ui.layout.dividers[.Left]
	run_frame(ui, &rec, {mouse_x = 300, mouse_y = div.y + 1, buttons = {.Left}}, 1600, 1000)
	testing.expect(t, ui.layout.dragging)
	run_frame(ui, &rec, {mouse_x = 300, mouse_y = 400, buttons = {.Left}}, 1600, 1000)
	testing.expect_value(t, ui.layout.panes[.Disassembly].h, 399)
	run_frame(ui, &rec, {mouse_x = 300, mouse_y = 400}, 1600, 1000)
	testing.expect(t, !ui.layout.dragging)
	// A press that does not start on a divider drags nothing.
	run_frame(ui, &rec, {mouse_x = 300, mouse_y = 100, buttons = {.Left}}, 1600, 1000)
	testing.expect(t, !ui.layout.dragging)
}

@(test)
press_on_a_divider_does_not_move_it :: proc(t: ^testing.T) {
	l: Layout
	layout_default(&l)
	layout_compute(&l, 1600, 1000)
	before := l.panes
	div := l.dividers[.Columns]
	testing.expect(t, layout_drag_begin(&l, div.x + 3, 100))
	layout_drag_to(&l, div.x + 3, 100, 1600, 1000)
	testing.expect_value(t, l.panes, before)
	layout_drag_end(&l)

	// Stacked panes have no dividers to move.
	layout_compute(&l, 500, 300)
	layout_drag_to(&l, 100, 100, 500, 300)
	testing.expect(t, l.stacked)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
