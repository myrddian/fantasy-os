/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import "core:fmt"
import "cons32:simulator/debugview"

// The Stacks pane: the data stack from the top, on-chip entries included, then the caller chain
// from the return stack as a backtrace, innermost first, each with its symbol. A function without
// a frame (ADR 0034) shows its return address with no FP. The data stack gets at most half
// the rows, and what does not fit is counted ("at least" when the read was capped). Middle on a
// data stack entry opens the address it holds in Memory. Outside native mode there is no stack to
// show, and the pane says so.

pane_stacks :: proc(ui: ^Ui, v: ^debugview.Debug_View, body: Rect) {
	n := debugview.cpu(v).state.native
	if !n.mode {
		pane_row(ui, body, 0, "not in native mode: there is no data stack or frame chain")
		return
	}
	rows := pane_rows(body)
	entries := debugview.data_stack(v)
	depth := (n.ds_base - n.dsp) / 4 if n.ds_base > n.dsp else 0
	pane_row(ui, body, 0, fmt.tprintf("DATA STACK  depth %d  DSP %08X  DS_BASE %08X", depth, n.dsp, n.ds_base))
	shown := min(len(entries), max(rows / 2 - 1, 1))
	if len(entries) == 0 {
		pane_row(ui, body, 1, "  empty")
		shown = 1
	}
	for entry, index in entries[:min(shown, len(entries))] {
		pane_row(ui, body, 1 + index, fmt.tprintf("  %d  %08X %s", index, entry.value, entry.symbol))
	}
	row := 1 + shown
	if hidden := len(entries) - shown; hidden > 0 {
		// data_stack reads at most MAX_STACK_ENTRIES, so a deeper stack hides more than it counts.
		more := "at least " if u32(len(entries)) < depth else ""
		pane_row(ui, body, row, fmt.tprintf("  ... %s%d more", more, hidden))
		row += 1
	}
	stack_mouse(ui, v, body, entries[:min(shown, len(entries))])

	frames := debugview.backtrace(v)
	pane_row(ui, body, row, fmt.tprintf("BACKTRACE  FP %08X", debugview.cpu(v).fp))
	if len(frames) == 0 {
		pane_row(ui, body, row + 1, "  no frames: no return address on the return stack")
	}
	for frame, index in frames {
		fp := fmt.tprintf("%08X", frame.frame.fp) if frame.frame.fp != 0 else "--------"
		text := fmt.tprintf("  #%d  FP %s  return %08X %s", index, fp, frame.frame.return_address, frame.symbol)
		pane_row(ui, body, row + 1 + index, text)
	}
}

@(private = "file")
stack_mouse :: proc(ui: ^Ui, v: ^debugview.Debug_View, body: Rect, shown: []debugview.Stack_Entry) {
	row, _, over := pointer_cell(ui, body)
	if !over || row < 1 || row > len(shown) {
		return
	}
	value := shown[row - 1].value
	set_hover(ui, .Stack_Word, value)
	if pressed(ui, .MIDDLE) {
		set_result(ui, execute(v, ui, fmt.tprintf("mem %08X", value)))
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
