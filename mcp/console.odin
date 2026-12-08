/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package mcp

import "core:encoding/json"
import "core:fmt"
import "core:strings"
import cpu "cons32:simulator/bindings"
import "cons32:simulator/machine"

// Queues one type 7 character event per character, carrying its code point (spec/devices/mmio-v2.md).
// The call fails without queuing anything when the text needs more slots than the FIFO has free.
console_type :: proc(system: ^machine.Machine, call: Reply, arguments: json.Object) -> bool {
	text, is_string := arguments["text"].(json.String)
	if len(arguments) != 1 || !is_string {
		return tool_error(call, "text must be a string")
	}
	queued, ok := machine.type_text(system, text)
	if !ok {
		return tool_error(call, fmt.tprintf("Nothing was queued: the text needs more than the %d free input FIFO slots",
			machine.input_free(system)))
	}
	return tool_result(call, struct { queued: int, free: int }{queued, machine.input_free(system)})
}

// Returns the 30 text rows as UTF-8 and the cursor. Trailing blank cells (space or NUL) are
// trimmed from every line, so an empty screen is 30 empty strings.
//
// The reply is written by hand because the JSON marshaler spells characters from U+2000 up as
// six-byte \u escapes, which would triple a screen of 2,400 box-drawing characters. Raw UTF-8
// makes the worst case 3 bytes per cell, or about 7.3 KiB of structured result. The text copy
// that other tools carry is replaced by a short note if both would not fit the response cap.
console_read :: proc(system: ^machine.Machine, call: Reply) -> bool {
	screen: strings.Builder
	defer strings.builder_destroy(&screen)
	strings.write_string(&screen, `{"lines":[`)
	for y in 0 ..< cpu.TEXT_ROWS {
		row := machine.text_row(system, y)
		write_json_string(&screen, row)
		delete(row)
		strings.write_byte(&screen, ',' if y + 1 < cpu.TEXT_ROWS else ']')
	}
	x, y := machine.cursor_position(system)
	fmt.sbprintf(&screen, `,"cursor":{{"x":%d,"y":%d}}}`, x, y)
	return structured_reply(call, strings.to_string(screen))
}

// Sends a tool result whose structured content is the JSON object structured, written by hand.
// The text copy is dropped for a short note when both would not fit the response cap, and a
// result that does not fit alone becomes the oversize tool error.
structured_reply :: proc(call: Reply, structured: string) -> bool {
	id_json, error := json.marshal(call.id, JSON_OPTIONS)
	if error != nil {
		return false
	}
	defer delete(id_json)
	reply: strings.Builder
	defer strings.builder_destroy(&reply)
	for copy_text in ([?]bool{true, false}) {
		strings.builder_reset(&reply)
		fmt.sbprintf(&reply, `{{"jsonrpc":"2.0","id":%s,"result":{{"content":[{{"type":"text","text":`, id_json)
		if copy_text {
			write_json_string(&reply, structured)
		} else {
			strings.write_string(&reply, `"The result is in structuredContent"`)
		}
		fmt.sbprintf(&reply, `}}],"structuredContent":%s,"isError":false}}}}`, structured)
		if len(reply.buf) + 1 <= MAX_RESPONSE_BYTES {
			break
		}
	}
	if len(reply.buf) + 1 > MAX_RESPONSE_BYTES {
		return tool_error(call, oversize_message())
	}
	return write_frame(call, reply.buf[:])
}

// Writes s as a JSON string. Only the quote, the backslash and control characters are escaped,
// and everything else stays UTF-8.
write_json_string :: proc(builder: ^strings.Builder, s: string) {
	strings.write_byte(builder, '"')
	for character in s {
		switch {
		case character == '"' || character == '\\':
			strings.write_byte(builder, '\\')
			strings.write_rune(builder, character)
		case character < ' ':
			fmt.sbprintf(builder, "\\u%04x", int(character))
		case:
			strings.write_rune(builder, character)
		}
	}
	strings.write_byte(builder, '"')
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
