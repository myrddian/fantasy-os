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

@(test)
disassembly_can_show_export_and_elf_details :: proc(t: ^testing.T) {
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, "build/kernel.c32n", with_disk = true) {
		return
	}
	if !testing.expect_value(t, machine.load_kernel_object(&b.system, "build/kernel.o"), machine.Object_Error.None) {
		return
	}
	debugview.advance(&b.view, BOOT_CLOCKS)
	expect_contains(t, execute(&b.view, b.ui, "sym @TaskRun"), "symbol details at ")
	bench_frame(&b)
	code := pane_text(&b, .Disassembly)
	expect_contains(t, code[0], "TaskRun+0  Function")
	expect_contains(t, code[1], "shim ")
	expect_prefix(t, code[2], "  ELF .text+")
	testing.expect_value(t, execute(&b.view, b.ui, "sym off"), "symbol details hidden")
	testing.expect(t, !b.ui.code.symbol_details)
}

// Each pane's drawn text in the states of Review Focus 2: a running kernel, a paused bare
// program, a halted and a faulted machine, the PC on data and an invalid info block.

@(test)
panes_on_a_paused_bare_program :: proc(t: ^testing.T) {
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, fixture("calls")) {
		return
	}
	debugview.step(&b.view, 2) // LIT 3 has run, and the CALL is dispatched
	debugview.set_breakpoint(&b.view, 0x06)
	bench_frame(&b)

	code := pane_text(&b, .Disassembly)
	testing.expect_value(t, code[0], "  00000000  0301               LIT.short 0x00000003")
	testing.expect_value(t, code[1], "  00000002  0110               CALL.short 0x00000006")
	testing.expect_value(t, code[2], "  00000004  0000               HALT")
	testing.expect_value(t, code[3], "* 00000006  0002               DUP")
	testing.expect_value(t, code[9], "  00000012  FFFF               .half 0xFFFF")
	testing.expect_value(t, code[10], "  00000014  BEEF               .half 0xBEEF")
	testing.expect(t, row_inverse(&b, .Disassembly, 1), "the current instruction is inverse")
	testing.expect(t, !row_inverse(&b, .Disassembly, 0) && !row_inverse(&b, .Disassembly, 3))

	cpu := pane_text(&b, .CPU)
	expect_prefix(t, cpu[0], "PHASE ")
	expect_contains(t, cpu[0], "  FAULT None  MODE native")
	expect_row(t, cpu, "IR_ADDRESS 00000002")
	expect_row(t, cpu, "NPC ")
	expect_row(t, cpu, "DSP ")
	expect_row(t, cpu, "DS_LIMIT ")
	expect_row(t, cpu, "RS_BASE ")
	expect_row(t, cpu, "FP  ")
	expect_row(t, cpu, "FAULT_VECTOR 0  FAULT_ADDRESS 00000000")
	expect_row(t, cpu, "TRAP FRAME  none")

	memory := pane_text(&b, .Memory)
	expect_prefix(t, memory[0], "00000000  01100301 00020000 0101030F FB100006 FFFF0011 DEADBEEF 00000014 00000000")
	expect_prefix(t, memory[1], "00000020  00000000 00000000 00000000 00000000 00000000 00000000 00000000 00000000")
	expect_contains(t, memory[1], " ................................")
	stacks := pane_text(&b, .Stacks)
	expect_prefix(t, stacks[0], "DATA STACK  depth 1")
	expect_prefix(t, stacks[1], "  0  00000003")
	expect_row(t, stacks, "BACKTRACE")

	tasks := pane_text(&b, .Tasks)
	expect_prefix(t, tasks[0], "no kernel view: no CONS-32 kernel")
	expect_row(t, tasks, "task table and crash record cannot be shown")
}

@(test)
panes_on_a_halted_and_a_faulted_machine :: proc(t: ^testing.T) {
	b: Bench
	if !bench_open(t, &b, fixture("calls")) {
		bench_close(&b)
		return
	}
	testing.expect_value(t, debugview.advance(&b.view, 100_000), debugview.Stop.Halted)
	bench_frame(&b)
	expect_prefix(t, pane_text(&b, .Disassembly)[0], "HALTED at 00000004")
	expect_prefix(t, pane_text(&b, .CPU)[0], "PHASE Halted")
	bench_close(&b)

	b = {}
	defer bench_close(&b)
	if !bench_open(t, &b, fixture("trap")) {
		return
	}
	debugview.step(&b.view, 1)
	debugview.step_over(&b.view)
	testing.expect_value(t, debugview.advance(&b.view, 10_000), debugview.Stop.Faulted)
	bench_frame(&b)
	code := pane_text(&b, .Disassembly)
	expect_prefix(t, code[0], "FAULTED (")
	expect_contains(t, code[0], "the machine cannot run")
	expect_prefix(t, pane_text(&b, .CPU)[0], "PHASE Faulted  FAULT ")
	expect_row(t, pane_text(&b, .Stacks), "BACKTRACE")
	expect_prefix(t, pane_text(&b, .Tasks)[0], "no kernel view")
}

@(test)
panes_with_the_pc_on_data_and_an_invalid_info_block :: proc(t: ^testing.T) {
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, fixture("calls")) {
		return
	}
	debugview.step(&b.view, 2)
	testing.expect_value(t, debugview.write_word(&b.view, 0, 0xDEADBEEF), machine.Debug_Error.None)
	testing.expect_value(t, debugview.write_word(&b.view, machine.KERNEL_INFO_ADDRESS, machine.KERNEL_MAGIC),
		machine.Debug_Error.None)
	testing.expect_value(t, debugview.write_word(&b.view, machine.KERNEL_INFO_ADDRESS + 4, 3),
		machine.Debug_Error.None)
	bench_frame(&b)

	code := pane_text(&b, .Disassembly)
	testing.expect_value(t, code[0], "PC 00000002 holds data (.half 0xDEAD), not an instruction")
	row := expect_row(t, code, "  00000002  DEAD               .half 0xDEAD")
	testing.expect(t, row_inverse(&b, .Disassembly, row), "the current word is inverse")
	expect_row(t, pane_text(&b, .CPU), "IR_ADDRESS 00000002")
	tasks := pane_text(&b, .Tasks)
	expect_prefix(t, tasks[0], "no kernel view: unsupported kernel interface version")
	expect_row(t, tasks, "task table and crash record cannot be shown")
}

@(test)
panes_on_a_running_kernel :: proc(t: ^testing.T) {
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, "build/kernel.c32n", with_disk = true) {
		return
	}
	testing.expect_value(t, debugview.advance(&b.view, BOOT_CLOCKS), debugview.Stop.Budget)
	// Boot can still be loading the shell. Afterward, timer ticks can briefly wake the idle task.
	// Wait for the parked state rather than sampling a fixed clock.
	for _ in 0 ..< 1_000 {
		if machine.inspect(&b.system).phase == .Interrupt_Wait {
			break
		}
		debugview.advance(&b.view, 10_000)
	}
	if !testing.expect(t, machine.inspect(&b.system).phase == .Interrupt_Wait) {
		return
	}
	bench_frame(&b)

	tasks := pane_text(&b, .Tasks)
	expect_prefix(t, tasks[0], "current task ")
	header := expect_row(t, tasks, "ID STATE    PRIORITY    NAME            PAGES")
	expect_prefix(t, tasks[header + 1], " 0 ")
	expect_contains(t, tasks[header + 1], "idle")
	expect_row(t, tasks, "last crash")

	code := pane_text(&b, .Disassembly)
	expect_contains(t, code[0], "WAITIRQ") // the booted kernel is parked in its idle loop
	testing.expect(t, row_inverse(&b, .Disassembly, 0), "the PC's line is shown inverse")
	expect_row(t, pane_text(&b, .CPU), "MODE native")
	expect_prefix(t, pane_text(&b, .Stacks)[0], "DATA STACK  depth ")

	// A kernel function that calls another shows the callee's symbol after the line's own.
	execute(&b.view, b.ui, "dis TaskRun")
	bench_frame(&b)
	code = pane_text(&b, .Disassembly)
	expect_contains(t, code[0], "; TaskRun+0")
	expect_row(t, code, "  -> ")
	testing.expect(t, !b.ui.show_code.pending, "the pane took the dis request")
}

@(test)
panes_survive_tiny_and_huge_windows :: proc(t: ^testing.T) {
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, fixture("calls")) {
		return
	}
	debugview.step(&b.view, 2)
	sizes := [][2]int{{0, 0}, {1, 1}, {10, 10}, {100, 30}, {639, 399}, {640, 400}, {4000, 3000}}
	for s in sizes {
		recorder_reset(&b.rec)
		input := Input{mouse_x = s.x / 2, mouse_y = s.y / 4, buttons = {.Right}, wheel = -1}
		ui_frame(b.ui, input, s.x, s.y, default_panes(&b.view), recorder_draw(&b.rec))
	}
	testing.expect_value(t, machine.inspect(&b.system).native.ir_address, 0x02)
}

@(test)
cpu_pane_shows_the_trap_frame_while_a_trap_is_delivered :: proc(t: ^testing.T) {
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, fixture("handler")) {
		return
	}
	debugview.step(&b.view, 4) // to the CALL at 0000000E, with the handler installed
	testing.expect_value(t, debugview.step_over(&b.view), debugview.Stop.Running)
	testing.expect_value(t, debugview.advance(&b.view, 10_000), debugview.Stop.Trapped)
	recorder_reset(&b.rec)
	ui_frame(b.ui, {}, 1600, 1200, default_panes(&b.view), recorder_draw(&b.rec))
	cpu := pane_text(&b, .CPU)
	expect_row(t, cpu, "IR_ADDRESS 0000001A")
	frame := expect_row(t, cpu, "TRAP FRAME  STATUS 1  REASON ")
	if frame >= 0 {
		expect_prefix(t, cpu[frame + 1], "  PC 00000016  NPC 00000018")
	}
	expect_row(t, cpu, "  DS_LIMIT ")
	expect_row(t, cpu, "  IE ")
}

@(test)
stacks_pane_shows_a_deep_stack_top_first_and_counts_the_rest :: proc(t: ^testing.T) {
	b: Bench
	defer bench_close(&b)
	if !bench_open(t, &b, fixture("push")) {
		return
	}
	debugview.step(&b.view, 2 + 4 * 19) // twenty values, 19 on top
	bench_frame(&b)
	stacks := pane_text(&b, .Stacks)
	expect_prefix(t, stacks[0], "DATA STACK  depth 20  ")
	testing.expect_value(t, stacks[1], "  0  00000013")
	testing.expect_value(t, stacks[2], "  1  00000012")
	shown := pane_rows(pane_body(b.ui.layout.panes[.Stacks])) / 2 - 1
	testing.expect_value(t, stacks[1 + shown], fmt.tprintf("  ... %d more", 20 - shown))

	// Past the 256 entries data_stack reads, the count is a lower bound.
	debugview.step(&b.view, 4 * 280)
	bench_frame(&b)
	stacks = pane_text(&b, .Stacks)
	expect_prefix(t, stacks[0], "DATA STACK  depth 300  ")
	testing.expect_value(t, stacks[1], "  0  0000012B")
	testing.expect_value(t, stacks[1 + shown], fmt.tprintf("  ... at least %d more", 256 - shown))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
