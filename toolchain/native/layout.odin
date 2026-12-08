/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package native_tool

import "base:runtime"
import "core:encoding/endian"
import "core:fmt"
import "core:strings"
import "cons32:native"

prepare :: proc(state: ^Source) -> Diagnostic {
	for &entry in state.entries {
		entry.target = -1
		switch entry.kind {
		case .Half, .Word:
			if message := prepare_data(state, &entry); message != "" {
				return {entry.line, message}
			}
		case .Instruction:
			if message := prepare_instruction(state, &entry); message != "" {
				return {entry.line, message}
			}
		}
	}
	return {}
}

@(private = "file")
prepare_data :: proc(state: ^Source, entry: ^Entry) -> string {
	if entry.kind == .Word {
		entry.size = 4
		if index, known := state.labels[entry.operand]; known {
			entry.target = index
			return ""
		}
	} else {
		entry.size = native.SLOT_BYTES
	}
	value, valid := parse_word(entry.operand, allow_negative = true)
	if entry.kind == .Half {
		fits := value <= 0xFFFF || strings.has_prefix(entry.operand, "-") && value >= 0xFFFF8000
		if !valid || !fits {
			return "Expected a 16-bit literal for .half"
		}
	} else if !valid {
		return "Expected a 32-bit literal or defined label for .word"
	}
	entry.value = value
	return ""
}

@(private = "file")
prepare_instruction :: proc(state: ^Source, entry: ^Entry) -> string {
	kind := native.operand_kind(entry.op)
	if kind == .None {
		entry.size = native.SLOT_BYTES
		return ""
	}
	if index, known := state.labels[entry.operand]; known && kind != .Context {
		if entry.form == .Short && kind != .Address {
			return "A symbolic address value requires a long operand"
		}
		entry.target = index
	} else {
		value, valid := parse_word(entry.operand, allow_negative = kind == .Literal)
		if kind == .Context && (!valid || !native.context_code_valid(entry.op, value)) {
			range := native.context_code_range(entry.op)
			return fmt.tprintf("Context register code must be %s", range)
		}
		if !valid {
			return "Invalid operand or undefined label"
		}
		if kind == .Address && value % 2 != 0 {
			return "A branch or call target must be an even byte address"
		}
		entry.value = value
	}

	entry.size = native.LONG_BYTES
	if entry.form == .Short {
		entry.size = native.SLOT_BYTES
	} else if entry.form == .Automatic && kind != .Address && entry.target < 0 {
		if _, fits := native.short_extension(entry.op, entry.value, 0); fits {
			entry.size = native.SLOT_BYTES
		}
	}
	return ""
}

@(private = "file")
assign_offsets :: proc(state: ^Source) {
	size := 0
	for &entry in state.entries {
		if entry.kind == .Word && size % 4 != 0 {
			size += native.SLOT_BYTES
		}
		entry.offset = size
		size += entry.size
	}
	state.size = size
}

@(private = "file")
label_offset :: proc(state: ^Source, target: int) -> int {
	return state.size if target == len(state.entries) else state.entries[target].offset
}

// A candidate shrink saves four bytes, preserving later data alignment. Shrinking other
// instructions can only keep or improve an eligible span, so decisions may use each pass's offsets.
relax :: proc(state: ^Source) {
	for {
		assign_offsets(state)
		changed := false
		for &entry, index in state.entries {
			if entry.kind != .Instruction || entry.form != .Automatic || entry.size != native.LONG_BYTES ||
			   entry.target < 0 || native.operand_kind(entry.op) != .Address {
				continue
			}
			target := label_offset(state, entry.target)
			if entry.target > index {
				target -= native.LONG_BYTES - native.SLOT_BYTES
			}
			if _, fits := native.short_extension(entry.op, u32(target), u32(entry.offset)); fits {
				entry.size = native.SLOT_BYTES
				changed = true
			}
		}
		if !changed {
			return
		}
	}
}

serialize :: proc(state: ^Source, allocator: runtime.Allocator) -> ([]byte, Diagnostic) {
	out, allocation_error := make([]byte, native.HEADER_BYTES + state.size, allocator)
	if allocation_error != nil {
		return nil, {1, "Could not allocate the output image"}
	}
	copy(out, native.HEADER_V6)
	code := out[native.HEADER_BYTES:]
	end := 0
	for entry in state.entries {
		if end < entry.offset {
			endian.put_u16(code[end:][:native.SLOT_BYTES], .Little, native.ILLEGAL_SLOT)
		}
		value := entry.value
		if entry.target >= 0 {
			value = u32(label_offset(state, entry.target))
		}
		dst := code[entry.offset:][:entry.size]
		switch entry.kind {
		case .Half:
			endian.put_u16(dst, .Little, u16(value))
		case .Word:
			endian.put_u32(dst, .Little, value)
		case .Instruction:
			if !native.encode_v6(dst, entry.op, value, u32(entry.offset), entry.size) {
				delete(out, allocator)
				return nil, {entry.line, "Operand does not fit the requested native form"}
			}
		}
		end = entry.offset + entry.size
	}
	return out, {}
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
