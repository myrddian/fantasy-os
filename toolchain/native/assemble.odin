package native_tool

import "core:encoding/endian"
import "core:fmt"
import "core:reflect"
import "core:strings"
import "cons32:native"

Diagnostic :: struct {
	line:    int,
	message: string,
}

Target :: struct {
	text:   string,
	offset: int,
	line:   int,
}

assemble :: proc(source: string, output: []byte) -> (int, Diagnostic) {
	context.allocator = context.temp_allocator
	labels := make(map[string]int)
	targets := make([dynamic]Target)
	line, size := 0, 0
	remaining := strings.trim_prefix(source, "\uFEFF")
	copy(output, string(native.HEADER))
	code := output[len(native.HEADER):]
	for raw_line in strings.split_iterator(&remaining, "\n") {
		line += 1
		text := raw_line
		if comment := strings.index_byte(text, ';'); comment >= 0 {
			text = text[:comment]
		}
		text = strings.trim_space(text)
		if colon := strings.index_byte(text, ':'); colon >= 0 {
			label := text[:colon]
			if !valid_label(label) {
				return 0, {line, "Invalid label"}
			}
			if _, exists := labels[label]; exists {
				return 0, {line, "Duplicate label"}
			}
			labels[label] = size
			text = text[colon + 1:]
		}

		name, has_name := strings.fields_iterator(&text)
		if !has_name {
			continue
		}
		op, recognized := reflect.enum_from_name(native.Opcode, name)
		if !recognized {
			return 0, {line, "Unknown native instruction"}
		}
		kind := native.operand_kind(op)
		operand, has_operand := strings.fields_iterator(&text)
		if _, unexpected := strings.fields_iterator(&text); unexpected ||
		   (has_operand != (kind != .None)) {
			return 0, {line, "Incorrect number of operands"}
		}

		instruction_size := 8 if has_operand else 4
		if size + instruction_size > len(code) {
			return 0, {line, "Native code exceeds 1 MiB"}
		}
		endian.put_u32(code[size:size + 4], .Little, u32(op))
		switch kind {
		case .Literal:
			value, valid := parse_word(operand, allow_negative = true)
			if !valid {
				return 0, {line, "Invalid 32-bit literal"}
			}
			endian.put_u32(code[size + 4:size + 8], .Little, value)
		case .Address:
			append(&targets, Target{operand, size + 4, line})
		case .None:
		}
		size += instruction_size
	}

	if size == 0 {
		return 0, {1, "Expected at least one native instruction"}
	}
	for target in targets {
		address: u32
		if label, found := labels[target.text]; found {
			address = u32(label)
		} else {
			value, valid := parse_word(target.text)
			if !valid {
				return 0, {target.line, "Invalid address or undefined label"}
			}
			address = value
		}
		endian.put_u32(code[target.offset:target.offset + 4], .Little, address)
	}
	offset, error := native.validate(code[:size])
	if error != .Valid {
		for target in targets {
			if target.offset == offset + 4 {
				return 0, {target.line, "Branch target must point to an opcode in this image"}
			}
		}
		return 0, {1, fmt.tprintf("Invalid native code at byte %08X", offset)}
	}
	return len(native.HEADER) + size, {}
}

valid_label :: proc(label: string) -> bool {
	if len(label) == 0 {
		return false
	}
	for c, index in label {
		if !(c == '_' || ('a' <= c && c <= 'z') || ('A' <= c && c <= 'Z') ||
		     (index > 0 && '0' <= c && c <= '9')) {
			return false
		}
	}
	return true
}

parse_word :: proc(token: string, allow_negative := false) -> (u32, bool) {
	negative := strings.has_prefix(token, "-")
	if negative && !allow_negative {
		return 0, false
	}
	digits := token[1:] if negative else token
	radix: u64 = 10
	if strings.has_prefix(digits, "0x") || strings.has_prefix(digits, "0X") {
		radix = 16
		digits = digits[2:]
	}
	if digits == "" {
		return 0, false
	}

	limit: u64 = 0x80000000 if negative else 0xffffffff
	value: u64
	for c in digits {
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
		value = value * radix + digit
		if digit >= radix || value > limit {
			return 0, false
		}
	}
	if negative {
		return u32((u64(1) << 32) - value), true
	}
	return u32(value), true
}
