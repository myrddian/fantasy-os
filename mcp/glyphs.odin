/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package mcp

import "core:encoding/json"
import "core:fmt"
import "core:strings"
import "cons32:simulator/machine"

// glyph_read (ADR 0030 §5): a rectangle of the glyph map as text and raw cells, so tests can read
// a GUI screen drawn on the glyph plane. It reads device state only and never advances clocks.

GLYPH_TOOL_COUNT :: 1

glyph_tools :: proc() -> [GLYPH_TOOL_COUNT]Tool {
	rectangle := object_schema("x", "y", "w", "h")
	rectangle.properties["x"] = {type = "integer", minimum = 0, maximum = machine.GLYPH_COLUMNS - 1}
	rectangle.properties["y"] = {type = "integer", minimum = 0, maximum = machine.GLYPH_ROWS - 1}
	rectangle.properties["w"] = {type = "integer", minimum = 1, maximum = machine.GLYPH_COLUMNS}
	rectangle.properties["h"] = {type = "integer", minimum = 1, maximum = machine.GLYPH_ROWS}
	return {
		{"glyph_read", "Read glyph text, cell words and registers.", rectangle},
	}
}

Glyph_Rectangle :: struct {
	x, y, w, h: int,
}

glyph_rectangle :: proc(arguments: json.Object) -> (rectangle: Glyph_Rectangle, message: string) {
	x, x_valid := unsigned_argument(arguments["x"], 0, machine.GLYPH_COLUMNS - 1)
	y, y_valid := unsigned_argument(arguments["y"], 0, machine.GLYPH_ROWS - 1)
	w, w_valid := unsigned_argument(arguments["w"], 1, machine.GLYPH_COLUMNS)
	h, h_valid := unsigned_argument(arguments["h"], 1, machine.GLYPH_ROWS)
	if len(arguments) != 4 || !x_valid || !y_valid || !w_valid || !h_valid {
		return {}, "x (0 to 127), y (0 to 95), w (1 to 128) and h (1 to 96) are required integers"
	}
	if x + w > machine.GLYPH_COLUMNS || y + h > machine.GLYPH_ROWS {
		return {}, "The rectangle must lie inside the map: x + w at most 128 and y + h at most 96"
	}
	return {int(x), int(y), int(w), int(h)}, ""
}

// Returns lines, one UTF-8 string per row with trailing blank cells (glyph 0 or 32) trimmed as
// console_read trims them, cells, one array of raw words per row, and the working and latched
// (display) glyph registers. The reply is written by hand, as console_read's is.
glyph_read :: proc(system: ^machine.Machine, call: Reply, arguments: json.Object) -> bool {
	rectangle, message := glyph_rectangle(arguments)
	if message != "" {
		return tool_error(call, message)
	}
	result: strings.Builder
	defer strings.builder_destroy(&result)
	strings.write_string(&result, `{"lines":[`)
	for row in 0 ..< rectangle.h {
		write_glyph_line(&result, system, rectangle, rectangle.y + row)
		strings.write_byte(&result, ',' if row + 1 < rectangle.h else ']')
	}
	strings.write_string(&result, `,"cells":[`)
	for row in 0 ..< rectangle.h {
		strings.write_byte(&result, '[')
		for column in 0 ..< rectangle.w {
			cell := machine.read_glyph_cell(system, rectangle.x + column, rectangle.y + row)
			fmt.sbprintf(&result, "%d%s", cell, "," if column + 1 < rectangle.w else "]")
		}
		strings.write_byte(&result, ',' if row + 1 < rectangle.h else ']')
	}
	working, display := machine.read_glyph_registers(system)
	fmt.sbprintf(&result, `,"control":%d,"font":%d,"origin":%d`, working.control, working.font, working.origin)
	fmt.sbprintf(&result, `,"display":{{"control":%d,"font":%d,"origin":%d}}}`, display.control, display.font,
		display.origin)
	return structured_reply(call, strings.to_string(result))
}

@(private)
write_glyph_line :: proc(builder: ^strings.Builder, system: ^machine.Machine, rectangle: Glyph_Rectangle, y: int) {
	last := -1
	for column in 0 ..< rectangle.w {
		glyph := machine.read_glyph_cell(system, rectangle.x + column, y) & 0xfff
		if glyph != 0 && glyph != ' ' {
			last = column
		}
	}
	line: strings.Builder
	defer strings.builder_destroy(&line)
	for column in 0 ..= last {
		strings.write_rune(&line, machine.glyph_rune(machine.read_glyph_cell(system, rectangle.x + column, y)))
	}
	write_json_string(builder, strings.to_string(line))
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
