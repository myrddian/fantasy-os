package debugui

import "core:strings"

// The only way this package puts pixels anywhere. The user interface never calls SDL: the desktop
// adapter (and a later attach mode) supplies a Draw, and the tests supply a Recorder.
//
// All coordinates are window pixels with the origin at the top left. Text is the 8 x 16 font at 1:1,
// one glyph per cell, and the y of a text call is the top of its cell row. Only black and white
// exist: a fill is black or white, rules are black, and inverse text is white glyphs on black.
//
// The procedures take no data parameter, so a caller that needs state puts it in `data`. ui_frame
// sets context.user_ptr to `data` for the duration of the frame, and the procedures read it there.
Draw :: struct {
	// Draws s from cell (x, y), one cell per byte. inverse draws white on black, otherwise black on white.
	text: proc(x, y: int, s: string, inverse: bool),
	// A black 1-pixel line from (x0, y0) to (x1, y1), inclusive. It is horizontal or vertical.
	rule: proc(x0, y0, x1, y1: int),
	// Fills a w x h rectangle with black or white.
	fill: proc(x, y, w, h: int, black: bool),
	// Restricts later drawing to the rectangle. A clip covering the window removes the restriction.
	clip: proc(x, y, w, h: int),
	data: rawptr,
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
recorder_of :: proc() -> ^Recorder {
	return (^Recorder)(context.user_ptr)
}

@(private = "file")
record_text :: proc(x, y: int, s: string, inverse: bool) {
	append(&recorder_of().ops, Op{kind = .Text, x = x, y = y, s = strings.clone(s), flag = inverse})
}

@(private = "file")
record_rule :: proc(x0, y0, x1, y1: int) {
	append(&recorder_of().ops, Op{kind = .Rule, x = x0, y = y0, w = x1, h = y1})
}

@(private = "file")
record_fill :: proc(x, y, w, h: int, black: bool) {
	append(&recorder_of().ops, Op{kind = .Fill, x = x, y = y, w = w, h = h, flag = black})
}

@(private = "file")
record_clip :: proc(x, y, w, h: int) {
	append(&recorder_of().ops, Op{kind = .Clip, x = x, y = y, w = w, h = h})
}
