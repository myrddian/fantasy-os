package debugui

import mu "vendor:microui"

// Turns a frame into Draw calls: the pane chrome (borders, titles, the two bottom lines) from the
// layout, then microui's command list for the pane bodies.

render_frame :: proc(ui: ^Ui, draw: Draw) {
	draw.clip(0, 0, ui.width, ui.height)
	draw.fill(0, 0, ui.width, ui.height, false)
	for p in Pane {
		render_pane_chrome(ui.layout.panes[p], pane_title(p), draw)
	}
	render_commands(&ui.mu, ui.width, ui.height, draw)
	draw.clip(0, 0, ui.width, ui.height)
	render_bottom_lines(ui, draw)
}

@(private = "file")
render_pane_chrome :: proc(r: Rect, title: string, draw: Draw) {
	if r.w < 2 || r.h < 2 {
		return
	}
	x1, y1 := r.x + r.w - 1, r.y + r.h - 1
	draw.rule(r.x, r.y, x1, r.y)
	draw.rule(r.x, y1, x1, y1)
	draw.rule(r.x, r.y, r.x, y1)
	draw.rule(x1, r.y, x1, y1)
	cells := (r.w - 2 * BORDER) / CELL_W
	if cells > 0 && r.h >= 2 * BORDER + CELL_H {
		draw.text(r.x + BORDER, r.y + BORDER, title[:min(len(title), cells)], false)
	}
	if r.h >= 2 * BORDER + TITLE_H {
		draw.rule(r.x + BORDER, r.y + BORDER + CELL_H, x1 - BORDER, r.y + BORDER + CELL_H)
	}
}

@(private = "file")
render_bottom_lines :: proc(ui: ^Ui, draw: Draw) {
	cells := ui.width / CELL_W
	top := ui.height - BOTTOM_H
	if cells <= 0 || top < 0 {
		return
	}
	draw.text(0, top, ui.doc_line[:min(len(ui.doc_line), cells)], false)
	draw.text(0, top + CELL_H, ui.who_line[:min(len(ui.who_line), cells)], false)
}

// Black or white from a microui colour. Only these two ever reach Draw.
@(private = "file")
is_black :: proc(c: mu.Color) -> bool {
	return int(c.r) + int(c.g) + int(c.b) < 3 * 128
}

@(private = "file")
render_commands :: proc(ctx: ^mu.Context, w, h: int, draw: Draw) {
	cmd: ^mu.Command
	for mu.next_command(ctx, &cmd) {
		switch c in cmd.variant {
		case ^mu.Command_Jump:
		case ^mu.Command_Clip:
			render_clip(c.rect, w, h, draw)
		case ^mu.Command_Rect:
			if c.color.a != 0 {
				draw.fill(int(c.rect.x), int(c.rect.y), int(c.rect.w), int(c.rect.h), is_black(c.color))
			}
		case ^mu.Command_Text:
			draw.text(int(c.pos.x), int(c.pos.y), c.str, !is_black(c.color))
		case ^mu.Command_Icon:
			render_icon(c, draw)
		}
	}
}

// microui's "unclipped" rectangle is huge. The window is the real limit.
@(private = "file")
render_clip :: proc(r: mu.Rect, w, h: int, draw: Draw) {
	x0, y0 := max(int(r.x), 0), max(int(r.y), 0)
	x1, y1 := min(int(r.x) + int(r.w), w), min(int(r.y) + int(r.h), h)
	draw.clip(x0, y0, max(x1 - x0, 0), max(y1 - y0, 0))
}

// Icons are single CP437 glyphs centred in their rectangle.
@(private = "file")
render_icon :: proc(c: ^mu.Command_Icon, draw: Draw) {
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
	draw.text(x, y, glyph, !is_black(c.color))
}
