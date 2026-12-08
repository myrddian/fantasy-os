/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import "core:strings"

// The only way this package puts pixels anywhere. The user interface never calls SDL: the desktop
// adapter (and a later attach mode) supplies a Draw, and the tests supply a Recorder.
//
// All coordinates are window pixels with the origin at the top left. Text is the 8 x 16 font at 1:1,
// one glyph per cell, and the y of a text call is the top of its cell row. Only black and white
// exist: a fill is black or white, rules are black, and inverse text is white glyphs on black.
//
// Every procedure takes `data` first, so an implementation keeps its state there and nothing
// depends on context.user_ptr. Call them through the draw_* helpers below.
//
// Inverse video (the only way a selection, a pressed button or a current line is marked): a region
// filled black has its text drawn with inverse = true, so the glyphs are white on black. Hovered and
// focused controls change their 1-pixel border instead and never fill.
Draw :: struct {
	// Draws s from cell (x, y), one cell per byte. inverse draws white on black, otherwise black on white.
	text: proc(data: rawptr, x, y: int, s: string, inverse: bool),
	// A black 1-pixel line from (x0, y0) to (x1, y1), inclusive. It is horizontal or vertical.
	rule: proc(data: rawptr, x0, y0, x1, y1: int),
	// Fills a w x h rectangle with black or white.
	fill: proc(data: rawptr, x, y, w, h: int, black: bool),
	// Restricts later drawing to the rectangle. A clip covering the window removes the restriction.
	clip: proc(data: rawptr, x, y, w, h: int),
	data: rawptr,
}

draw_text :: proc(d: Draw, x, y: int, s: string, inverse: bool) {
	d.text(d.data, x, y, s, inverse)
}

draw_rule :: proc(d: Draw, x0, y0, x1, y1: int) {
	d.rule(d.data, x0, y0, x1, y1)
}

draw_fill :: proc(d: Draw, x, y, w, h: int, black: bool) {
	d.fill(d.data, x, y, w, h, black)
}

draw_clip :: proc(d: Draw, x, y, w, h: int) {
	d.clip(d.data, x, y, w, h)
}

Op_Kind :: enum {
	Text,
	Rule,
	Fill,
	Clip,
}

// One recorded drawing call. For a rule, (x, y) is the start and (w, h) holds the end point (x1, y1).
Op :: struct {
	kind:    Op_Kind,
	x, y:    int,
	w, h:    int,
	s:       string,
	flag:    bool, // inverse for text, black for a fill
}

// A Draw that records every call, for tests. Free it with recorder_destroy.
Recorder :: struct {
	ops: [dynamic]Op,
}

recorder_draw :: proc(r: ^Recorder) -> Draw {
	return Draw{text = record_text, rule = record_rule, fill = record_fill, clip = record_clip, data = r}
}

recorder_destroy :: proc(r: ^Recorder) {
	recorder_reset(r)
	delete(r.ops)
}

recorder_reset :: proc(r: ^Recorder) {
	for op in r.ops {
		delete(op.s)
	}
	clear(&r.ops)
}

@(private = "file")
record_text :: proc(data: rawptr, x, y: int, s: string, inverse: bool) {
	append(&(^Recorder)(data).ops, Op{kind = .Text, x = x, y = y, s = strings.clone(s), flag = inverse})
}

@(private = "file")
record_rule :: proc(data: rawptr, x0, y0, x1, y1: int) {
	append(&(^Recorder)(data).ops, Op{kind = .Rule, x = x0, y = y0, w = x1, h = y1})
}

@(private = "file")
record_fill :: proc(data: rawptr, x, y, w, h: int, black: bool) {
	append(&(^Recorder)(data).ops, Op{kind = .Fill, x = x, y = y, w = w, h = h, flag = black})
}

@(private = "file")
record_clip :: proc(data: rawptr, x, y, w, h: int) {
	append(&(^Recorder)(data).ops, Op{kind = .Clip, x = x, y = y, w = w, h = h})
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
