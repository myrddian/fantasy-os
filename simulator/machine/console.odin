/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package machine

import "core:strings"
import "core:unicode/utf8"
import cpu "cons32:simulator/bindings"

CHARACTER_EVENT :: u32(7) << 24
KEY_EVENT :: u32(1) << 24
KEY_PRESSED :: u32(1) << 16
SCANCODE_RETURN :: 40 // SDL scancodes, which the keyboard events carry (mmio-v1.md)
SCANCODE_BACKSPACE :: 42
SCANCODE_KP_ENTER :: 88
INPUT_COUNT_INDEX :: 7
INPUT_CAPACITY :: 32

// The number of events the input FIFO can still take.
input_free :: proc(machine: ^Machine) -> int {
	return INPUT_CAPACITY - int(read_register(machine, INPUT_COUNT_INDEX))
}

// Queues one type 7 character event per code point of text, unchanged. It queues nothing, and
// returns false, unless every character fits in the FIFO. Invalid UTF-8 is queued as U+FFFD,
// and a decoded string never holds a surrogate or a value above 10FFFF. Mapping to CP437 for
// display is the guest's job.
type_text :: proc(machine: ^Machine, text: string) -> (queued: int, ok: bool) {
	count := utf8.rune_count_in_string(text)
	if count > input_free(machine) {
		return 0, false
	}
	for character in text {
		push_input(machine, CHARACTER_EVENT | u32(character))
	}
	return count, true
}

// Queues a type 1 keyboard event for an SDL scancode. SDL text input carries no control
// characters, so a press of Return or keypad Enter also queues the character U+000A, and a press
// of Backspace U+0008, after the key event. A program that reads text sees each once.
push_key :: proc(machine: ^Machine, scancode: u32, pressed: bool) {
	push_input(machine, KEY_EVENT | (KEY_PRESSED if pressed else 0) | scancode)
	if !pressed {
		return
	}
	switch scancode {
	case SCANCODE_RETURN, SCANCODE_KP_ENTER:
		push_input(machine, CHARACTER_EVENT | '\n')
	case SCANCODE_BACKSPACE:
		push_input(machine, CHARACTER_EVENT | '\b')
	}
}

// The text of row y as UTF-8. Trailing blank cells (space or NUL) are trimmed. The result is
// allocated with the context allocator, and the caller owns it.
text_row :: proc(machine: ^Machine, y: int) -> string {
	last := -1
	for x in 0 ..< cpu.TEXT_COLUMNS {
		if char, _ := text_cell(machine, x, y); char != ' ' && char != 0 {
			last = x
		}
	}
	builder: strings.Builder
	for x in 0 ..= last {
		char, _ := text_cell(machine, x, y)
		strings.write_rune(&builder, cp437_rune(char))
	}
	return strings.to_string(builder)
}

// The cursor position as the guest set it, which may lie outside the grid.
cursor_position :: proc(machine: ^Machine) -> (x, y: int) {
	position := read_register(machine, CURSOR_INDEX)
	return int(position & 0xFF), int(position >> 8 & 0xFF)
}

// Captured console output keeps control characters that move the text cursor.
console_output_text :: proc(bytes: []byte) -> string {
	builder: strings.Builder
	for cell in bytes {
		switch cell {
		case '\n', '\r', '\t', '\b':
			strings.write_rune(&builder, rune(cell))
		case:
			strings.write_rune(&builder, cp437_rune(cell))
		}
	}
	return strings.to_string(builder)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
