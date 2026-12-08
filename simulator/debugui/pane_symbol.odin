/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugui

import "core:fmt"
import "cons32:simulator/debugview"
import "cons32:simulator/machine"

code_symbol_command :: proc(v: ^debugview.Debug_View, ui: ^Ui, args: []string) -> string {
	if len(args) > 1 {
		return "usage: sym [ADDR|off]"
	}
	if len(args) == 0 {
		ui.code.symbol_details = true
		ui.code.symbol_pinned = false
		return "symbol details follow the PC"
	}
	if args[0] == "off" {
		ui.code.symbol_details = false
		return "symbol details hidden"
	}
	address, error := parse_address(v, args[0])
	if error != "" {
		return error
	}
	ui.code.symbol_details = true
	ui.code.symbol_pinned = true
	ui.code.symbol_address = address
	return fmt.tprintf("symbol details at %08X", address)
}

@(private)
section_name :: proc(section: u32) -> string {
	switch section {
	case machine.ELF_TEXT:
		return ".text"
	case machine.ELF_DATA:
		return ".data"
	case machine.ELF_BSS:
		return ".bss"
	}
	return "?"
}

pane_symbol_details :: proc(ui: ^Ui, v: ^debugview.Debug_View, body: Rect, row: int, pc: u32) -> int {
	address := ui.code.symbol_address if ui.code.symbol_pinned else pc
	details, found := debugview.symbol_details(v, address)
	if !found {
		pane_row(ui, body, row, fmt.tprintf("%08X  no symbol", address))
		return 1
	}
	place := details.place
	pane_row(ui, body, row, fmt.tprintf("%08X  %s+%d  %v", address, place.name, place.offset, place.kind))
	link := fmt.tprintf("  target %08X", place.target)
	if place.shim != 0 {
		link = fmt.tprintf("%s  shim %08X", link, place.shim)
	} else if place.kind == .Program {
		link = fmt.tprintf("%s  task %d", link, place.task)
	}
	pane_row(ui, body, row + 1, link)
	if symbol, available := details.object.?; available {
		pane_row(ui, body, row + 2, fmt.tprintf("  ELF %s+%X  %s", section_name(symbol.section),
			symbol.relative, symbol.symbol))
		return 3
	}
	return 2
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
