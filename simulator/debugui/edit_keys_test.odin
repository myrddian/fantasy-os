/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import "core:testing"

// The editors' typing rule (edit_keys.odin): Backspace, Return and Escape act once per press,
// whether a press arrives as a key edge, a text byte or both, and a held key's repeats as text.

@(private = "file")
expect_events :: proc(t: ^testing.T, ui: ^Ui, in_: Input, want: []Edit_Event, loc := #caller_location) {
	got := edit_events(ui, in_)
	if testing.expectf(t, len(got) == len(want), "got %v, want %v", got, want, loc = loc) {
		for event, index in got {
			testing.expect_value(t, event, want[index], loc = loc)
		}
	}
}

@(test)
edit_keys_count_each_press_once :: proc(t: ^testing.T) {
	ui := new(Ui)
	defer free(ui)
	defer free_all(context.temp_allocator)
	ui_init(ui)

	// An edge and its byte in one frame are one press. Other bytes and characters keep their order.
	expect_events(t, ui, {keys = {.Backspace}, text = "a\bb"}, {{.None, 'a'}, {.None, 'b'}, {.Backspace, 0}})
	expect_events(t, ui, {keys = {.Return, .Escape}, text = "\r\x1b\n"}, {{.Return, 0}, {.Escape, 0}})
	// Without an edge, bytes are presses: 127 is Backspace, 27 Escape, 10 and 13 Return.
	expect_events(t, ui, {text = "\x7f\x1bz\x01\n"}, {{.Backspace, 0}, {.Escape, 0}, {.None, 'z'}, {.Return, 0}})
	// A key held since the last frame has no edge, so its repeat bytes count.
	ui.prev_keys = {.Backspace}
	expect_events(t, ui, {keys = {.Backspace}, text = "\b\b"}, {{.Backspace, 0}, {.Backspace, 0}})
	expect_events(t, ui, {keys = {.Backspace}}, {})
}

@(test)
both_editors_take_backspace_return_and_escape_once :: proc(t: ^testing.T) {
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, fixture("calls")) {
		return
	}
	// The command line: an adapter that sends Backspace as an edge and a byte deletes one character.
	bench_frame(&b, {text = "abc"})
	bench_frame(&b, {keys = {.Backspace}, text = "\b"})
	testing.expect_value(t, b.ui.cmd_line, "> ab")
	bench_frame(&b, {keys = {.Escape}, text = "\x1b"})
	testing.expect_value(t, b.ui.cmd_line, "> ")
	bench_frame(&b, {text = "x\x1b"})
	testing.expect_value(t, b.ui.cmd.length, 0)

	// The memory edit, by the same rule.
	x, y := cell_point(&b, .Memory, 0, 10)
	bench_click(&b, x, y, .Left)
	bench_frame(&b, {text = "1234"})
	bench_frame(&b, {keys = {.Backspace}, text = "\b"})
	expect_prefix(t, pane_text(&b, .Memory)[0], "00000000  123_____")
	bench_frame(&b, {keys = {.Escape}, text = "\x1b"})
	testing.expect(t, !b.ui.memory.editing && b.ui.cmd.active, "Escape ends the edit")
	bench_click(&b, x, y, .Left)
	bench_frame(&b, {text = "AB"})
	bench_frame(&b, {keys = {.Return}, text = "\r"})
	testing.expect_value(t, b.ui.cmd_line, "wrote 000000AB at 00000000")
	testing.expect_value(t, b.ui.cmd.length, 0) // the byte did not reach the command line
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
