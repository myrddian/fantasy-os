/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package native_tool

import "base:runtime"
import "core:reflect"
import "core:strings"
import "cons32:native"

Diagnostic :: struct {
	line:    int,
	message: string,
}

Entry_Kind :: enum { Instruction, Half, Word }
Form :: enum { Automatic, Short, Long }

Entry :: struct {
	kind: Entry_Kind,
	op: native.Opcode,
	form: Form,
	operand: string,
	value: u32,
	target: int, // input entry index or -1 for a numeric operand
	line: int,
	size: int,
	offset: int,
}

Source :: struct {
	labels: map[string]int,
	entries: [dynamic]Entry,
	explicit_version: bool,
	size: int,
}

// Returns the packed image in allocator. Labels and relaxation scratch use the temporary arena.
assemble :: proc(source: string, allocator: runtime.Allocator) -> ([]byte, Diagnostic) {
	context.allocator = context.temp_allocator
	state := Source{labels = make(map[string]int)}
	line := 0
	remaining := strings.trim_prefix(source, "\uFEFF")
	for raw_line in strings.split_iterator(&remaining, "\n") {
		line += 1
		if message := assemble_line(&state, raw_line, line); message != "" {
			return nil, {line, message}
		}
	}
	if len(state.entries) == 0 {
		return nil, {1, "Expected at least one native slot"}
	}
	if diagnostic := prepare(&state); diagnostic.message != "" {
		return nil, diagnostic
	}
	relax(&state)
	if state.size > native.MAX_CODE_BYTES_V6 {
		return nil, {1, "Native image exceeds maximum RAM below the stacks"}
	}
	return serialize(&state, allocator)
}

assemble_line :: proc(state: ^Source, raw_line: string, line: int) -> string {
	text := raw_line
	if comment := strings.index_byte(text, ';'); comment >= 0 {
		text = text[:comment]
	}
	text = strings.trim_space(text)
	if colon := strings.index_byte(text, ':'); colon >= 0 {
		label := text[:colon]
		if !valid_label(label) {
			return "Invalid label"
		}
		if _, exists := state.labels[label]; exists {
			return "Duplicate label"
		}
		state.labels[label] = len(state.entries)
		text = text[colon + 1:]
	}

	name, has_name := strings.fields_iterator(&text)
	if !has_name {
		return ""
	}
	operand, has_operand := strings.fields_iterator(&text)
	if _, unexpected := strings.fields_iterator(&text); unexpected {
		return "Incorrect number of operands"
	}
	switch name {
	case ".version":
		return directive_version(state, operand, has_operand)
	case ".word", ".half":
		if !has_operand {
			return "Data directive requires one operand"
		}
		kind := Entry_Kind.Word if name == ".word" else Entry_Kind.Half
		append(&state.entries, Entry{kind = kind, operand = operand, line = line})
		return ""
	}
	return append_instruction(state, name, operand, has_operand, line)
}

@(private = "file")
directive_version :: proc(state: ^Source, operand: string, has_operand: bool) -> string {
	if !has_operand || operand != "6" {
		return "Expected .version 6"
	}
	if state.explicit_version || len(state.entries) != 0 || len(state.labels) != 0 {
		return ".version must occur once before code, data or labels"
	}
	state.explicit_version = true
	return ""
}

@(private = "file")
append_instruction :: proc(state: ^Source, name, operand: string, has_operand: bool, line: int) -> string {
	mnemonic := name
	form: Form
	if strings.has_suffix(name, ".short") {
		mnemonic = strings.trim_suffix(name, ".short")
		form = .Short
	} else if strings.has_suffix(name, ".long") {
		mnemonic = strings.trim_suffix(name, ".long")
		form = .Long
	}
	op, recognized := reflect.enum_from_name(native.Opcode, mnemonic)
	if !recognized {
		return "Unknown native instruction"
	}
	kind := native.operand_kind(op)
	if has_operand != (kind != .None) {
		return "Incorrect number of operands"
	}
	if kind == .None && form != .Automatic {
		return "A native instruction without an operand has no optional form"
	}
	append(&state.entries, Entry{op = op, form = form, operand = operand, line = line})
	return ""
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
