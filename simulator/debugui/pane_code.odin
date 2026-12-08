/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import "core:fmt"
import "core:strings"
import "cons32:native"
import "cons32:simulator/debugview"
import "cons32:simulator/machine"
import mu "vendor:microui"

// The Disassembly pane (docs/adr/0014-host-debugger.md, "The look"). One line per instruction:
//
//	* 00000002  10FE 0014 0000    CALL.long 0x00000014    ; main+8  -> count+0
//
// the breakpoint gutter (`*`), the address, the instruction's slots, the disassembler's text, then
// after `;` the line's name+off and, after `->`, the symbol of a JMP, JZ or CALL target, or of a
// LIT whose value is exactly where a symbol starts. The current instruction is inverse. A first
// row says what the pane cannot show: a halted or faulted machine, the PC on data or outside RAM.
//
// Following. On every stop (paused, halted or faulted) the pane keeps the PC in view: when the PC
// is not on one of its lines other than the last, the PC's line becomes the first. While the
// machine runs the pane stays where it is. Turning the wheel over the pane, or the dis command,
// holds the pane where the user put it; it follows again at the first stop after the machine has
// run, for example after a step, an over, a go or a run that stopped. The wheel moves one line
// per notch toward higher addresses, and one slot per notch back, because instructions cannot be
// decoded backwards; a line that starts inside an instruction shows how its slots decode.
//
// Mouse: left toggles a breakpoint, middle runs to the line, right opens the menu. Each runs the
// command-line command of the same action, so the result lands in the command row. Left and right
// also select the line, which the To button runs to. The selected line has `>` in the gutter's
// second column, because inverse video already marks the current instruction.

Code_Pane :: struct {
	top:           u32, // the first line's address
	started:       bool, // the first frame has shown the PC
	held:          bool, // the wheel or dis placed the pane
	held_clock:    u64, // the clock when it was placed
	menu:          u32, // the line the menu was opened on
	selected:      u32, // the line a left or right click last marked, while has_selection
	has_selection: bool,
	symbol_details: bool,
	symbol_pinned:  bool,
	symbol_address: u32,
}

CODE_MENU :: "Disassembly menu"
CODE_MENU_W :: 20 * CELL_W

pane_code :: proc(ui: ^Ui, v: ^debugview.Debug_View, body: Rect) {
	state := debugview.cpu(v).state
	notice := code_notice(v, state)
	first := 1 if notice != "" else 0
	pane_row(ui, body, 0, notice)
	if ui.code.symbol_details {
		first += pane_symbol_details(ui, v, body, first, state.native.ir_address)
	}
	rows := pane_rows(body) - first
	code_place(ui, v, body, state)
	if !ui.code.held && (is_stopped(v, state) || !ui.code.started) {
		code_follow(ui, v, state.native.ir_address, rows)
	}
	ui.code.started = true

	lines := debugview.code(v, ui.code.top, rows)
	if len(lines) == 0 {
		pane_row(ui, body, first, fmt.tprintf("%08X is outside RAM: no code is read there", ui.code.top))
	}
	for line, index in lines {
		text := code_text(v, line)
		if ui.code.has_selection && line.address == ui.code.selected {
			text = fmt.tprintf("%s>%s", text[:1], text[2:])
		}
		pane_row(ui, body, first + index, text, line.current)
	}
	code_mouse(ui, v, body, lines, first)
	code_menu(ui, v)
}

// The dis command and the wheel, which hold the pane where they put it.
@(private = "file")
code_place :: proc(ui: ^Ui, v: ^debugview.Debug_View, body: Rect, state: machine.State) {
	clock := state.clocks
	if ui.show_code.pending {
		ui.show_code.pending = false
		ui.code.top = ui.show_code.address &~ 1
		ui.code.held, ui.code.held_clock = true, clock
	}
	if n := wheel_rows(ui, body); n > 0 {
		lines := debugview.code(v, ui.code.top, n + 1)
		if len(lines) > n {
			ui.code.top = lines[n].address
		}
		ui.code.held, ui.code.held_clock = true, clock
	} else if n < 0 {
		ui.code.top = ui.code.top - u32(-native.SLOT_BYTES * n) if ui.code.top >= u32(-native.SLOT_BYTES * n) else 0
		ui.code.held, ui.code.held_clock = true, clock
	}
	if ui.code.held && is_stopped(v, state) && clock != ui.code.held_clock {
		ui.code.held = false
	}
}

// Keeps the PC on a line other than the last of rows lines, or makes it the first.
@(private = "file")
code_follow :: proc(ui: ^Ui, v: ^debugview.Debug_View, pc: u32, rows: int) {
	lines := debugview.code(v, ui.code.top, rows)
	for line, index in lines {
		if line.address == pc && (index < len(lines) - 1 || len(lines) == 1) {
			return
		}
	}
	ui.code.top = pc &~ 1
}

// What the pane cannot show, or "".
@(private = "file")
code_notice :: proc(v: ^debugview.Debug_View, state: machine.State) -> string {
	pc := state.native.ir_address
	switch {
	case state.phase == .Faulted:
		return fmt.tprintf("FAULTED (%v) at %08X: the machine cannot run", state.fault, pc)
	case state.phase == .Halted:
		return fmt.tprintf("HALTED at %08X: the machine cannot run", pc)
	case !state.native.mode:
		return "not in native mode: there is no native PC to show"
	}
	at_pc := debugview.code(v, pc, 1)
	if len(at_pc) == 0 {
		return fmt.tprintf("PC %08X is outside RAM: no code is read there", pc)
	}
	if !at_pc[0].instruction.valid {
		return fmt.tprintf("PC %08X holds data (%s), not an instruction", pc, at_pc[0].text)
	}
	return ""
}

// One line in the format above, in context.temp_allocator.
code_text :: proc(v: ^debugview.Debug_View, line: debugview.Code_Line) -> string {
	mark := "*" if line.breakpoint else " "
	slots := fmt.tprintf("%04X", line.slots[0])
	switch len(line.slots) {
	case 2:
		slots = fmt.tprintf("%04X %04X", line.slots[0], line.slots[1])
	case 3:
		slots = fmt.tprintf("%04X %04X %04X", line.slots[0], line.slots[1], line.slots[2])
	}
	comment := line.symbol
	if target := operand_symbol(v, line); target != "" {
		comment = fmt.tprintf("%s  -> %s", comment, target) if comment != "" else fmt.tprintf("-> %s", target)
	}
	if comment == "" {
		return fmt.tprintf("%s %08X  %-17s  %s", mark, line.address, slots, line.text)
	}
	return fmt.tprintf("%s %08X  %-17s  %-18s  ; %s", mark, line.address, slots, line.text, comment)
}

// The symbol of a code or data address in the operand: any JMP, JZ or CALL target, and a LIT
// value that is exactly the start of a symbol, which is how code takes a function's address.
@(private = "file")
operand_symbol :: proc(v: ^debugview.Debug_View, line: debugview.Code_Line) -> string {
	operand, has := line.instruction.operand.?
	if !line.instruction.valid || !has {
		return ""
	}
	op := line.instruction.op
	place := debugview.resolve(v, operand)
	switch {
	case native.operand_kind(op) == .Address:
		return place
	case op == .LIT && strings.has_suffix(place, "+0"):
		return place
	}
	return ""
}

@(private = "file")
code_mouse :: proc(ui: ^Ui, v: ^debugview.Debug_View, body: Rect, lines: []debugview.Code_Line, first: int) {
	row, _, over := pointer_cell(ui, body)
	index := row - first
	if !over || index < 0 || index >= len(lines) {
		return
	}
	address := lines[index].address
	set_hover(ui, .Disassembly_Line, address)
	switch {
	case pressed(ui, .LEFT):
		ui.code.selected, ui.code.has_selection = address, true
		code_command(ui, v, "toggle", address)
	case pressed(ui, .MIDDLE):
		code_command(ui, v, "go", address)
	case pressed(ui, .RIGHT):
		ui.code.selected, ui.code.has_selection = address, true
		ui.code.menu = address
		mu.open_popup(&ui.mu, CODE_MENU)
	}
}

// Runs the command line's go, mem, or break or clear (toggle) at address.
@(private = "file")
code_command :: proc(ui: ^Ui, v: ^debugview.Debug_View, name: string, address: u32) {
	name := name
	if name == "toggle" {
		name = "clear" if debugview.has_breakpoint(v, address) else "break"
	}
	set_result(ui, execute(v, ui, fmt.tprintf("%s %08X", name, address)))
}

// The right-button menu, a microui popup at the pointer that may overflow the pane.
@(private = "file")
code_menu :: proc(ui: ^Ui, v: ^debugview.Debug_View) {
	ctx := &ui.mu
	if !mu.begin_popup(ctx, CODE_MENU) {
		return
	}
	menu := mu.get_current_container(ctx)
	mu.draw_box(ctx, menu.rect, BLACK)
	mu.layout_row(ctx, {CODE_MENU_W}, 0)
	name := ""
	if .SUBMIT in mu.button(ctx, "Run to here") {
		name = "go"
	}
	if .SUBMIT in mu.button(ctx, "Toggle breakpoint") {
		name = "toggle"
	}
	if .SUBMIT in mu.button(ctx, "Show in memory") {
		name = "mem"
	}
	if .SUBMIT in mu.button(ctx, "Symbol details") {
		name = "sym"
	}
	if name != "" {
		code_command(ui, v, name, ui.code.menu)
		menu.open = false
	}
	mu.end_popup(ctx)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
