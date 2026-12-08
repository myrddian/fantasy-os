/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package debugview

import "core:strings"
import "cons32:native"
import "cons32:simulator/machine"

// Disassembly of RAM for the Disassembly pane, through the shared disassembler (native) and
// labelled with the shared symbol resolver (resolve).

// One disassembled line. Slots are the bytes of its packed encoding in address order.
Code_Line :: struct {
	address:     u32,
	slots:       []u16,
	text:        string,
	symbol:      string,
	breakpoint:  bool,
	current:     bool,
	instruction: native.Instruction_Text,
}

// At most lines lines from the addressed slot, stopping at the end of RAM. A malformed
// encoding is shown with its raw slots. The result uses context.temp_allocator.
code :: proc(v: ^Debug_View, address: u32, lines: int) -> []Code_Line {
	start := address &~ 1
	base := start &~ 3
	skip := int(start - base)
	bytes := read_code(v, base, (native.LONG_BYTES * max(lines, 0) + skip + 3) / 4)
	if skip >= len(bytes) {
		return nil
	}
	bytes = bytes[skip:]
	state := machine.inspect(v.machine).native
	result := make([dynamic]Code_Line, 0, max(lines, 0), context.temp_allocator)
	offset := 0
	for len(result) < lines {
		instruction := native.describe_v6(bytes, offset, start)
		if instruction.size < native.SLOT_BYTES {
			break
		}
		line_address := start + u32(offset)
		append(&result, Code_Line{
			address = line_address,
			slots = slot_slice(bytes[offset:][:instruction.size]),
			text = line_text(bytes, offset, start),
			symbol = resolve(v, line_address),
			breakpoint = has_breakpoint(v, line_address),
			current = state.mode && state.ir_address == line_address,
			instruction = instruction,
		})
		offset += instruction.size
	}
	return result[:]
}

// Up to words RAM words from address, clipped at the end of RAM, as bytes in
// context.temp_allocator. read_memory takes MAX_ACCESS_COUNT words at a time.
@(private = "file")
read_code :: proc(v: ^Debug_View, address: u32, words: int) -> []byte {
	if u64(address) >= u64(len(v.machine.ram)) {
		return nil
	}
	available := (len(v.machine.ram) - int(address)) / 4
	count := min(words, available)
	bytes := make([]byte, 4 * count, context.temp_allocator)
	for done := 0; done < count; done += machine.MAX_ACCESS_COUNT {
		chunk := min(count - done, machine.MAX_ACCESS_COUNT)
		values, error := machine.read_memory(v.machine, address + 4 * u32(done), chunk, 4)
		if error != .None {
			return bytes[:4 * done]
		}
		for value, index in values {
			put_word(bytes[4 * (done + index):], value)
		}
		delete(values)
	}
	return bytes
}

@(private = "file")
put_word :: proc(bytes: []byte, value: u32) {
	for lane in 0..<4 {
		bytes[lane] = byte(value >> (8 * u32(lane)))
	}
}

@(private = "file")
slot_slice :: proc(bytes: []byte) -> []u16 {
	slots := make([]u16, len(bytes) / native.SLOT_BYTES, context.temp_allocator)
	for &slot, index in slots {
		slot = native.half_at(bytes, native.SLOT_BYTES * index)
	}
	return slots
}

// The disassembler's line for the instruction at offset, up to its " ; address" comment.
@(private = "file")
line_text :: proc(bytes: []byte, offset: int, address: u32) -> string {
	buffer: [96]byte
	text, _ := native.disassemble_v6(bytes, offset, address, buffer[:])
	if end := strings.index(text, " ; "); end >= 0 {
		text = text[:end]
	}
	return strings.clone(text, context.temp_allocator)
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
