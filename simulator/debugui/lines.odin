/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import "core:fmt"
import "cons32:simulator/debugview"

// The three bottom lines, top to bottom: the command row, the mouse documentation line (mouse help
// only) and the who line.
//
// Ownership: ui.cmd_line, ui.doc_line and ui.who_line are borrowed strings. They point at constants
// or into ui.cmd_buf, ui.doc_buf and ui.who_buf, which the Ui owns, so they
// stay valid until the next refresh_lines and while the Ui is not moved or copied.

LINE_CAP :: 256

// What is under the pointer, reported by the panes (Task 5) and read by the documentation line.
Hover_Kind :: enum {
	None,
	Disassembly_Line,
	Memory_Word,
	Stack_Word,
	IO_Scroll,
}

// ui_frame clears it at the start of every frame, so a pane calls set_hover while it runs, and
// only for the item under ui.mu's mouse position.
Hover :: struct {
	kind:    Hover_Kind,
	address: u32, // the line's address, or the address a memory or stack word holds, which M opens
}

// Panes MUST call set_hover every frame in which they draw a hoverable item under the pointer: the
// hover is cleared at the start of every frame, so a pane that does not call it leaves the
// documentation line on its default.
set_hover :: proc(ui: ^Ui, kind: Hover_Kind, address: u32) {
	ui.hover = {kind, address}
}

// The presentation rate in frames per second, as the who line shows it. The desktop sets it once a
// second; until the first measurement the who line shows "- fps".
set_fps :: proc(ui: ^Ui, fps: int) {
	ui.fps = max(fps, 0)
}

// Fills doc_line and who_line from the machine. Called by ui_frame when the panes have a view.
refresh_lines :: proc(ui: ^Ui, v: ^debugview.Debug_View) {
	ui.cmd_line = cmd_text(ui)
	ui.doc_line = doc_text(ui)
	ui.who_line = who_text(ui, v)
}

// A pointer over an item says what the buttons do there. Otherwise the default mouse help.
@(private = "file")
doc_text :: proc(ui: ^Ui) -> string {
	switch ui.hover.kind {
	case .Disassembly_Line:
		return fmt.bprintf(
			ui.doc_buf[:],
			"%08X  L toggle breakpoint   M run to here   R menu: Run to here, Toggle breakpoint, Show in memory",
			ui.hover.address,
		)
	case .Memory_Word, .Stack_Word:
		return fmt.bprintf(ui.doc_buf[:], "%08X  M open this address in Memory", ui.hover.address)
	case .IO_Scroll:
		return "Mouse: wheel scrolls I/O state"
	case .None:
	}
	return DEFAULT_DOC_LINE
}

// The command row: the prompt and the typed text while typing, otherwise the last result, which
// stays until the next command or until typing starts.
@(private = "file")
cmd_text :: proc(ui: ^Ui) -> string {
	if ui.cmd.length > 0 || ui.cmd.result_length == 0 {
		return fmt.bprintf(ui.cmd_buf[:], "> %s", string(ui.cmd.text[:ui.cmd.length]))
	}
	return string(ui.cmd.result[:ui.cmd.result_length])
}

// RUN, PAUSED, HALTED or FAULTED (RUN carries (over) or (to) while a target is pending), the
// clock in decimal, the current task's id and name when the kernel is valid, PC and the frame rate.
@(private = "file")
who_text :: proc(ui: ^Ui, v: ^debugview.Debug_View) -> string {
	state := debugview.cpu(v).state
	kernel := debugview.kernel(v)
	status := "RUN"
	switch {
	case state.phase == .Faulted:
		status = "FAULTED"
	case state.phase == .Halted:
		status = "HALTED"
	case v.paused:
		status = "PAUSED"
	case debugview.pending(v):
		status = "RUN (over)" if v.target.kind == .Over else "RUN (to)"
	}
	task := ""
	if kernel.valid {
		task = fmt.tprintf("  task %s", task_text(kernel))
	}
	pc := state.native.ir_address
	place := debugview.resolve(v, pc)
	fps := fmt.tprintf("%d", ui.fps) if ui.fps >= 0 else "-"
	capacity := ""
	if ui.host_max_cpu_mhz > 0 {
		capacity = fmt.tprintf("  HOST_MAX_CPU %.2f MHz", ui.host_max_cpu_mhz)
	}
	return fmt.bprintf(
		ui.who_buf[:],
		"%s  clock %d%s  PC %08X %s  %s fps%s",
		status,
		state.clocks,
		task,
		pc,
		place,
		fps,
		capacity,
	)
}

@(private = "file")
task_text :: proc(kernel: debugview.Kernel_State) -> string {
	id := kernel.info.current_task
	for task in kernel.tasks {
		if task.id == id {
			return fmt.tprintf("%d %s", id, task.name)
		}
	}
	return fmt.tprintf("%d", id)
}

// "xxxxxxxx name+off" for the PC, or just the address when it belongs to nothing. It is allocated
// with context.temp_allocator.
pc_text :: proc(v: ^debugview.Debug_View) -> string {
	return addr_text(v, debugview.cpu(v).state.native.ir_address)
}

// "xxxxxxxx name+off" for any address, in context.temp_allocator.
addr_text :: proc(v: ^debugview.Debug_View, address: u32) -> string {
	if place := debugview.resolve(v, address); place != "" {
		return fmt.tprintf("%08X %s", address, place)
	}
	return fmt.tprintf("%08X", address)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
