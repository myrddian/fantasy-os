package microassembler

import "core:reflect"
import "core:strings"
import "cons32:microcode"

Diagnostic :: struct {
	line:    int,
	message: string,
}

Source_Instruction :: struct {
	tokens: []string,
	line:   int,
}

Source_Target :: struct {
	text: string,
	line: int,
}

assemble :: proc(source: string) -> (microcode.Program, Diagnostic) {
	context.allocator = context.temp_allocator
	program := microcode.empty_program()
	labels := make(map[string]int)
	instructions: [microcode.WORD_COUNT]Source_Instruction
	dispatch_entries: [microcode.DISPATCH_COUNT]Source_Target
	line, address := 0, 0
	remaining := strings.trim_prefix(source, "\uFEFF")

	for raw_line in strings.split_iterator(&remaining, "\n") {
		line += 1
		text := raw_line
		if comment := strings.index_byte(text, ';'); comment >= 0 {
			text = text[:comment]
		}
		text = strings.trim_space(text)
		if colon := strings.index_byte(text, ':'); colon >= 0 {
			label := text[:colon]
			if !valid_label(label) || address >= len(instructions) {
				return {}, {line, "Invalid label or label past the control store"}
			}
			if _, exists := labels[label]; exists {
				return {}, {line, "Duplicate label"}
			}
			labels[label] = address
			text = strings.trim_space(text[colon + 1:])
		}
		tokens, token_error := strings.fields(text)
		if token_error != nil {
			return {}, {line, "Could not allocate source tokens"}
		}
		if len(tokens) == 0 {
			continue
		}

		if tokens[0] == ".dispatch" {
			if len(tokens) != 3 {
				return {}, {line, "Expected .dispatch INDEX TARGET"}
			}
			index, ok := number(tokens[1], microcode.DISPATCH_COUNT - 1)
			if !ok {
				return {}, {line, "Invalid dispatch table index"}
			}
			if dispatch_entries[index].line != 0 {
				return {}, {line, "Duplicate dispatch table entry"}
			}
			dispatch_entries[index] = {tokens[2], line}
			continue
		}
		if address == len(instructions) {
			return {}, {line, "Control store exceeds 256 instructions"}
		}
		instructions[address] = {tokens, line}
		address += 1
	}
	if address == 0 {
		return {}, {1, "Expected at least one microinstruction"}
	}

	for instruction, pc in instructions[:address] {
		word, error := encode(instruction.tokens, labels, address)
		if error != "" {
			return {}, {instruction.line, error}
		}
		program.control[pc] = word
	}
	for entry, index in dispatch_entries {
		if entry.line == 0 {
			continue
		}
		target, ok := resolve_target(entry.text, labels, address)
		if !ok {
			return {}, {entry.line, "Invalid dispatch target or undefined label"}
		}
		program.dispatch[index] = u16(target)
	}
	return program, {}
}

encode :: proc(tokens: []string, labels: map[string]int, words: int) -> (u64, string) {
	switch tokens[0] {
	case "ALU", "BYTE":
		return encode_datapath(tokens)
	case "LOAD":
		if len(tokens) != 3 {
			return 0, "Expected LOAD A DESTINATION"
		}
		a, valid_a := register(tokens[1], 'A')
		dest, valid_dest := destination(tokens[2])
		if !valid_a || !valid_dest {
			return 0, "Invalid LOAD address source or destination"
		}
		return microcode.load(a, dest), ""
	case "STORE":
		if len(tokens) != 4 {
			return 0, "Expected STORE A M BYTE_MASK"
		}
		a, valid_a := register(tokens[1], 'A')
		m, valid_m := m_source(tokens[2])
		lanes, valid_mask := number(tokens[3], 15)
		if !valid_a || !valid_m || !valid_mask || lanes == 0 {
			return 0, "Invalid STORE address source, data source or byte mask"
		}
		return microcode.store(a, m, lanes), ""
	case "DISPATCH":
		if len(tokens) != 5 {
			return 0, "Expected DISPATCH M POSITION WIDTH BASE"
		}
		m, valid_m := m_source(tokens[1])
		position, valid_pos := number(tokens[2], 31)
		width, valid_width := number(tokens[3], 8)
		table_base, valid_base := number(tokens[4], microcode.DISPATCH_COUNT - 1)
		if !valid_m || !valid_pos || !valid_width || width == 0 ||
		   position + width > 32 || !valid_base {
			return 0, "Invalid dispatch source, field or base"
		}
		return microcode.dispatch(m, position, width, table_base), ""
	}

	operation, recognized := reflect.enum_from_name(microcode.Jump_Op, tokens[0])
	if !recognized {
		return 0, "Unknown microinstruction"
	}
	if operation == .TRAP {
		if len(tokens) != 2 {
			return 0, "Expected TRAP REASON"
		}
		reason, ok := number(tokens[1], 255)
		if !ok {
			return 0, "Invalid TRAP reason byte"
		}
		return microcode.jump(.TRAP, reason), ""
	}
	if operation == .HALT || operation == .RET {
		if len(tokens) != 1 {
			return 0, "HALT and RET take no operands"
		}
		return microcode.jump(operation), ""
	}
	if len(tokens) != 2 {
		return 0, "Expected one microaddress or label"
	}
	target, ok := resolve_target(tokens[1], labels, words)
	if !ok {
		return 0, "Invalid microaddress or undefined label"
	}
	return microcode.jump(operation, target), ""
}

encode_datapath :: proc(tokens: []string) -> (u64, string) {
	is_alu := tokens[0] == "ALU"
	if is_alu && len(tokens) != 5 {
		return 0, "Expected ALU OP A M DESTINATION"
	}
	if !is_alu && len(tokens) != 7 {
		return 0, "Expected BYTE OP A M DESTINATION POSITION WIDTH"
	}

	a, valid_a := register(tokens[2], 'A')
	m, valid_m := m_source(tokens[3])
	dest, valid_dest := destination(tokens[4])
	if !valid_a || !valid_m || !valid_dest {
		return 0, "Invalid datapath source or destination"
	}
	if is_alu {
		operation, ok := reflect.enum_from_name(microcode.Alu_Op, tokens[1])
		if !ok {
			return 0, "Unknown ALU operation"
		}
		return microcode.alu(operation, a, m, dest), ""
	}

	operation, ok := reflect.enum_from_name(microcode.Byte_Op, tokens[1])
	position, valid_pos := number(tokens[5], 31)
	width, valid_width := number(tokens[6], 32)
	if !ok || !valid_pos || !valid_width || width == 0 || position + width > 32 {
		return 0, "Invalid BYTE operation or bit field"
	}
	return microcode.field(operation, a, m, dest, position, width), ""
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

resolve_target :: proc(text: string, labels: map[string]int, words: int) -> (u64, bool) {
	if address, found := labels[text]; found {
		return u64(address), address < words
	}
	return number(text, microcode.WORD_COUNT - 1)
}

register :: proc(text: string, bank: byte) -> (u64, bool) {
	if len(text) < 2 || text[0] != bank {
		return 0, false
	}
	return number(text[1:], microcode.SCRATCH_COUNT - 1, allow_hex = false)
}

m_source :: proc(text: string) -> (u64, bool) {
	switch text {
	case "ZERO":
		return microcode.M_ZERO, true
	case "ONE":
		return microcode.M_ONE, true
	case:
		return register(text, 'M')
	}
}

destination :: proc(text: string) -> (u64, bool) {
	if text == "DISCARD" {
		return microcode.DEST_DISCARD, true
	}
	if index, ok := register(text, 'A'); ok {
		return index + 1, true
	}
	index, ok := register(text, 'M')
	return index + microcode.SCRATCH_COUNT + 1, ok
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
