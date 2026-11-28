package native_tool

import "core:encoding/endian"
import "core:fmt"
import "core:strings"
import "cons32:native"

// Writes every operand word, in source order. A label gives its byte address to a branch
// target and, in v2 and later, to any operand except a context code.
resolve :: proc(state: ^Source) -> Diagnostic {
	for fixup in state.fixups {
		value: u32
		valid: bool
		label, found := state.labels[fixup.text]
		switch fixup.kind {
		case .Literal, .None:
			// v1 sources keep their v1 meaning: a literal is a number.
			found = found && state.version >= 2
			value, valid = u32(label), found
			if !found {
				value, valid = parse_word(fixup.text, allow_negative = true)
			}
			if !valid {
				return {fixup.line, "Invalid 32-bit literal or undefined label"}
			}
		case .Address:
			value, valid = u32(label), found
			if !found {
				value, valid = parse_word(fixup.text)
			}
			if !valid {
				return {fixup.line, "Invalid address or undefined label"}
			}
		case .Context:
			value, valid = parse_word(fixup.text)
			if !valid || !native.context_code_valid(fixup.op, state.version, value) {
				range := native.context_code_range(fixup.op, state.version)
				message := fmt.tprintf("Context register code must be %s", range)
				return {fixup.line, message}
			}
		}
		endian.put_u32(state.code[fixup.offset:fixup.offset + 4], .Little, value)
	}
	return {}
}

// The v1 loader's checks: encodings, extent and branch targets at instruction boundaries.
validate_v1 :: proc(state: ^Source) -> Diagnostic {
	offset, error := native.validate(state.code[:state.size])
	if error == .Valid {
		return {}
	}
	for fixup in state.fixups {
		if fixup.offset == offset + 4 && fixup.kind == .Address {
			return {fixup.line, "Branch target must point to an opcode in this image"}
		}
	}
	return {1, fmt.tprintf("Invalid native code at byte %08X", offset)}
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
