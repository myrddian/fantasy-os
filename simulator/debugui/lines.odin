package debugui

import "core:fmt"
import "cons32:simulator/debugview"

// The two bottom lines: the mouse documentation line and the who line.
//
// Ownership: ui.doc_line and ui.who_line are borrowed strings. They point at DEFAULT_DOC_LINE and
// DEFAULT_WHO_LINE, at constants, or into ui.doc_buf and ui.who_buf, which the Ui owns, so they
// stay valid until the next refresh_lines and while the Ui is not moved or copied.

LINE_CAP :: 256

// What is under the pointer, reported by the panes (Task 5) and read by the documentation line.
Hover_Kind :: enum {
	None,
	Disassembly_Line,
	Memory_Word,
	Stack_Word,
}

// ui_frame clears it at the start of every frame, so a pane calls set_hover while it runs, and
// only for the item under ui.mu's mouse position.
Hover :: struct {
	kind:    Hover_Kind,
	address: u32, // the line's address, or the word's address (a stack word's is its slot's address)
}

set_hover :: proc(ui: ^Ui, kind: Hover_Kind, address: u32) {
	ui.hover = {kind, address}
}

// The presentation rate in frames per second, as the who line shows it. The desktop sets it.
set_fps :: proc(ui: ^Ui, fps: int) {
	ui.fps = max(fps, 0)
}

// Fills doc_line and who_line from the machine. Called by ui_frame when the panes have a view.
refresh_lines :: proc(ui: ^Ui, v: ^debugview.Debug_View) {
	ui.doc_line = doc_text(ui)
	ui.who_line = who_text(ui, v)
}

// Typing shows the command being typed. Otherwise a pointer over an item says what the buttons do
// there. Otherwise the last command result shows, and with none, the default.
@(private = "file")
doc_text :: proc(ui: ^Ui) -> string {
	if ui.cmd.length > 0 {
		return fmt.bprintf(ui.doc_buf[:], "> %s_", string(ui.cmd.text[:ui.cmd.length]))
	}
	switch ui.hover.kind {
	case .Disassembly_Line:
		return fmt.bprintf(
			ui.doc_buf[:],
			"%08X  L toggle breakpoint   M run to here   R menu: Run to here, Toggle breakpoint, Show in memory",
			ui.hover.address,
		)
	case .Memory_Word:
		return fmt.bprintf(ui.doc_buf[:], "%08X  M open this address in Memory", ui.hover.address)
	case .Stack_Word:
		return fmt.bprintf(ui.doc_buf[:], "%08X  M open this address in Memory", ui.hover.address)
	case .None:
	}
	if ui.cmd.result_length > 0 {
		return string(ui.cmd.result[:ui.cmd.result_length])
	}
	return DEFAULT_DOC_LINE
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
	return fmt.bprintf(
		ui.who_buf[:],
		"%s  clock %d%s  PC %08X %s  %d fps",
		status,
		state.clocks,
		task,
		pc,
		place,
		ui.fps,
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
	pc := debugview.cpu(v).state.native.ir_address
	if place := debugview.resolve(v, pc); place != "" {
		return fmt.tprintf("%08X %s", pc, place)
	}
	return fmt.tprintf("%08X", pc)
}
