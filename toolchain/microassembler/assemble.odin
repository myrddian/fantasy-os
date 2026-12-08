/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

package microassembler

import "core:strings"
import "cons32:microcode"

// A diagnostic names the source file (the path given to assemble, or "" for anonymous source)
// and the line within that file.
Diagnostic :: struct {
	file:    string,
	line:    int,
	message: string,
}

// trap_prefix is the `.traps` prefix in effect at the line, or "" for real TRAP words.
Source_Instruction :: struct {
	tokens:      []string,
	file:        string,
	line:        int,
	trap_prefix: string,
}

Source_Target :: struct {
	text: string,
	file: string,
	line: int,
}

// Assembler state shared by the line and directive handlers. files holds the chain of files
// being read, outermost first, for .include cycle detection.
Assembly :: struct {
	labels:       map[string]int,
	instructions: []Source_Instruction,
	dispatch:     []Source_Target,
	address:      int,
	files:        [dynamic]string,
	trap_prefix:  string,
}

// Assembles format-v1 source. path names the source for diagnostics and is the base for
// relative .include paths. Allocations use the temporary allocator.
assemble :: proc(source: string, path := "") -> (microcode.Program, Diagnostic) {
	context.allocator = context.temp_allocator
	program := microcode.empty_program()
	state := Assembly {
		labels       = make(map[string]int),
		instructions = make([]Source_Instruction, microcode.WORD_COUNT),
		dispatch     = make([]Source_Target, microcode.DISPATCH_COUNT),
		files        = make([dynamic]string),
	}
	if diagnostic := assemble_source(&state, source, path); diagnostic.message != "" {
		return {}, diagnostic
	}
	if state.address == 0 {
		return {}, {path, 1, "Expected at least one microinstruction"}
	}
	return finish(&state, &program)
}

// Assembles one file's text, line by line, descending into .include directives.
assemble_source :: proc(state: ^Assembly, source: string, file: string) -> Diagnostic {
	append(&state.files, file)
	defer pop(&state.files)
	line := 0
	remaining := strings.trim_prefix(source, "\xEF\xBB\xBF")
	for raw_line in strings.split_iterator(&remaining, "\n") {
		line += 1
		if name, is_include := include_name(raw_line); is_include {
			if diagnostic := include_file(state, name, file, line); diagnostic.message != "" {
				return diagnostic
			}
			continue
		}
		if message := assemble_line(state, raw_line, file, line); message != "" {
			return {file, line, message}
		}
	}
	return {}
}

// Encodes the collected instructions and dispatch entries. Gaps left by .org stay HALT.
finish :: proc(state: ^Assembly, program: ^microcode.Program) -> (microcode.Program, Diagnostic) {
	for instruction, pc in state.instructions[:state.address] {
		if instruction.line == 0 {
			continue
		}
		micro, message := parse_microword(instruction, state.labels, state.address)
		if message != "" {
			return {}, {instruction.file, instruction.line, message}
		}
		program.control[pc] = microcode.encode(micro)
	}
	for entry, index in state.dispatch {
		if entry.line == 0 {
			continue
		}
		target, ok := resolve_target(entry.text, state.labels, state.address)
		if !ok {
			return {}, {entry.file, entry.line, "Invalid dispatch target or undefined label"}
		}
		program.dispatch[index] = u16(target)
	}
	return program^, {}
}

assemble_line :: proc(state: ^Assembly, raw_line: string, file: string, line: int) -> string {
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
		state.labels[label] = state.address
		text = strings.trim_space(text[colon + 1:])
	}
	tokens, token_error := strings.fields(text)
	if token_error != nil {
		return "Could not allocate source tokens"
	}
	if len(tokens) == 0 {
		return ""
	}
	switch tokens[0] {
	case ".dispatch":
		return directive_dispatch(state, tokens, file, line)
	case ".redispatch":
		return directive_dispatch(state, tokens, file, line, true)
	case ".org":
		return directive_org(state, tokens)
	case ".traps":
		return directive_traps(state, tokens)
	}
	if state.address == microcode.WORD_COUNT {
		return "Control store exceeds 4096 microwords"
	}
	state.instructions[state.address] = {tokens, file, line, state.trap_prefix}
	state.address += 1
	return ""
}

directive_dispatch :: proc(
	state: ^Assembly,
	tokens: []string,
	file: string,
	line: int,
	replacement := false,
) -> string {
	if len(tokens) != 3 {
		return "Expected .redispatch INDEX TARGET" if replacement else "Expected .dispatch INDEX TARGET"
	}
	index, ok := number(tokens[1], microcode.DISPATCH_COUNT - 1)
	if !ok {
		return "Invalid dispatch table index"
	}
	defined := state.dispatch[index].line != 0
	if defined != replacement {
		return "Missing dispatch table entry to replace" if replacement else "Duplicate dispatch table entry"
	}
	state.dispatch[index] = {tokens[2], file, line}
	return ""
}

directive_org :: proc(state: ^Assembly, tokens: []string) -> string {
	if len(tokens) != 2 {
		return "Expected .org ADDRESS"
	}
	address, ok := number(tokens[1], microcode.WORD_COUNT - 1)
	if !ok {
		return "Invalid .org address, expected 0 to 4095"
	}
	if int(address) < state.address {
		return ".org cannot move the micro-address backwards"
	}
	state.address = int(address)
	return ""
}

valid_label :: proc(text: string) -> bool {
	if len(text) == 0 {
		return false
	}
	for index in 0..<len(text) {
		c := text[index]
		if !(c == '_' || ('a' <= c && c <= 'z') || ('A' <= c && c <= 'Z') ||
		     (index > 0 && '0' <= c && c <= '9')) {
			return false
		}
	}
	return true
}

// A label must name an emitted microword, so one at or past the end is undefined.
resolve_target :: proc(text: string, labels: map[string]int, words: int) -> (u64, bool) {
	if address, found := labels[text]; found {
		return u64(address), address < words
	}
	return number(text, microcode.WORD_COUNT - 1)
}

number :: proc(text: string, limit: u64, allow_hex := true) -> (u64, bool) {
	radix := u64(10)
	digits := text
	if allow_hex && (strings.has_prefix(text, "0x") || strings.has_prefix(text, "0X")) {
		radix = 16
		digits = text[2:]
	}
	if len(digits) == 0 {
		return 0, false
	}

	value: u64
	for index in 0..<len(digits) {
		c := digits[index]
		digit: u64
		switch {
		case '0' <= c && c <= '9':
			digit = u64(c - '0')
		case 'a' <= c && c <= 'f':
			digit = u64(c - 'a') + 10
		case 'A' <= c && c <= 'F':
			digit = u64(c - 'A') + 10
		case:
			return 0, false
		}
		// Each iteration starts within the small field limit, so the multiply fits.
		value = value * radix + digit
		if digit >= radix || value > limit {
			return 0, false
		}
	}
	return value, true
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
