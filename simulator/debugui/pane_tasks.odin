package debugui

import "core:fmt"
import "core:strings"
import "cons32:simulator/debugview"

// The Tasks pane: the kernel's task table as the shell's ps prints it, then the last crash record.
// Both come from the debug view's kernel cache, read once per stop. Without a valid info block
// the pane gives the reason and says what it cannot show.

TASK_STATES := [?]string{"free", "ready", "running", "blocked", "sleeping"}
TASK_PRIORITIES := [?]string{"system", "interactive", "background"}
CRASH_ROWS :: 3

pane_tasks :: proc(ui: ^Ui, v: ^debugview.Debug_View, body: Rect) {
	kernel := debugview.kernel(v)
	if !kernel.valid {
		pane_row(ui, body, 0, fmt.tprintf("no kernel view: %s", kernel.error))
		pane_row(ui, body, 1, "the task table and crash record cannot be shown")
		return
	}
	info := kernel.info
	summary := fmt.tprintf("current task %d  ticks %d  %d tasks", info.current_task, info.ticks, len(kernel.tasks))
	pane_row(ui, body, 0, summary)
	pane_row(ui, body, 1, "ID STATE    PRIORITY    NAME            PAGES")
	room := max(pane_rows(body) - 2 - CRASH_ROWS, 1)
	shown := len(kernel.tasks)
	if shown > room {
		shown = room - 1
		pane_row(ui, body, 2 + shown, fmt.tprintf("... %d more", len(kernel.tasks) - shown))
	}
	for task, index in kernel.tasks[:shown] {
		line := fmt.tprintf(
			"%2s %-8s %-11s %-15s %d",
			fmt.tprintf("%d", task.id), // %2d pads with zeros
			name_of(TASK_STATES[:], task.state),
			name_of(TASK_PRIORITIES[:], task.priority),
			task.name,
			task.heap_pages,
		)
		pane_row(ui, body, 2 + index, line)
	}
	crash_rows(ui, v, body, kernel, 2 + min(room, len(kernel.tasks)))
}

@(private = "file")
name_of :: proc(names: []string, value: u32) -> string {
	return names[value] if int(value) < len(names) else fmt.tprintf("%d", value)
}

@(private = "file")
crash_rows :: proc(ui: ^Ui, v: ^debugview.Debug_View, body: Rect, kernel: debugview.Kernel_State, row: int) {
	c := kernel.crash
	if c.sequence == 0 {
		pane_row(ui, body, row, "last crash: none")
		return
	}
	pane_row(
		ui,
		body,
		row,
		fmt.tprintf("last crash #%d  task %d %s  reason %d  PC %s", c.sequence, c.task, c.name, c.reason, addr_text(v, c.pc)),
	)
	registers := fmt.tprintf(
		"  NPC %08X  FAULT_ADDRESS %08X  DSP %08X  RSP %08X  FP %08X",
		c.npc,
		c.fault_address,
		c.dsp,
		c.rsp,
		c.fp,
	)
	pane_row(ui, body, row + 1, registers)
	b := strings.builder_make(context.temp_allocator)
	strings.write_string(&b, "  backtrace")
	for address in c.backtrace {
		fmt.sbprintf(&b, " %s,", addr_text(v, address))
	}
	if len(c.backtrace) == 0 {
		strings.write_string(&b, " none")
	}
	pane_row(ui, body, row + 2, strings.trim_right(strings.to_string(b), ","))
}
