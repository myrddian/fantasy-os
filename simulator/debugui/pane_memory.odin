/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import "core:fmt"
import "core:strings"
import "cons32:simulator/debugview"

// The Memory pane: rows of eight words, in hex and then as ASCII in address order.
//
//	00001000  44434241 00000000 ... (eight words)  ABCD............................
//
// Only RAM is read, so a word outside it, a device register included, shows as -------- and a row
// with no word in RAM says so. The pane opens at 00000000 and at every mem command or Show in
// memory, aligned down to a word, and the wheel moves it a row per notch.
//
// Edits. Left on a word starts an edit of it, drawn inverse. Hex digits fill it, Backspace deletes,
// Return writes and Escape cancels, by the typing rule of edit_keys.odin, and a left click anywhere
// else cancels too. While an edit is open the command line takes no typing. The
// write goes through debugview's write_word, as MCP memory_write does, and a refused write leaves
// memory unchanged and shows why in the command row. Middle on a word opens the address it holds.

Memory_Pane :: struct {
	address:      u32, // the first row's address, word aligned
	editing:      bool,
	edit_address: u32,
	edit:         [8]byte, // the hex digits typed so far
	edit_length:  int,
}

ROW_WORDS :: 8
WORDS_COL :: 10 // where the first word starts in a row
WORD_COLS :: 9 // a word and the space after it

pane_memory :: proc(ui: ^Ui, v: ^debugview.Debug_View, body: Rect) {
	m := &ui.memory
	if ui.show_memory.pending {
		ui.show_memory.pending = false
		m.address = ui.show_memory.address &~ 3
	}
	if n := wheel_rows(ui, body); n != 0 {
		step := i64(n) * ROW_WORDS * 4
		m.address = u32(clamp(i64(m.address) + step, 0, 0xFFFF_FFFC))
	}
	memory_mouse(ui, v, body)
	if m.editing {
		memory_keys(ui, v)
	}
	for row in 0 ..< pane_rows(body) {
		address := u64(m.address) + u64(row * ROW_WORDS * 4)
		if address > u64(max(u32)) {
			break
		}
		words, known := memory_row(v, u32(address))
		if m.editing && m.edit_address >= u32(address) && u64(m.edit_address) < address + ROW_WORDS * 4 {
			pane_inverse_cells(ui, body, row, WORDS_COL + int(m.edit_address - u32(address)) / 4 * WORD_COLS, 8)
		}
		pane_row(ui, body, row, memory_text(m, u32(address), words, known))
	}
}

// The words of the row at address and which of them are in RAM.
@(private = "file")
memory_row :: proc(v: ^debugview.Debug_View, address: u32) -> (words: [ROW_WORDS]u32, known: [ROW_WORDS]bool) {
	if values, error := debugview.memory(v, address, ROW_WORDS); error == .None {
		copy(words[:], values)
		delete(values)
		known = true
		return
	}
	// The row crosses the end of RAM, or lies past it.
	for index in 0 ..< ROW_WORDS {
		values, error := debugview.memory(v, address + u32(4 * index), 1)
		if error == .None {
			words[index], known[index] = values[0], true
			delete(values)
		}
	}
	return
}

@(private = "file")
memory_text :: proc(m: ^Memory_Pane, address: u32, words: [ROW_WORDS]u32, known: [ROW_WORDS]bool) -> string {
	b := strings.builder_make(context.temp_allocator)
	fmt.sbprintf(&b, "%08X  ", address)
	for index in 0 ..< ROW_WORDS {
		word_address := address + u32(4 * index)
		switch {
		case m.editing && m.edit_address == word_address:
			cell := m.edit
			for &char in cell[m.edit_length:] {
				char = '_'
			}
			fmt.sbprintf(&b, "%s ", string(cell[:]))
		case known[index]:
			fmt.sbprintf(&b, "%08X ", words[index])
		case:
			strings.write_string(&b, "-------- ")
		}
	}
	strings.write_byte(&b, ' ')
	if known == {} {
		strings.write_string(&b, "outside RAM: not read")
		return strings.to_string(b)
	}
	for index in 0 ..< ROW_WORDS {
		for lane in 0 ..< 4 {
			char := byte(words[index] >> (8 * u32(lane)))
			if !known[index] {
				char = ' '
			} else if char < 32 || char > 126 {
				char = '.'
			}
			strings.write_byte(&b, char)
		}
	}
	return strings.to_string(b)
}

@(private = "file")
memory_mouse :: proc(ui: ^Ui, v: ^debugview.Debug_View, body: Rect) {
	m := &ui.memory
	row, col, over := pointer_cell(ui, body)
	if !over {
		if pressed(ui, .LEFT) {
			memory_end_edit(ui) // a click anywhere else ends the edit
		}
		return
	}
	index := (col - WORDS_COL) / WORD_COLS
	on_word := col >= WORDS_COL && (col - WORDS_COL) % WORD_COLS < 8 && index < ROW_WORDS
	address := u64(m.address) + u64(row * ROW_WORDS * 4 + 4 * index)
	if !on_word || address > u64(max(u32)) {
		if pressed(ui, .LEFT) {
			memory_end_edit(ui)
		}
		return
	}
	values, error := debugview.memory(v, u32(address), 1)
	defer delete(values)
	if error == .None {
		set_hover(ui, .Memory_Word, values[0])
	}
	switch {
	case pressed(ui, .LEFT):
		m.editing, m.edit_address, m.edit_length = true, u32(address), 0
		set_command_active(ui, false)
	case pressed(ui, .MIDDLE) && error == .None:
		set_result(ui, execute(v, ui, fmt.tprintf("mem %08X", values[0])))
	}
}

// The edit's typing, by the rule of edit_keys.odin. Only hex digits are taken.
@(private = "file")
memory_keys :: proc(ui: ^Ui, v: ^debugview.Debug_View) {
	m := &ui.memory
	for event in edit_events(ui, ui.input) {
		switch event.key {
		case .None:
			char := event.char
			hex := char >= '0' && char <= '9' || char >= 'a' && char <= 'f' || char >= 'A' && char <= 'F'
			if hex && m.edit_length < len(m.edit) {
				m.edit[m.edit_length] = char - 32 if char >= 'a' else char
				m.edit_length += 1
			}
		case .Backspace:
			m.edit_length = max(m.edit_length - 1, 0)
		case .Return:
			memory_write(ui, v)
		case .Escape:
			memory_end_edit(ui)
		}
		if !m.editing {
			return
		}
	}
}

@(private = "file")
memory_write :: proc(ui: ^Ui, v: ^debugview.Debug_View) {
	m := &ui.memory
	address := m.edit_address
	if m.edit_length == 0 {
		memory_end_edit(ui)
		return
	}
	value: u32
	for digit in m.edit[:m.edit_length] {
		value = value << 4 | u32(digit - '0' if digit <= '9' else digit - 'A' + 10)
	}
	memory_end_edit(ui)
	ram_end := len(v.machine.ram) - 1
	switch debugview.write_word(v, address, value) {
	case .None:
		set_result(ui, fmt.tprintf("wrote %08X at %s", value, addr_text(v, address)))
	case .Misaligned:
		set_result(ui, fmt.tprintf("write %08X refused: not word aligned; memory unchanged", address))
	case .Out_Of_Range:
		set_result(ui, fmt.tprintf("write %08X refused: outside RAM (00000000-%08X); memory unchanged", address, ram_end))
	case .Sequencer_Overlap:
		set_result(ui, fmt.tprintf("write %08X refused: overlaps an active sequencer range", address))
	case .Bad_Width, .Bad_Count:
		set_result(ui, fmt.tprintf("write %08X refused; memory unchanged", address))
	}
}

@(private = "file")
memory_end_edit :: proc(ui: ^Ui) {
	if ui.memory.editing {
		ui.memory.editing = false
		set_command_active(ui, true)
	}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
