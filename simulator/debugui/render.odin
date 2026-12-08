/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import mu "vendor:microui"

// Turns a frame into Draw calls: the pane chrome (borders, titles, the three bottom lines) from the
// layout, then microui's command list for the pane bodies and the command row's buttons. The
// command row's text stops where the buttons start (controls.odin).

render_frame :: proc(ui: ^Ui, draw: Draw) {
	draw_clip(draw, 0, 0, ui.width, ui.height)
	draw_fill(draw, 0, 0, ui.width, ui.height, false)
	for p in Pane {
		render_pane_chrome(ui.layout.panes[p], pane_title(p), draw)
	}
	render_commands(&ui.mu, ui.width, ui.height, draw)
	draw_clip(draw, 0, 0, ui.width, ui.height)
	render_bottom_lines(ui, draw)
}

@(private = "file")
render_pane_chrome :: proc(r: Rect, title: string, draw: Draw) {
	if r.w < 2 || r.h < 2 {
		return
	}
	x1, y1 := r.x + r.w - 1, r.y + r.h - 1
	draw_rule(draw, r.x, r.y, x1, r.y)
	draw_rule(draw, r.x, y1, x1, y1)
	draw_rule(draw, r.x, r.y, r.x, y1)
	draw_rule(draw, x1, r.y, x1, y1)
	cells := (r.w - 2 * BORDER) / CELL_W
	if cells > 0 && r.h >= 2 * BORDER + CELL_H {
		draw_text(draw, r.x + BORDER, r.y + BORDER, title[:min(len(title), cells)], false)
	}
	if r.h >= 2 * BORDER + TITLE_H {
		draw_rule(draw, r.x + BORDER, r.y + BORDER + CELL_H, x1 - BORDER, r.y + BORDER + CELL_H)
	}
}

@(private = "file")
render_bottom_lines :: proc(ui: ^Ui, draw: Draw) {
	cells := ui.width / CELL_W
	top := ui.height - BOTTOM_H
	if cells <= 0 || top < 0 {
		return
	}
	_, text_w := controls_layout(ui.width, ui.height)
	cmd_cells := text_w / CELL_W
	draw_text(draw, 0, top, ui.cmd_line[:min(len(ui.cmd_line), cmd_cells)], false)
	draw_text(draw, 0, top + CELL_H, ui.doc_line[:min(len(ui.doc_line), cells)], false)
	draw_text(draw, 0, top + 2 * CELL_H, ui.who_line[:min(len(ui.who_line), cells)], false)
}

// Black or white from a microui colour. Only these two ever reach Draw.
@(private = "file")
is_black :: proc(c: mu.Color) -> bool {
	return int(c.r) + int(c.g) + int(c.b) < 3 * 128
}

// The fills of one frame, newest last. Text takes its video from the fill under each of its cells:
// a cell on a black fill is drawn inverse, whatever colour microui asked for. The list grows with
// the frame, so no fill is ever forgotten.
@(private = "file")
Fill_History :: struct {
	rects: [dynamic]mu.Rect,
	black: [dynamic]bool,
}

@(private = "file")
history_add :: proc(h: ^Fill_History, r: mu.Rect, black: bool) {
	append(&h.rects, r)
	append(&h.black, black)
}

@(private = "file")
history_destroy :: proc(h: ^Fill_History) {
	delete(h.rects)
	delete(h.black)
}

// Whether the newest fill covering the point is black. Nothing covering it means the white window.
@(private = "file")
history_black_at :: proc(h: ^Fill_History, x, y: int) -> bool {
	for i := len(h.rects) - 1; i >= 0; i -= 1 {
		r := h.rects[i]
		if x >= int(r.x) && x < int(r.x + r.w) && y >= int(r.y) && y < int(r.y + r.h) {
			return h.black[i]
		}
	}
	return false
}

// Draws the string in runs of equal video, so a partly selected string is partly inverse.
@(private = "file")
render_text :: proc(h: ^Fill_History, x, y: int, s: string, draw: Draw) {
	start := 0
	for start < len(s) {
		inverse := history_black_at(h, x + start * CELL_W + CELL_W / 2, y + CELL_H / 2)
		end := start + 1
		for end < len(s) && history_black_at(h, x + end * CELL_W + CELL_W / 2, y + CELL_H / 2) == inverse {
			end += 1
		}
		draw_text(draw, x + start * CELL_W, y, s[start:end], inverse)
		start = end
	}
}

@(private = "file")
render_commands :: proc(ctx: ^mu.Context, w, h: int, draw: Draw) {
	history: Fill_History
	defer history_destroy(&history)
	cmd: ^mu.Command
	for mu.next_command(ctx, &cmd) {
		switch c in cmd.variant {
		case ^mu.Command_Jump:
		case ^mu.Command_Clip:
			render_clip(c.rect, w, h, draw)
		case ^mu.Command_Rect:
			if c.color.a != 0 {
				history_add(&history, c.rect, is_black(c.color))
				draw_fill(draw, int(c.rect.x), int(c.rect.y), int(c.rect.w), int(c.rect.h), is_black(c.color))
			}
		case ^mu.Command_Text:
			render_text(&history, int(c.pos.x), int(c.pos.y), c.str, draw)
		case ^mu.Command_Icon:
			render_icon(&history, c, draw)
		}
	}
}

// microui's "unclipped" rectangle is huge. The window is the real limit.
@(private = "file")
render_clip :: proc(r: mu.Rect, w, h: int, draw: Draw) {
	x0, y0 := max(int(r.x), 0), max(int(r.y), 0)
	x1, y1 := min(int(r.x) + int(r.w), w), min(int(r.y) + int(r.h), h)
	draw_clip(draw, x0, y0, max(x1 - x0, 0), max(y1 - y0, 0))
}

// Icons are single CP437 glyphs centred in their rectangle.
@(private = "file")
render_icon :: proc(h: ^Fill_History, c: ^mu.Command_Icon, draw: Draw) {
	glyph: string
	switch c.id {
	case .NONE, .RESIZE:
		return
	case .CLOSE:
		glyph = "x"
	case .CHECK:
		glyph = "\xfb"
	case .COLLAPSED:
		glyph = "\x10"
	case .EXPANDED:
		glyph = "\x1f"
	}
	x := int(c.rect.x) + (int(c.rect.w) - CELL_W) / 2
	y := int(c.rect.y) + (int(c.rect.h) - CELL_H) / 2
	render_text(h, x, y, glyph, draw)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
