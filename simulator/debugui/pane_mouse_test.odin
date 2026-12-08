/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import "core:fmt"
import "core:testing"
import "cons32:simulator/debugview"
import "cons32:simulator/machine"

// The panes' mouse and keys: breakpoints, run to here and the menu on a disassembly line,
// following the PC, memory edits (Review Focus 4) and opening a word in Memory.

@(test)
disassembly_line_buttons_and_menu :: proc(t: ^testing.T) {
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, fixture("calls")) {
		return
	}
	debugview.step(&b.view, 2)
	bench_frame(&b)

	x, y := cell_point(&b, .Disassembly, 3, 4) // the DUP at 00000006
	bench_frame(&b, {mouse_x = x, mouse_y = y})
	bench_frame(&b, {mouse_x = x, mouse_y = y})
	testing.expect_value(t, b.ui.hover, Hover{.Disassembly_Line, 0x06})
	expect_prefix(t, b.ui.doc_line, "00000006  L toggle breakpoint")
	bench_click(&b, x, y, .Left)
	testing.expect(t, debugview.has_breakpoint(&b.view, 0x06), "left sets a breakpoint")
	testing.expect_value(t, b.ui.cmd_line, "breakpoint set at 00000006")
	expect_prefix(t, pane_text(&b, .Disassembly)[3], "*>00000006") // a breakpoint, and selected
	bench_click(&b, x, y, .Left)
	testing.expect(t, !debugview.has_breakpoint(&b.view, 0x06), "left again clears it")

	x, y = cell_point(&b, .Disassembly, 8, 4) // the RET at 00000010
	bench_click(&b, x, y, .Middle)
	testing.expect(t, debugview.pending(&b.view), "middle runs to the line")
	testing.expect_value(t, b.ui.cmd_line, "running to 00000010")
	debugview.pause(&b.view)

	// Right opens the menu at the pointer. Show in memory opens the line in the Memory pane.
	x, y = cell_point(&b, .Disassembly, 2, 4) // the HALT at 00000004
	bench_click(&b, x, y, .Right)
	bench_frame(&b, {mouse_x = x, mouse_y = y})
	labels := [?]string{"Run to here", "Toggle breakpoint", "Show in memory"}
	points: [len(labels)][2]int
	for label, index in labels {
		found := false
		for op in b.rec.ops {
			if op.kind == .Text && op.s == label {
				points[index], found = {op.x + 2, op.y + CELL_H / 2}, true
			}
		}
		testing.expectf(t, found, "the menu shows %q", label)
	}
	bench_click(&b, points[1].x, points[1].y, .Left)
	testing.expect(t, debugview.has_breakpoint(&b.view, 0x04), "Toggle breakpoint")
	bench_click(&b, x, y, .Right)
	bench_frame(&b, {mouse_x = x, mouse_y = y})
	bench_click(&b, points[2].x, points[2].y, .Left)
	bench_frame(&b)
	expect_prefix(t, pane_text(&b, .Memory)[0], "00000004  00020000 0101030F")
	testing.expect(t, !b.ui.show_memory.pending, "the Memory pane took the request")
	testing.expect_value(t, machine.inspect(&b.system).native.ir_address, 0x02)
}

@(test)
disassembly_follows_the_pc_unless_scrolled :: proc(t: ^testing.T) {
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, fixture("calls")) {
		return
	}
	debugview.step(&b.view, 2)
	bench_frame(&b)
	expect_prefix(t, pane_text(&b, .Disassembly)[0], "  00000000")

	// The wheel moves the pane and holds it, here or anywhere the PC goes, until the next stop.
	x, y := cell_point(&b, .Disassembly, 5, 4)
	bench_frame(&b, {mouse_x = x, mouse_y = y})
	bench_frame(&b, {mouse_x = x, mouse_y = y, wheel = -3})
	expect_prefix(t, pane_text(&b, .Disassembly)[0], "  00000006")
	bench_frame(&b, {mouse_x = x, mouse_y = y, wheel = 1})
	expect_prefix(t, pane_text(&b, .Disassembly)[0], "  00000004")
	bench_frame(&b)
	expect_prefix(t, pane_text(&b, .Disassembly)[0], "  00000004")

	// A step is a new stop. The PC at 00000006 is visible, so the pane stays.
	execute(&b.view, b.ui, "step")
	bench_frame(&b)
	expect_prefix(t, pane_text(&b, .Disassembly)[0], "  00000004")
	testing.expect(t, row_inverse(&b, .Disassembly, 1), "the PC's line")

	// dis holds the pane at its address. The next stop shows the PC again.
	execute(&b.view, b.ui, "dis 14")
	bench_frame(&b)
	testing.expect(t, !b.ui.show_code.pending)
	expect_prefix(t, pane_text(&b, .Disassembly)[0], "  00000014")
	bench_frame(&b)
	expect_prefix(t, pane_text(&b, .Disassembly)[0], "  00000014")
	execute(&b.view, b.ui, "step")
	bench_frame(&b)
	expect_prefix(t, pane_text(&b, .Disassembly)[0], "  00000008")
}

@(test)
memory_edits_write_or_are_refused :: proc(t: ^testing.T) {
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, fixture("calls")) {
		return
	}
	debugview.pause(&b.view)
	execute(&b.view, b.ui, "mem FFFFE0")
	bench_frame(&b)
	memory := pane_text(&b, .Memory)
	expect_prefix(t, memory[0], "00FFFFE0  00000000 00000000")
	outside := "01000000  -------- -------- -------- -------- -------- -------- -------- --------  "
	testing.expect_value(t, memory[1], fmt.tprintf("%soutside RAM: not read", outside))
	clock := machine.inspect(&b.system).clocks

	// A word past the end of RAM: the write is refused with a message and nothing changes.
	x, y := cell_point(&b, .Memory, 1, 10)
	bench_click(&b, x, y, .Left)
	testing.expect(t, b.ui.memory.editing && b.ui.memory.edit_address == 0x01000000, "the click starts an edit")
	testing.expect(t, !b.ui.cmd.active, "typing goes to the edit")
	bench_frame(&b, {text = "12g34z5678"}) // only hex digits are taken
	expect_prefix(t, pane_text(&b, .Memory)[1], "01000000  12345678")
	bench_frame(&b, {text = "\r"})
	testing.expect_value(t, b.ui.cmd_line, "write 01000000 refused: outside RAM (00000000-00FFFFFF); memory unchanged")
	testing.expect(t, !b.ui.memory.editing && b.ui.cmd.active, "the edit ended")
	words, error := debugview.memory(&b.view, 0x00FFFFE0, 8)
	testing.expect_value(t, error, machine.Debug_Error.None)
	for word in words {
		testing.expect_value(t, word, 0)
	}
	delete(words)
	testing.expect_value(t, machine.inspect(&b.system).clocks, clock)

	// A word in RAM: Return writes it, and Escape cancels the next edit.
	x, y = cell_point(&b, .Memory, 0, 10 + 9)
	bench_click(&b, x, y, .Left)
	bench_frame(&b, {text = "44434241"})
	bench_frame(&b, {text = "\b"})
	bench_frame(&b, {text = "1", keys = {.Return}})
	testing.expect_value(t, b.ui.cmd_line, "wrote 44434241 at 00FFFFE4")
	bench_frame(&b)
	expect_prefix(t, pane_text(&b, .Memory)[0], "00FFFFE0  00000000 44434241 00000000")
	expect_contains(t, pane_text(&b, .Memory)[0], " ....ABCD........................")
	bench_click(&b, x, y, .Left)
	bench_frame(&b, {text = "9999\x1b"})
	testing.expect(t, !b.ui.memory.editing, "Escape cancels")
	words, _ = debugview.memory(&b.view, 0x00FFFFE4, 1)
	testing.expect_value(t, words[0], 0x44434241)
	delete(words)
}

@(test)
middle_on_a_memory_or_stack_word_opens_it_in_memory :: proc(t: ^testing.T) {
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, fixture("calls")) {
		return
	}
	debugview.step(&b.view, 3) // the CALL has pushed its return address, and DUP runs next
	bench_frame(&b)

	x, y := cell_point(&b, .Memory, 0, 10 + 9 * 6) // the table pointer 00000014 at 00000018
	bench_frame(&b, {mouse_x = x, mouse_y = y})
	bench_frame(&b, {mouse_x = x, mouse_y = y})
	testing.expect_value(t, b.ui.hover, Hover{.Memory_Word, 0x14})
	bench_click(&b, x, y, .Middle)
	bench_frame(&b)
	expect_prefix(t, pane_text(&b, .Memory)[0], "00000014  DEADBEEF")
	bench_frame(&b, {mouse_x = x, mouse_y = y})
	bench_frame(&b, {mouse_x = x, mouse_y = y, wheel = -2}) // two rows down
	expect_prefix(t, pane_text(&b, .Memory)[0], "00000054  ")

	stacks := pane_text(&b, .Stacks)
	row := expect_row(t, stacks, "  0  00000003")
	x, y = cell_point(&b, .Stacks, row, 6)
	bench_frame(&b, {mouse_x = x, mouse_y = y})
	bench_frame(&b, {mouse_x = x, mouse_y = y})
	testing.expect_value(t, b.ui.hover, Hover{.Stack_Word, 0x03})
	testing.expect_value(t, b.ui.doc_line, "00000003  M open this address in Memory")
	bench_click(&b, x, y, .Middle)
	bench_frame(&b)
	expect_prefix(t, pane_text(&b, .Memory)[0], "00000000  01100301")
	// CALL sets no FP, but its return address on the return stack is still in the chain.
	expect_row(t, pane_text(&b, .Stacks), "  #0  FP --------  return ")
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
