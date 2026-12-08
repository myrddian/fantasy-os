/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

// The tiled layout: six panes and five draggable dividers above three text lines at the bottom
// (docs/adr/0014-host-debugger.md, "The look"). The panes are this package's own layout, not microui
// windows, because microui windows float and overlap. microui runs inside each pane's body.
//
//	+-------------------+--+-----------+
//	| Disassembly       |  | CPU       |
//	|                   |  +-----------+
//	+-------------------+  | Stacks    |
//	| Memory            |  +-----------+
//	|                   |  | Tasks     |
//	|                   |  +-----------+
//	|                   |  | I/O       |
//	+-------------------+--+-----------+
//	command row
//	documentation line
//	who line
//
// Dividers are gaps of GAP pixels between panes. Their positions are stored as fractions of the
// area, so a resize keeps the proportions, and every computation clamps to the minimum pane size.

CELL_W :: 8
CELL_H :: 16

GAP :: 4 // the width of a divider
BORDER :: 1
TITLE_H :: CELL_H + 1 // the one-line title and the rule under it
MIN_COLS :: 10 // the minimum pane body, in text cells
MIN_ROWS :: 4
PANE_MIN_W :: MIN_COLS * CELL_W + 2 * BORDER
PANE_MIN_H :: MIN_ROWS * CELL_H + TITLE_H + 2 * BORDER
BOTTOM_H :: 3 * CELL_H // the command row, the documentation line and the who line
MIN_WINDOW_W :: 640 // below either minimum, the panes stack
MIN_WINDOW_H :: 400
RATIO_ONE :: 100000

Pane :: enum {
	Disassembly,
	CPU,
	Memory,
	Stacks,
	Tasks,
	IO,
}

Divider :: enum {
	Columns, // between the left and right columns
	Left, // between Disassembly and Memory
	Right_Upper, // between CPU and Stacks
	Right_Lower, // between Stacks and Tasks
	Right_Bottom, // between Tasks and I/O
}

Rect :: struct {
	x, y, w, h: int,
}

Layout :: struct {
	ratio:    [Divider]int, // the divider position as a fraction of RATIO_ONE of its extent
	panes:    [Pane]Rect,
	dividers: [Divider]Rect, // empty when the panes are stacked
	stacked:  bool,
	dragging: bool,
	drag:     Divider,
	grab:     int, // where on the divider the pointer took hold, so the divider does not jump
}

pane_title :: proc(p: Pane) -> string {
	titles := [Pane]string {
		.Disassembly = "Disassembly",
		.CPU         = "CPU",
		.Memory      = "Memory",
		.Stacks      = "Stacks",
		.Tasks       = "Tasks",
		.IO          = "I/O",
	}
	return titles[p]
}

// The part of a pane inside its border and below its title line.
pane_body :: proc(r: Rect) -> Rect {
	return Rect{r.x + BORDER, r.y + BORDER + TITLE_H, max(r.w - 2 * BORDER, 0), max(r.h - 2 * BORDER - TITLE_H, 0)}
}

layout_default :: proc(l: ^Layout) {
	l^ = {}
	l.ratio = {
		.Columns = 60000,
		.Left = 62500,
		.Right_Upper = 26000,
		.Right_Lower = 52000,
		.Right_Bottom = 75000,
	}
}

clamp_span :: proc(v, lo, hi: int) -> int {
	return max(min(v, hi), lo) if hi >= lo else lo
}

// Lays the panes out for a window of w x h pixels. At least MIN_WINDOW_W x MIN_WINDOW_H is tiled, and
// anything smaller is stacked in one column. Neither mode overlaps panes or leaves the window.
layout_compute :: proc(l: ^Layout, w, h: int) {
	l.dividers = {}
	area := max(h - BOTTOM_H, 0)
	l.stacked = w < MIN_WINDOW_W || h < MIN_WINDOW_H
	if l.stacked {
		for p in Pane {
			top := area * int(p) / len(Pane)
			l.panes[p] = Rect{0, top, max(w, 0), area * (int(p) + 1) / len(Pane) - top}
		}
		return
	}
	left_w := clamp_span(l.ratio[.Columns] * w / RATIO_ONE, PANE_MIN_W, w - PANE_MIN_W - GAP)
	right_x := left_w + GAP
	right_w := w - right_x
	split := clamp_span(l.ratio[.Left] * area / RATIO_ONE, PANE_MIN_H, area - PANE_MIN_H - GAP)
	l.panes[.Disassembly] = Rect{0, 0, left_w, split}
	l.panes[.Memory] = Rect{0, split + GAP, left_w, area - split - GAP}
	l.dividers[.Columns] = Rect{left_w, 0, GAP, area}
	l.dividers[.Left] = Rect{0, split, left_w, GAP}

	right_panes := [3]Pane{.CPU, .Stacks, .Tasks}
	right_dividers := [3]Divider{.Right_Upper, .Right_Lower, .Right_Bottom}
	top := 0
	for divider, index in right_dividers {
		// Reserve a minimum pane and a gap for each pane below this divider.
		limit := area - (len(right_panes) - index) * (PANE_MIN_H + GAP)
		bottom := clamp_span(l.ratio[divider] * area / RATIO_ONE, top + PANE_MIN_H, limit)
		l.panes[right_panes[index]] = Rect{right_x, top, right_w, bottom - top}
		l.dividers[divider] = Rect{right_x, bottom, right_w, GAP}
		top = bottom + GAP
	}
	l.panes[.IO] = Rect{right_x, top, right_w, area - top}
}

rect_has :: proc(r: Rect, x, y: int) -> bool {
	return r.w > 0 && r.h > 0 && x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h
}

// Starts a drag when (x, y) is on a divider. It reports whether one started.
layout_drag_begin :: proc(l: ^Layout, x, y: int) -> bool {
	for d in Divider {
		if rect_has(l.dividers[d], x, y) {
			l.dragging, l.drag = true, d
			l.grab = x - l.dividers[d].x if d == .Columns else y - l.dividers[d].y
			return true
		}
	}
	return false
}

// Moves the dragged divider under the pointer, then re-lays the panes out, which keeps the minimums.
layout_drag_to :: proc(l: ^Layout, x, y, w, h: int) {
	if !l.dragging || l.stacked {
		return
	}
	area := max(h - BOTTOM_H, 1)
	pos, extent := y, area
	if l.drag == .Columns {
		pos, extent = x, max(w, 1)
	}
	// Rounded up, so that truncating back to pixels lands on the pointer.
	l.ratio[l.drag] = clamp_span(((pos - l.grab) * RATIO_ONE + extent - 1) / extent, 0, RATIO_ONE)
	layout_compute(l, w, h)
}

layout_drag_end :: proc(l: ^Layout) {
	l.dragging = false
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
